#!/usr/bin/env python3
"""Verify the certificate chains of x509-limbo (with those of BetterTLS) with Security.

    x509-limbo.py [options]

On Linux x509-limbo.c is built for macOS (MACHO_RUN_ARCH, default that of the host) and run with
macho-run, on macOS it is built and run natively. Without --json the pinned commit of the suite is
downloaded into tmp/x509-limbo/. Only the JSON is used: it is data, nothing of that project is run.

A verdict that differs from the expected one of the suite is either accepted (x509-limbo-accepted.txt)
or new. A chain is "wrongly trusted" if the suite expects a failure and Security trusts it, and
"wrongly refused" the other way round. Exit status: 0 without new differences, 1 with new ones or
cases without a verdict, 2 if the run could not be done.

Skipped: cases for client certificates, and cases that need a CRL, which the calls of a program
cannot pass in.
"""
import argparse
import base64
import collections
import concurrent.futures
import datetime
import fnmatch
import hashlib
import json
import os
import platform
import shlex
import subprocess
import sys
import tempfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
MACOS = sys.platform == 'darwin'

COMMIT = '815c1fbd1e84768bfb7d4b830f358a3e234a0901'
SHA256 = '5251fb2c621b3d3e46fb2ed618ee4a93097751479eb2d234306d487d99fac540'
URL = 'https://raw.githubusercontent.com/C2SP/x509-limbo/%s/limbo.json' % COMMIT

# Cases of one process if the anchors do not limit it.
CHUNK = 500
# More processes than this that end without a verdict mean that something else is broken.
MAX_CRASHES = 20
# Differences that are listed per group without --verbose. Wrongly trusted chains are always all listed.
SHOWN = 30


class SetupError(Exception):
    pass


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def fetch(directory):
    path = os.path.join(directory, 'limbo-%s.json' % COMMIT[:12])
    if os.path.exists(path) and sha256(path) == SHA256:
        return path
    os.makedirs(directory, exist_ok=True)
    print('downloading %s' % URL, file=sys.stderr)
    part = path + '.part'
    urllib.request.urlretrieve(URL, part)
    digest = sha256(part)
    if digest != SHA256:
        os.unlink(part)
        raise SetupError('SHA-256 of the download is %s, expected %s' % (digest, SHA256))
    os.replace(part, path)
    return path


def build(out):
    source = os.path.join(HERE, 'x509-limbo.c')
    libs = ['-framework', 'Security', '-framework', 'CoreFoundation']
    if MACOS:
        command = ['xcrun', 'clang', '-O2', '-Wall', source, '-o', out] + libs
        env = None
    else:
        script = '. "$0/env.sh" && "$0/tests/clang-ref" -O2 -Wall -fuse-ld="$LD" "$@"'
        command = ['bash', '-c', script, TOP, source, '-o', out] + libs
        env = dict(os.environ)
        arch = env.setdefault('MACHO_RUN_ARCH', 'arm64' if platform.machine() == 'aarch64' else 'x86_64')
        env.setdefault('MACHO_RUN_PLATFORM', 'macos')
        print('building for %s' % arch, file=sys.stderr)
    if subprocess.call(command, env=env):
        raise SetupError('x509-limbo.c does not build')


def seconds(text):
    if not text:
        return '-'
    when = datetime.datetime.fromisoformat(text.replace('Z', '+00:00'))
    if not when.tzinfo:
        when = when.replace(tzinfo=datetime.timezone.utc)
    return str(int(when.timestamp()))


def der(pem):
    return base64.b64decode(''.join(l for l in pem.split('\n') if l and not l.startswith('-')))


def record(index, case):
    peer = case['expected_peer_name']
    name = peer['value'].encode() if peer else b''
    anchors = case['trusted_certs']
    chain = [case['peer_certificate']] + case['untrusted_intermediates']
    out = [('case %d %s %d %d %d\n' % (index, seconds(case['validation_time']), len(name) if peer else -1,
                                       len(anchors), len(chain))).encode(), name]
    for pem in anchors + chain:
        data = der(pem)
        out += [b'%d\n' % len(data), data]
    return b''.join(out)


