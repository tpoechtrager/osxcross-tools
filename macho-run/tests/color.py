#!/usr/bin/env python3
"""The colors of the messages of the loader, run by tests/mode.sh.

    color.py <macho-run> <mode program> <other-architecture program> [<arm64 macOS program> [<arm64e program>]]

The messages are read from a pseudo terminal and from a pipe. Prints a line per failed case and exits with the number
of failures.
"""
import os
import re
import subprocess
import sys

R, PROG, FOREIGN = sys.argv[1:4]
MACOS = sys.argv[4] if len(sys.argv) > 4 else ""
ARM64E = sys.argv[5] if len(sys.argv) > 5 else ""

ERROR, WARNING, NOTE, STRONG, OPTION = "1;31", "1;33", "1;36", "1", "36"
failed = 0


def c(code, text):
    return "\033[%sm%s\033[0m" % (code, text)


def run(argv, tty, env):
    e = {k: v for k, v in os.environ.items() if k not in ("NO_COLOR", "TERM")}
    e["TERM"] = "xterm"
    e.update(env)
    e = {k: v for k, v in e.items() if v is not None}
    if tty:
        master, slave = os.openpty()
    else:
        master, slave = os.pipe()
    # The input stays open and empty, for the program that waits for it.
    p = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=slave, env=e)
    os.close(slave)
    out = b""
    while True:
        try:
            data = os.read(master, 4096)
        except OSError:  # the terminal has no writer left
            break
        if not data:
            break
        out += data
        if b"waiting for a debugger" in out and out.endswith(b"\n"):
            p.kill()
    p.wait()
    p.stdin.close()
    os.close(master)
    text = out.decode()
    return text.replace("\r\n", "\n") if tty else text


def case(name, args, parts, env={}):
    """PARTS: texts with escape sequences that the message on a terminal contains."""
    global failed
    argv = [R] + args
    colored = run(argv, True, env)
    plain = run(argv, False, env)
    if "--gdb" in args:  # every run gets another free port
        colored, plain = (re.sub(r":\d+\n", ":PORT\n", t) for t in (colored, plain))
        parts = [re.sub(r":\d+\n", ":PORT\n", t) for t in parts]
    bad = [p for p in parts if p not in colored]
    if bad:
        bad = "no %r in %r" % (bad[0], colored)
    elif "\033" in plain:
        bad = "color in a pipe: %r" % plain
    elif re.sub("\033\\[[0-9;]*m", "", colored) != plain:
        bad = "other text on a terminal: %r, in a pipe: %r" % (colored, plain)
    else:
        for off in ({"NO_COLOR": "1"}, {"TERM": "dumb"}, {"TERM": None}):
            got = run(argv, True, dict(env, **off))
            if "--gdb" in args:
                got = re.sub(r":\d+\n", ":PORT\n", got)
            if got != plain:
                bad = "with %s: %r" % (off, got)
    if not bad and run(argv, True, dict(env, NO_COLOR="")).count("\033") != colored.count("\033"):
        bad = "an empty NO_COLOR turns the colors off"
    if bad:
        failed += 1
        print("FAIL color: %s: %s" % (name, bad))


case("usage error", ["--native", "--unicorn", PROG],
     [c(ERROR, "macho-run: error:") + " " + c(OPTION, "--unicorn") + " and " + c(OPTION, "--native") + " are"])
case("loader error", ["--trace=/nonexistent/trace", PROG],
     [c(ERROR, "macho-run:") + " " + c(OPTION, "--trace") + ": cannot open "])
case("crash", [PROG, "sigill"],
     [c(ERROR, "macho-run:") + " program terminated by " + c(STRONG, "SIGILL") + ": " + "\033[1minstruction "])
case("time limit in a host call", ["--timeout", "0.2", PROG, "wait"],
     [c(ERROR, "macho-run:") + " time limit reached while"])
case("Unicorn", [FOREIGN], [c(NOTE, "macho-run:") + " \033[1m", " host\033[0m: running in"])
if "running in dynarmic" in run([R, FOREIGN], False, {}):
    case("dynarmic", [FOREIGN], ["try " + c(OPTION, "--unicorn") + "."])
case("debugger", ["--unicorn", "--gdb", "0", PROG], [c(NOTE, "macho-run:") + " waiting for a debugger"])
if MACOS:  # an aarch64 host
    case("CPU warning", [MACOS],
         [c(WARNING, "macho-run:") + " Your CPU lacks \033[1m", "Use " + c(OPTION, "--unicorn") + " to emulate"],
         {"MACHO_RUN_TEST_CPU_WITHOUT": "lse,rdm"})
if ARM64E:
    case("warning", ["--no-ptrauth", "--unicorn", ARM64E],
         [c(WARNING, "macho-run:") + " pointer authentication is not performed for this arm64e program ("
          + c(OPTION, "--no-ptrauth") + ")"])
sys.exit(failed)
