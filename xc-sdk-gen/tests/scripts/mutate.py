#!/usr/bin/env python3
# Checks that the tests find bugs: builds the tests with one bug at a time and
# runs them, which must fail for every variant. A variant in common/ runs the
# tests of common/, one in xc-sdk-gen/ those of xc-sdk-gen.
#
# Each variant is a copy of the sources with one literal replacement in a
# file, such as a bound that is off by one or a checksum that is not
# compared. The script prints the variant, how many tests fail and the first
# one. A variant that no test finds is a gap in the tests, and so is a
# replacement that does not apply (the text is not in the file exactly once,
# which says that the source changed and the variant is out of date). The exit
# status is 1 if there is a gap.
#
# Usage: mutate.py [-j <jobs>] [-k] [name...]
#        mutate.py --self-check
#
#   -j <jobs>  variants that run at the same time (default: a quarter of the
#              processors)
#   -k         keep the work directory (printed) to look at a variant
#   name       only these variants (also by the start of the name, "bzip2-")
#
# The tests are built without sanitizers, which makes a variant much faster.
# The script first builds and runs the unchanged sources, which must pass; each
# variant starts from a copy of that build, so only the changed file is
# compiled again (a replacement is only allowed in a .cpp file for this). Every
# command runs in its own process group. The group is killed when the command
# times out and when the script ends for any reason (Ctrl-C, SIGTERM, an error),
# so a hanging variant leaves no process behind. --self-check tests this. It
# is not part of tests/run.sh. Python 3.4 or later.

import argparse
import atexit
import concurrent.futures
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.abspath(os.path.join(HERE, "..", ".."))
REPO = os.path.dirname(TOOL)