class Runner:
    def __init__(self, program, runner, mode, work):
        self.program = program
        self.runner = runner
        self.mode = mode
        self.work = work
        self.processes = 0
        self.crashes = 0

    def command(self, arguments, anchors_file):
        """The command and its environment. SSL_CERT_FILE always names a file of the run, so that
        the certificates of the host are never anchors."""
        if not self.runner:
            env = dict(os.environ, SSL_CERT_FILE=anchors_file)
            env.pop('SSL_CERT_DIR', None)
            return [self.program] + arguments, env
        return self.runner + ['--env', 'SSL_CERT_FILE=' + anchors_file, self.program] + arguments, None

    def run(self, job):
        """Returns {index: (trusted, code)} for the cases of a job; a case without a verdict has
        trusted None."""
        number, anchors, cases = job
        anchors_file = os.path.join(self.work, 'anchors-%d.pem' % number)
        with open(anchors_file, 'w') as f:
            f.write(''.join(pem.rstrip('\n') + '\n' for pem in anchors))
        case_file = os.path.join(self.work, 'cases-%d' % number)
        results = {}
        while cases:
            with open(case_file, 'wb') as f:
                f.write(b''.join(record(i, c) for i, c in cases))
            command, env = self.command([self.mode, case_file], anchors_file)
            self.processes += 1
            try:
                p = subprocess.run(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   timeout=1800)
                status, out, err = 'exit status %d' % p.returncode, p.stdout, p.stderr
            except subprocess.TimeoutExpired as e:
                status, out, err = 'timeout', e.stdout or b'', e.stderr or b''
            # A line that the end of the process cut off has no newline.
            for line in out.decode(errors='replace').split('\n')[:-1]:
                fields = line.split(' ', 2)
                if len(fields) == 3 and fields[1] in ('0', '1'):
                    results[int(fields[0])] = (fields[1] == '1', fields[2])
            cases = [(i, c) for i, c in cases if i not in results]
            if cases:
                last = err.decode(errors='replace').strip().split('\n')[-1]
                failed = cases[0][1]['id']
                results[cases[0][0]] = (None, ('%s %s' % (status, last)).strip())
                cases = cases[1:]
                self.crashes += 1
                if self.crashes > MAX_CRASHES:
                    raise SetupError('too many processes ended early, the last at %s with %s %s'
                                     % (failed, status, last))
        return results


def jobs_of(cases, mode):
    """Splits the cases into (number, anchors, cases). With anchors from the host, a process can only
    take cases with the same ones."""
    if mode == 'set':
        return [(n, [], cases[i:i + CHUNK]) for n, i in enumerate(range(0, len(cases), CHUNK))]
    groups = collections.OrderedDict()
    for i, c in cases:
        groups.setdefault(tuple(c['trusted_certs']), []).append((i, c))
    jobs = []
    for anchors, group in groups.items():
        for i in range(0, len(group), CHUNK):
            jobs.append((len(jobs), list(anchors), group[i:i + CHUNK]))
    return jobs


def read_accepted(path):
    """Lines "<trusted|refused> <id or pattern> <reason>"."""
    entries = []
    with open(path) as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            fields = line.split(None, 2)
            if len(fields) != 3 or fields[0] not in ('trusted', 'refused'):
                raise SetupError('%s:%d: expected "trusted|refused <id or pattern> <reason>"' % (path, number))
            entries.append((fields[0], fields[1], fields[2]))
    return entries


def read_results(path):
    """{id: (verdict, code)} of a file written with --results."""
    with open(path) as f:
        rows = (line.rstrip('\n').split('\t') for line in f if not line.startswith('#'))
        return {row[0]: (row[2], row[3]) for row in rows}


