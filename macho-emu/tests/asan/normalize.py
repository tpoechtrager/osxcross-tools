#!/usr/bin/env python3
# normalize.py: reduce an ASan report on stdin to what must be the same on every host: the error text, the frames of
# the program and of the ASan runtime with their source lines, and the legends. Addresses, process ids, thread
# numbers of unrelated parts, offsets and the frames of other libraries (libdyld, libSystem, ...) vary.
import re, sys

SOURCE = re.compile(r'\.(c|cc|cpp|cxx|h|hpp)(:\d+(:\d+)?)?$')
FRAME = re.compile(r'^(\s*)#(\d+) 0x[0-9a-f]+(?: in (.*))?$')


def frame(rest, prog):
    # "func file:line:col", "func+0xoff (module:arch+0xoff)", "func (module+0xoff)", "func file:line (module+0xoff)"
    m = re.match(r'^(\S.*?) (\S+\.(?:c|cc|cpp|cxx|h|hpp):\d+(?::\d+)?)(?: \(.*\))?$', rest)
    if m and re.search(r'\.(?:h|hpp):', m.group(2)):
        return None   # inlined library code (libc++ headers): the names depend on the library version
    if m:
        f, loc = m.group(1), m.group(2)
        loc = re.sub(r'(:\d+):\d+$', r'\1', loc.rsplit('/', 1)[-1])   # no columns: atos and llvm-symbolizer differ
        return '%s %s' % (re.sub(r'\+0x[0-9a-f]+$', '', f), loc)
    m = re.match(r'^(\S.*?) \(([^:+)]+)(?::[a-z0-9_]+)?(?:\+0x[0-9a-f]+)?\)$', rest)
    if m:
        mod = m.group(2).rsplit('/', 1)[-1]
        if mod.startswith('libclang_rt') or mod == prog:
            return '%s (%s)' % (re.sub(r'\+0x[0-9a-f]+$', '', m.group(1)), mod)
    return None


def main():
    prog = sys.argv[1] if len(sys.argv) > 1 else ''
    out = []
    n = None
    shadow = False
    for line in sys.stdin.read().splitlines():
        line = line.rstrip()
        m = FRAME.match(line)
        if m:
            if n is None:
                n = 0
            f = frame(m.group(3) or '', prog)
            if f is not None and re.match(r'^\S+\.cold\.\d+ \(libclang_rt', f):
                continue   # a part of a runtime function that the compiler of Xcode's runtime moved out
            if f is not None:
                out.append('#%d %s' % (n, f))
                n += 1
            continue
        m = re.match(r'^(\s*)#(\d+) 0x[0-9a-f]+ +\(([^:+)]+)(?::[a-z0-9_]+)?(?:\+0x[0-9a-f]+)?\)$', line)
        if m:   # symbolize=0: the module only
            mod = m.group(3).rsplit('/', 1)[-1]
            if mod.startswith('libclang_rt') or mod == prog:
                out.append('#%d (%s)' % (n if n is not None else 0, mod))
                n = (n if n is not None else 0) + 1
            continue
        n = None
        if re.match(r'^\s*(=>)?0x[0-9a-f]+: ', line) or re.match(r'^\s*=>', line):
            continue   # shadow rows depend on the layout of the host
        if re.match(r'^ +([0-9a-f]{2} +)*[0-9a-f]{2}$', line) or re.match(r'^ +\^( ~)*$', line):
            continue   # UBSan's dump of the bytes around a misaligned address
        if line.startswith('Shadow bytes around'):
            out.append(line)
            continue
        if line.startswith('AddressSanitizer:DEADLYSIGNAL'):
            out.append(re.sub(r'==\d+==', '==PID==', line))
            continue
        if re.match(r'^\s*[\w\[\]]+ = 0x[0-9a-f]+(\s+[\w\[\]]+ = 0x[0-9a-f]+)*\s*$', line):
            continue   # register values (x86_64: rax = ..., arm64: x[0] = ...)
        line = re.sub(r'^==\d+==', '==PID==', line)
        line = re.sub(r'^==PID==Hint: (\w+ points to the zero page)', r'==PID==HINT: \1', line)   # Xcode's runtime
        line = re.sub(r'0x[0-9a-f]+', '0xADDR', line)
        line = re.sub(r'\bpid \d+', 'pid N', line)
        line = re.sub(r'(UndefinedBehaviorSanitizer: .* sp 0xADDR) T\d+\)', r'\1 T)', line)   # the thread id of a fatal signal is the pthread id on macOS
        line = re.sub(r'(?:/[\w.+-]+)+/', '', line)   # directories of paths
        line = re.sub(r'^(SUMMARY: AddressSanitizer: \S+ \S+\.\w+:\d+):\d+ in ', r'\1 in ', line)
        line = re.sub(r'^(SUMMARY: UndefinedBehaviorSanitizer: (?:SEGV|FPE|BUS|ILL) \S+\.\w+:\d+):\d+ in ', r'\1 in ', line)   # the Mac's summary has no column
        line = re.sub(r"(defined in '[^']*?)(:\d+)+'", r"\1'", line)   # atos gives no line for a global, llvm-symbolizer does
        line = re.sub(r'\(([^()]*)\+0xADDR\)', r'(\1)', line)
        line = re.sub(r':(x86_64h?|arm64e?|i386)\)', ':ARCH)', line)   # module:arch in the summary of symbolize=0
        if line.startswith('==PID==') and re.search(r'(Parsing|Mapped|Reading|Failed|Hint|Using|Reserve|libdispatch)', line) and 'ERROR' not in line:
            continue
        if re.search(r'(MallocStackLogging|Dyld|malloc\[\d+\]|\bmalloc: )', line):
            continue
        if re.match(r'^(Thread T\d+.*) (created|at) ', line) is None and re.match(r'^\s*$', line):
            out.append('')
            continue
        line = re.sub(r'^(#\d+ \S+ \S+\.(?:c|cc|cpp|cxx|h|hpp):\d+)(?::\d+)?$', r'\1', line)   # frame of a variable: atos adds :0
        out.append(line)
    # one blank line between blocks, none at the ends
    text = re.sub(r'\n{3,}', '\n\n', '\n'.join(out)).strip('\n')
    print(text)


main()