# (name, file in the repository, old text, new text). The old text must be in
# the file exactly once.
VARIANTS = [
    # archive/pbzx
    ("pbzx-raw-never", "common/formats/archive/pbzx.cpp",
     "chunk.raw = chunk.size == chunk.storedSize;", "chunk.raw = false;"),
    ("pbzx-stored-beyond", "common/formats/archive/pbzx.cpp",
     "if (chunk.storedSize > total - chunk.offset) {",
     "if (chunk.storedSize > total - chunk.offset + 1) {"),
    ("pbzx-start-not-summed", "common/formats/archive/pbzx.cpp",
     "start += chunk.size;", "start += 0;"),
    # archive/xar
    ("xar-header-size", "common/formats/archive/xar.cpp",
     "if (headerSize < HeaderSize) {", "if (headerSize < HeaderSize - 1) {"),
    ("xar-version", "common/formats/archive/xar.cpp", "if (version != 1) {",
     "if (version > 1) {"),
    ("xar-toc-cut-off", "common/formats/archive/xar.cpp",
     "if (headerSize > input.size() || tocLength > input.size() - headerSize) {",
     "if (headerSize > input.size()) {"),
    ("xar-checksum-range", "common/formats/archive/xar.cpp",
     "heapStart > input.size() - at - size) {",
     "heapStart > input.size() - at - size + 1) {"),
    # archive/aea
    ("aea-slot-size-not-checked", "common/formats/archive/aea.cpp",
     "if (size != wanted || storedSize == 0) {",
     "if (storedSize == 0) {"),
    ("aea-segment-beyond-file", "common/formats/archive/aea.cpp",
     "if (storedSize > info.containerSize - dataAt) {",
     "if (storedSize > info.containerSize - dataAt + 1) {"),
    ("aea-raw-never", "common/formats/archive/aea.cpp",
     "segment.raw = storedSize == size;", "segment.raw = false;"),
    ("aea-unused-slot", "common/formats/archive/aea.cpp",
     "if (size != 0 || storedSize != 0) {", "if (size != 0) {"),
    ("aea-checksum-skipped", "common/formats/archive/aea.cpp",
     "if (verify && !checkAeaSegment(segment, out)) {",
     "if (false && !checkAeaSegment(segment, out)) {"),
    # archive/aar
    ("aar-record-length-min", "common/formats/archive/aar.cpp",
     "if (recordSize < PrefixSize)", "if (recordSize < PrefixSize - 1)"),
    ("aar-duplicate-field", "common/formats/archive/aar.cpp",
     "if ((seen & bit) != 0)", "if (false && (seen & bit) != 0)"),
    ("aar-data-offset", "common/formats/archive/aar.cpp",
     "current.dataOffset = current.headerOffset + size;",
     "current.dataOffset = current.headerOffset + size - 1;"),
    # archive/cpio
    ("cpio-newc-alignment", "common/formats/archive/cpio.cpp",
     "if (current.headerOffset % 4 != 0)",
     "if (current.headerOffset % 4 > 5)"),
    ("cpio-name-size", "common/formats/archive/cpio.cpp",
     "if (nameSize == 0 || nameSize > MaxNameSize)",
     "if (nameSize > MaxNameSize)"),
    # archive/tar
    ("tar-long-name-limit", "common/formats/archive/tar.cpp",
     "if (path.size() <= 100) {", "if (path.size() <= 101) {"),
    ("tar-long-link-limit", "common/formats/archive/tar.cpp",
     "if (entry.link.size() > 100)", "if (entry.link.size() > 101)"),
    ("tar-size-limit", "common/formats/archive/tar.cpp",
     "if (size > MaxOctal11)", "if (size >= MaxOctal11)"),
    ("xml-entity-gt", "common/base/xml/scanner.cpp",
     "} else if (name == \"gt\") {\n    out += '>';",
     "} else if (name == \"gt\") {\n    out += '<';"),
    ("xml-char-limit", "common/base/xml/scanner.cpp",
     "if (code > 0x10ffff) {", "if (code > 0x110000) {"),
    ("xml-surrogate", "common/base/xml/scanner.cpp",
     "(code >= 0xd800 && code <= 0xdfff) ||",
     "(code >= 0xd800 && code < 0xdfff) ||"),
    # compress
    ("adc-distance", "common/formats/compress/adc.cpp",
     "if (distance > written) {", "if (distance > written + 1) {"),
    ("adc-literal-bound", "common/formats/compress/adc.cpp",
     "if (length > inSize - pos) {", "if (length > inSize - pos + 1) {"),
    ("adc-output-bound", "common/formats/compress/adc.cpp",
     "if (length > outCapacity - written) {",
     "if (length > outCapacity - written + 1) {"),
    # image
    ("partitions-apm-count", "common/formats/image/partitions.cpp",
     "if (i != 0 && i >= count)", "if (i != 0 && i > count)"),
    ("partitions-apm-signature", "common/formats/image/partitions.cpp",
     "if (entry[0] != 'P' || entry[1] != 'M')",
     "if (entry[0] != 'P')"),
    ("udif-read-bound", "common/formats/image/udif.cpp",
     "if (offset > diskSize || size > diskSize - offset) {",
     "if (offset > diskSize || size > diskSize - offset + 1) {"),
    ("udif-block-search", "common/formats/image/udif.cpp",
     "if (blockList[mid].sector <= sector)",
     "if (blockList[mid].sector < sector)"),
    ("udif-table-signature", "common/formats/image/udif.cpp",
     "if (memcmp(table, \"mish\", 4) != 0 || util::readBE32(table + 4) != 1) {",
     "if (memcmp(table, \"mish\", 4) != 0) {"),
    # sdk
    ("sdk-choose-depth", "xc-sdk-gen/src/sdk/choose.cpp",
     "} else if (depth > depths[i]) {", "} else if (depth >= depths[i]) {"),
    ("sdk-choose-patch", "xc-sdk-gen/src/sdk/choose.cpp",
     "|| name.find(\"Patch\") != std::string::npos)", "|| false)"),
    ("sdk-choose-hops", "xc-sdk-gen/src/sdk/choose.cpp",
     "hops < 16 &&", "hops < 1 &&"),
    ("sdk-stripdotslash", "xc-sdk-gen/src/sdk/path.cpp",
     "if (path.compare(0, 2, \"./\") == 0)\n    return path.substr(2);",
     "if (path.compare(0, 2, \"./\") == 0)\n    return path.substr(1);"),
]