def verdict(trusted):
    return 'none' if trusted is None else 'trusted' if trusted else 'refused'


def report(cases, results, accepted, reference, verbose):
    """Prints the differences and returns the exit status."""
    used = collections.Counter()
    new = {'trusted': [], 'refused': [], 'none': []}
    known = collections.Counter()
    for i, case in cases:
        trusted, code = results[i]
        name = case['id']
        if trusted is None:
            new['none'].append((name, code))
            continue
        if trusted == (case['expected_result'] == 'SUCCESS'):
            continue
        kind = verdict(trusted)
        for n, (direction, pattern, _) in enumerate(accepted):
            if direction == kind and fnmatch.fnmatchcase(name, pattern):
                used[n] += 1
                known[kind] += 1
                break
        else:
            new[kind].append((name, code))

    def show(title, rows, limit):
        print('\n%s: %d' % (title, len(rows)))
        for name, code in rows[:limit]:
            other = ''
            if name in reference:
                other = '  [reference: %s %s]' % reference[name]
            print('  %s  (%s)%s' % (name, code, other))
        if limit is not None and len(rows) > limit:
            print('  ... %d more (--verbose, or --results)' % (len(rows) - limit))

    print('\naccepted differences: %d wrongly trusted, %d wrongly refused' % (known['trusted'], known['refused']))
    if verbose:
        for n, (direction, pattern, reason) in enumerate(accepted):
            print('  %4d  %s %s: %s' % (used[n], direction, pattern, reason))
    elif len(used) < len(accepted):
        print('  %d entries matched no difference (--verbose)' % (len(accepted) - len(used)))

    if reference:
        more = [(c['id'], results[i][1]) for i, c in cases
                if results[i][0] and reference.get(c['id'], ('', ''))[0] == 'refused']
        show('trusted here, refused by the reference', more, None if verbose else SHOWN)

    if new['refused']:
        codes = collections.Counter(code for _, code in new['refused'])
        show('new wrongly refused', new['refused'], None if verbose else SHOWN)
        print('  by code: %s' % ', '.join('%s: %d' % kv for kv in codes.most_common()))
    if new['none']:
        show('NO VERDICT (crash, hang or no output)', new['none'], None)
    if new['trusted']:
        red, plain = ('\033[1;31m', '\033[0m') if sys.stdout.isatty() else ('', '')
        print('\n%s%s' % (red, '!' * 72))
        show('!!! WRONGLY TRUSTED, new', new['trusted'], None)
        print('%s%s' % ('!' * 72, plain))

    print('\nnew differences: %d wrongly TRUSTED, %d wrongly refused, %d without verdict'
          % (len(new['trusted']), len(new['refused']), len(new['none'])))
    return 1 if any(new.values()) else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--json', help='local copy of limbo.json (default: download the pinned commit)')
    p.add_argument('--program', help='x509-limbo already built (default: build x509-limbo.c)')
    p.add_argument('--runner', help='command that runs the program (default on Linux: macho-run --clean-env; '
                                    'empty on macOS)')
    p.add_argument('--anchors', choices=('auto', 'set', 'host'), default='auto',
                   help='set: SecTrustSetAnchorCertificates; host: SSL_CERT_FILE, one process for each set of '
                        'anchors; auto (default): set if the runtime has the call')
    p.add_argument('--accepted', default=os.path.join(HERE, 'x509-limbo-accepted.txt'),
                   help='list of accepted differences, "none" for an empty one (default: %(default)s)')
    p.add_argument('--results', help='write id, expected result, verdict and code of every case')
    p.add_argument('--reference', help='file of --results from another run, such as on macOS, to compare with')
    p.add_argument('--filter', action='append', help='only cases whose id matches the pattern (repeatable)')
    p.add_argument('-j', '--jobs', type=int, default=min(4, os.cpu_count() or 1),
                   help='processes at a time (default: %(default)s)')
    p.add_argument('-v', '--verbose', action='store_true', help='list every difference and accepted entry')
    args = p.parse_args()
    start = time.monotonic()

    tmp = os.environ.get('MACHO_RUN_TMP') or os.path.join(TOP, 'tmp')
    path = args.json or fetch(os.path.join(tmp, 'x509-limbo'))
    if args.json and sha256(path) != SHA256:
        print('note: %s is not the pinned version of the suite; the accepted list is for that one' % path,
              file=sys.stderr)
    with open(path, encoding='utf-8') as f:
        suite = json.load(f)['testcases']

    skipped = collections.Counter()
    cases = []
    for i, case in enumerate(suite):
        if args.filter and not any(fnmatch.fnmatchcase(case['id'], f) for f in args.filter):
            continue
        if case['validation_kind'] != 'SERVER':
            skipped['client certificate'] += 1
        elif case['crls']:
            skipped['needs a CRL'] += 1
        else:
            cases.append((i, case))
    if not cases:
        raise SetupError('no cases to run')

    accepted = [] if args.accepted == 'none' else read_accepted(args.accepted)
    reference = read_results(args.reference) if args.reference else {}

    with tempfile.TemporaryDirectory(prefix='x509-limbo-') as work:
        program = os.path.abspath(args.program) if args.program else os.path.join(work, 'x509-limbo')
        if not args.program:
            build(program)
        if args.runner is not None:
            runner = shlex.split(args.runner)
        elif MACOS:
            runner = []
        else:
            # A relative MACHO_RUN_LOADER is relative to the macho-run directory, as in selftest.sh.
            runner = [os.path.join(TOP, os.environ.get('MACHO_RUN_LOADER') or 'macho-run'), '--clean-env']
            # A loader with dynarmic would choose it for arm64 programs on x86_64.
            if os.environ.get('MACHO_RUN_ARCH') == 'arm64' and platform.machine() == 'x86_64':
                runner.append('--dynarmic' if os.environ.get('MACHO_RUN_DYNARMIC') == '1' else '--unicorn')
        probe = Runner(program, runner, '', work)
        command, env = probe.command(['--probe'], os.devnull)
        answer = subprocess.run(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        has = answer.stdout.decode().strip()
        if answer.returncode or has not in ('set', 'host'):
            raise SetupError('the program does not run: exit status %d\n%s'
                             % (answer.returncode, answer.stderr.decode(errors='replace')))
        mode = has if args.anchors == 'auto' else args.anchors
        if mode == 'set' and has != 'set':
            raise SetupError('the runtime has no SecTrustSetAnchorCertificates')
        if mode == 'host' and MACOS and not runner:
            raise SetupError('macOS does not read anchors from SSL_CERT_FILE')

        jobs = jobs_of(cases, mode)
        print('%d cases (skipped: %s), anchors: %s, %d processes, %d at a time'
              % (len(cases), ', '.join('%d %s' % (n, k) for k, n in skipped.items()) or 'none', mode,
                 len(jobs), args.jobs), file=sys.stderr)
        worker = Runner(program, runner, mode, work)
        results = {}
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            for part in pool.map(worker.run, jobs):
                results.update(part)

    if args.results:
        with open(args.results, 'w') as f:
            f.write('# id\texpected\tverdict\tcode\n')
            for i, case in cases:
                trusted, code = results[i]
                f.write('%s\t%s\t%s\t%s\n' % (case['id'], case['expected_result'].lower(), verdict(trusted), code))

    trusted = sum(1 for t, _ in results.values() if t)
    success = sum(1 for _, c in cases if c['expected_result'] == 'SUCCESS')
    print('%d cases run: %d trusted (the suite expects %d), %d processes, %.0f s'
          % (len(cases), trusted, success, worker.processes, time.monotonic() - start))
    return report(cases, results, accepted, reference, args.verbose)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (SetupError, OSError, ValueError) as e:
        print('x509-limbo.py: %s' % e, file=sys.stderr)
        sys.exit(2)