class Gap(Exception):
    pass


_groups = set()
_groups_lock = threading.Lock()


def kill_group(pgid):
    try:
        os.killpg(pgid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass


def kill_all_groups():
    with _groups_lock:
        groups = list(_groups)
    for pgid in groups:
        kill_group(pgid)


def run(args, cwd, env=None, timeout=1800):
    """Like subprocess.run, but in a new session: on a timeout, the whole
    process group is killed, not only the direct child."""
    proc = subprocess.Popen(args, cwd=cwd, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT,
                            universal_newlines=True, start_new_session=True)
    with _groups_lock:
        _groups.add(proc.pid)
    try:
        try:
            out, _ = proc.communicate(timeout=timeout)
        except BaseException:
            # Timeout, Ctrl-C or any other error.
            kill_group(proc.pid)
            proc.communicate()
            raise
        # Also stray background processes of a command that ended.
        kill_group(proc.pid)
    finally:
        with _groups_lock:
            _groups.discard(proc.pid)
    return subprocess.CompletedProcess(args, proc.returncode, out)


def on_signal(signum, frame):
    kill_all_groups()
    sys.exit(128 + signum)


def install_cleanup():
    atexit.register(kill_all_groups)
    for name in ("SIGTERM", "SIGHUP"):
        if hasattr(signal, name):
            signal.signal(getattr(signal, name), on_signal)


def self_check():
    """A command that starts background children and hangs must leave no
    process after the timeout."""
    work = tempfile.mkdtemp(prefix="xc-sdk-gen-mutate-check-")
    pidfile = os.path.join(work, "pids")
    script = ("sleep 600 & echo $! >> '%s'; sleep 600 & echo $! >> '%s'; "
              "sleep 600" % (pidfile, pidfile))
    try:
        run(["sh", "-c", script], work, None, timeout=2)
        print("self-check: the timeout did not happen")
        return 1
    except subprocess.TimeoutExpired:
        pass
    pids = [int(x) for x in open(pidfile).read().split()]
    alive = []
    for pid in pids:
        try:
            os.kill(pid, 0)
            # A zombie that init has not collected yet counts as gone.
            with open("/proc/%d/stat" % pid) as f:
                if f.read().rsplit(")", 1)[1].split()[0] != "Z":
                    alive.append(pid)
        except (ProcessLookupError, FileNotFoundError):
            pass
        except OSError:
            alive.append(pid)
    shutil.rmtree(work, ignore_errors=True)
    if len(pids) != 2 or alive:
        print("self-check: FAILED, %d of %d background processes still run" %
              (len(alive), len(pids)))
        for pid in alive:
            try:
                os.kill(pid, signal.SIGKILL)
            except OSError:
                pass
        return 1
    print("self-check: ok, no process is left after a timeout")
    return 0


def copy_sources(dest):
    """The tool, common/ and the test framework, without build output."""
    for name in ("xc-sdk-gen", "common", "test-framework"):
        ignore = shutil.ignore_patterns("obj", "obj-coverage", "*.o",
                                        "xc-sdk-gen", ".git")
        if name == "xc-sdk-gen":
            shutil.copytree(os.path.join(REPO, name),
                            os.path.join(dest, name),
                            ignore=shutil.ignore_patterns(
                                "obj", "obj-coverage", ".git"),
                            symlinks=True)
            for stale in ("xc-sdk-gen", "xc-sdk-gen.exe"):
                path = os.path.join(dest, name, stale)
                if os.path.isfile(path):
                    os.remove(path)
        else:
            shutil.copytree(os.path.join(REPO, name),
                            os.path.join(dest, name), ignore=ignore,
                            symlinks=True)


def suite_of(path):
    return "common" if path.startswith("common/") else "xc-sdk-gen"


def build(tree, env, jobs, suite):
    make_dir = os.path.join(tree, suite)
    if suite == "xc-sdk-gen":
        make_dir = os.path.join(make_dir, "tests")
    result = run(["make", "--no-print-directory", "-j%d" % jobs, "-C",
                  make_dir, "all"], tree, env)
    return result.returncode == 0, result.stdout


def tests(tree, env, suite):
    if suite == "xc-sdk-gen":
        binary = os.path.join(tree, "xc-sdk-gen", "tests", "obj",
                              "unit-tests")
    else:
        binary = os.path.join(tree, "common", "obj", "unit-tests")
    try:
        result = run([binary, "--no-color"], os.path.join(tree, suite),
                      env, timeout=600)
    except subprocess.TimeoutExpired:
        # A variant that hangs is found, too.
        return 1, ["(the tests did not end in 10 minutes)"]
    failed = re.findall(r"^\[\s*FAILED\s*\]\s*\[[^\]]*\]\s*(.*)$",
                        result.stdout, re.M)
    return result.returncode, failed


def one(base, work, variant, env, keep):
    name, path, old, new = variant
    tree = os.path.join(work, "v-" + name)
    shutil.copytree(base, tree, symlinks=True)
    target = os.path.join(tree, path)
    suite = suite_of(path)
    text = open(target, encoding="utf-8").read()
    if text.count(old) != 1:
        raise Gap("%s: the text occurs %d times in %s" %
                  (name, text.count(old), path))
    open(target, "w", encoding="utf-8").write(text.replace(old, new))
    ok, output = build(tree, env, 4, suite)
    if not ok:
        shutil.rmtree(tree, ignore_errors=True)
        raise Gap("%s: the changed source does not build:\n%s" %
                  (name, output[-1500:]))
    status, failed = tests(tree, env, suite)
    if not keep:
        shutil.rmtree(tree, ignore_errors=True)
    return name, status, failed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("-j", type=int,
                        default=max(1, (os.cpu_count() or 4) // 4))
    parser.add_argument("-k", action="store_true")
    parser.add_argument("--self-check", action="store_true")
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    install_cleanup()
    if args.self_check:
        sys.exit(self_check())

    chosen = [v for v in VARIANTS
              if not args.names or any(v[0].startswith(n) for n in args.names)]
    names = [v[0] for v in VARIANTS]
    if len(set(names)) != len(names):
        sys.exit("mutate.py: a name is used twice")
    if not chosen:
        sys.exit("mutate.py: no such variant")

    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"),
           "HOME": os.environ.get("HOME", "/"), "SANITIZE": "",
           "TMPDIR": os.environ.get("TMPDIR", "/tmp")}
    work = tempfile.mkdtemp(prefix="xc-sdk-gen-mutate-")
    base = os.path.join(work, "base")
    os.makedirs(base)
    copy_sources(base)
    print("building the unchanged sources in %s ..." % work, flush=True)
    for suite in ("common", "xc-sdk-gen"):
        if not any(suite_of(v[1]) == suite for v in chosen):
            continue
        ok, output = build(base, env, os.cpu_count() or 4, suite)
        if not ok:
            sys.exit("mutate.py: the unchanged sources do not build:\n" +
                     output[-2000:])
        status, failed = tests(base, env, suite)
        if status != 0:
            sys.exit("mutate.py: the unchanged sources fail %d tests: %s" %
                     (len(failed), ", ".join(failed[:3])))

    gaps = 0
    with concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        futures = [pool.submit(one, base, work, v, env, args.k)
                   for v in chosen]
        for future in futures:
            try:
                name, status, failed = future.result()
            except Gap as gap:
                print("GAP  " + str(gap), flush=True)
                gaps += 1
                continue
            if status == 0:
                print("GAP  %-34s no test fails" % name, flush=True)
                gaps += 1
            else:
                print("ok   %-34s %3d fail, first: %s" %
                      (name, len(failed), failed[0] if failed else "?"),
                      flush=True)

    print("%d variants, %d gaps" % (len(chosen), gaps))
    if args.k:
        print("kept: " + work)
    else:
        shutil.rmtree(work, ignore_errors=True)
    sys.exit(1 if gaps else 0)


if __name__ == "__main__":
    main()
