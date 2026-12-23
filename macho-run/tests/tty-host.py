#!/usr/bin/env python3
"""The host side of selftest/tty-settings.c and selftest/tty-password.c.

    tty-host.py <tty-settings> <tty-password> <macho-run> [loader options...]

Every case gets a pseudo terminal of its own. A process that leads its session plays the shell: it starts macho-run as
a job, in the foreground or background, and reports stops and the end. Prints a line per failed case and exits with
the number of failures.
"""
import fcntl
import os
import select
import signal
import struct
import sys
import termios
import time
import traceback

TIMEOUT = 60


class Failed(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


class Job:
    def __init__(self, argv, background=False, prepare=None):
        self.master, self.slave = os.openpty()
        if prepare:
            prepare(self.slave)
        self.original = termios.tcgetattr(self.slave)
        self.output = b""
        events_r, events_w = os.pipe()
        commands_r, commands_w = os.pipe()
        self.shell = os.fork()
        if self.shell == 0:
            try:
                os.close(events_r)
                os.close(commands_w)
                os.close(self.master)
                self.run_shell(argv, background, events_w, commands_r)
            except BaseException:
                traceback.print_exc()
            os._exit(99)
        os.close(events_w)
        os.close(commands_r)
        self.events, self.commands = events_r, commands_w
        self.event_buffer = b""
        self.pid = int(self.event().split()[1])

    def run_shell(self, argv, background, events, commands):
        os.setsid()
        fcntl.ioctl(self.slave, termios.TIOCSCTTY, 0)
        signal.signal(signal.SIGTTOU, signal.SIG_IGN)
        job = os.fork()
        if job == 0:
            os.setpgid(0, 0)
            if not background:
                os.tcsetpgrp(self.slave, os.getpid())
            signal.signal(signal.SIGTTOU, signal.SIG_DFL)
            for fd in range(3):
                os.dup2(self.slave, fd)
            os.execv(argv[0], argv)
        try:
            os.setpgid(job, job)
        except OSError:
            pass
        os.write(events, b"pid %d\n" % job)
        while True:
            _, status = os.waitpid(job, os.WUNTRACED)
            if os.WIFSTOPPED(status):
                os.tcsetpgrp(self.slave, os.getpgrp())  # as a shell does
                os.write(events, b"stopped %d\n" % os.WSTOPSIG(status))
                if os.read(commands, 1) == b"f":  # fg, else bg
                    os.tcsetpgrp(self.slave, job)
                os.killpg(job, signal.SIGCONT)
            else:
                code = -os.WTERMSIG(status) if os.WIFSIGNALED(status) else os.WEXITSTATUS(status)
                os.write(events, b"end %d\n" % code)
                os._exit(0)

    def pump(self, deadline):
        """Takes what the job writes; true when the shell has an event."""
        left = deadline - time.monotonic()
        check(left > 0, "timeout, output %r" % self.output)
        ready = select.select([self.events, self.master], [], [], left)[0]
        if self.master in ready:
            self.output += os.read(self.master, 4096)
        return self.events in ready

    def event(self):
        deadline = time.monotonic() + TIMEOUT
        while b"\n" not in self.event_buffer:
            if self.pump(deadline):
                data = os.read(self.events, 4096)
                check(data, "the shell ended")
                self.event_buffer += data
        line, self.event_buffer = self.event_buffer.split(b"\n", 1)
        return line.decode()

    def expect(self, text):
        deadline = time.monotonic() + TIMEOUT
        while text not in self.output:
            if self.event_buffer or self.pump(deadline):
                # Output that the job wrote before it ended may still be on the way.
                while text not in self.output and select.select([self.master], [], [], 0.2)[0]:
                    self.output += os.read(self.master, 4096)
                if text not in self.output:
                    raise Failed("%r did not come: %s, output %r" % (text, self.event(), self.output))

    def settings(self):
        return termios.tcgetattr(self.slave)

    def echo(self):
        return bool(self.settings()[3] & termios.ECHO)

    def type(self, data):
        os.write(self.master, data)

    def fg(self):
        os.write(self.commands, b"f")

    def bg(self):
        os.write(self.commands, b"b")

    def set_echo(self, on):
        t = self.settings()
        t[3] = t[3] | termios.ECHO if on else t[3] & ~termios.ECHO
        termios.tcsetattr(self.slave, termios.TCSANOW, t)

    def end(self, status, restored=True):
        line = self.event()
        check(line.startswith("end ") and int(line.split()[1]) in status,
              "ended with '%s', expected %s, output %r" % (line, status, self.output))
        if restored:
            check(self.settings() == self.original, "settings not restored: %r != %r"
                  % (self.settings()[:4], self.original[:4]))

    def close(self):
        try:
            os.killpg(self.pid, signal.SIGKILL)
        except OSError:
            pass
        try:
            os.kill(self.shell, signal.SIGKILL)
        except OSError:
            pass
        os.waitpid(self.shell, 0)
        for fd in (self.master, self.slave, self.events, self.commands):
            os.close(fd)


def helper_of(pid):
    """The helper of --native, None under Unicorn."""
    for entry in os.listdir("/proc"):  # some kernels have no /proc/<pid>/task/<tid>/children
        if not entry.isdigit():
            continue
        try:
            with open("/proc/%s/stat" % entry) as f:
                parent = f.read().rsplit(")", 1)[1].split()[1]
        except OSError:
            continue
        if int(parent) == pid:
            return int(entry)
    return None


def echo_off(fd):
    """As a shell has the terminal while it reads a command line."""
    t = termios.tcgetattr(fd)
    t[3] &= ~termios.ECHO
    termios.tcsetattr(fd, termios.TCSANOW, t)


def add_host_bits(fd):
    """Bits that Darwin does not have: a tcsetattr of the program must not clear them."""
    t = termios.tcgetattr(fd)
    t[1] |= termios.OFDEL
    termios.tcsetattr(fd, termios.TCSANOW, t)


def main():
    program, password, emu_run = sys.argv[1], sys.argv[2], sys.argv[3]
    loader = [emu_run] + sys.argv[4:]
    native = "--native" in loader
    cases = {}

    def case(f):
        cases[f.__name__.replace("_", " ")] = f
        return f

    def job(*args, options=(), **kw):
        return Job(loader + list(options) + [program] + list(args), **kw)

    @case
    def single_keys(open_job):
        j = open_job(job("raw"))
        j.expect(b"ready")
        check(not j.echo(), "echo still on")
        j.type(b"x")
        j.expect(b"got x")
        j.end([0])

    @case
    def dev_tty(open_job):
        j = open_job(job("devtty"))
        j.end([0])

    @case
    def host_bits_and_disabled_characters(open_job):
        j = open_job(job("keep", prepare=add_host_bits))
        j.expect(b"ready")
        check(j.settings()[1] & termios.OFDEL, "a bit of the host was cleared")
        check(j.settings()[6][termios.VQUIT] == b"\0", "VQUIT not disabled: %r" % j.settings()[6][termios.VQUIT])
        j.type(b"\n")
        j.end([0])

    for how, status in [("exit", [0]), ("abort", [-signal.SIGABRT]), ("segv", [112, -signal.SIGSEGV]),
                        ("kill", [-signal.SIGKILL, 137]), ("term", [-signal.SIGTERM])]:
        def restore(open_job, how=how, status=status):
            open_job(job("leave", how)).end(status)
        cases["restore after " + how] = restore

    for name, how in [("timeout in a loop", "loop"), ("timeout in a read", "wait")]:
        def timeout(open_job, how=how):
            open_job(job("leave", how, options=["--timeout", "2"])).end([117])
        cases["restore after " + name] = timeout

    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP, signal.SIGQUIT):
        def signalled(open_job, sig=sig):
            j = open_job(job("leave", "wait"))
            j.expect(b"ready")
            check(not j.echo(), "echo still on")
            os.kill(j.pid, sig)
            j.end([-sig])
        cases["restore after %s to the loader" % sig.name] = signalled

    if native:
        @case
        def restore_after_SIGTERM_to_the_helper(open_job):
            j = open_job(job("leave", "spin"))
            j.expect(b"ready")
            helper = helper_of(j.pid)
            check(helper, "no helper")
            os.kill(helper, signal.SIGTERM)
            j.end([119])

    @case
    def forked_child_keeps_the_settings(open_job):
        j = open_job(job("fork"))
        j.expect(b"ready")
        check(not j.echo(), "echo on again")
        j.type(b"\n")
        j.end([0])

    @case
    def nested_run_keeps_the_settings(open_job):
        j = open_job(job("nested"))
        j.expect(b"ready")
        check(not j.echo(), "echo on again")
        j.type(b"\n")
        j.end([0])

    @case
    def nested_run_behind_a_host_shell(open_job):
        j = open_job(job("nested-shell", options=["--env", "LOADER=" + " ".join(loader)]))
        j.expect(b"ready")
        check(not j.echo(), "echo on again")
        j.type(b"\n")
        j.end([0])

    @case
    def restore_after_execve(open_job):
        open_job(job("exec")).end([0])

    @case
    def window_size(open_job):
        j = open_job(job("winch"))
        j.expect(b"ready")
        fcntl.ioctl(j.master, termios.TIOCSWINSZ, struct.pack("HHHH", 41, 133, 0, 0))
        j.end([0])

    @case
    def stop_and_continue(open_job):
        j = open_job(job("stop"))
        j.expect(b"ready")
        quiet = j.settings()
        j.type(b"\x1a")
        line = j.event()
        check(line == "stopped %d" % signal.SIGTSTP, "no stop: " + line)
        check(j.settings() == j.original, "settings not restored for the shell")
        j.fg()
        deadline = time.monotonic() + TIMEOUT
        while j.settings() != quiet:
            check(time.monotonic() < deadline, "settings of the program not back after fg")
            time.sleep(0.01)
        j.type(b"\n")
        j.end([0])

    @case
    def stop_with_a_handler(open_job):
        j = open_job(job("stop-handle"))
        j.expect(b"ready")
        j.type(b"\x1a")
        line = j.event()
        check(line == "stopped %d" % signal.SIGTSTP, "no stop: " + line)
        check(j.settings() == j.original, "settings not restored for the shell")
        j.output = b""
        j.fg()
        j.expect(b"ready")
        check(not j.echo(), "echo on again")
        j.type(b"\n")
        j.end([0])

    @case
    def ignored_stop_signal(open_job):
        j = open_job(job("stop-ignore"))
        j.expect(b"ready")
        j.type(b"\x1a\n")
        j.end([0])

    @case
    def background_stops_by_SIGTTOU(open_job):
        j = open_job(job("bg-stop", background=True))
        line = j.event()
        check(line == "stopped %d" % signal.SIGTTOU, "no stop: " + line)
        check(j.settings() == j.original, "settings changed in the background")
        j.fg()
        j.end([0])

    @case
    def fg_of_a_background_job_restores_the_settings_of_the_foreground(open_job):
        j = open_job(job("bg-stop", background=True, prepare=echo_off))
        line = j.event()
        check(line == "stopped %d" % signal.SIGTTOU, "no stop: " + line)
        j.set_echo(True)  # the shell puts them back before fg
        j.original = j.settings()
        j.fg()
        j.end([0])

    @case
    def ending_after_bg_leaves_the_terminal_to_the_shell(open_job):
        j = open_job(job("stop-bg"))
        j.expect(b"ready")
        j.type(b"\x1a")
        line = j.event()
        check(line == "stopped %d" % signal.SIGTSTP, "no stop: " + line)
        j.set_echo(False)  # the shell reads a command line
        shell = j.settings()
        j.bg()
        j.end([0], restored=False)
        check(j.settings() == shell, "the settings of the shell were changed")

    for mode in ("bg-ignore", "bg-block", "bg-handle"):
        def background(open_job, mode=mode):
            open_job(job(mode, background=True)).end([0])
        cases["background " + mode[3:] + "s SIGTTOU"] = background

    for function in ("readpassphrase", "getpass"):
        def secret(open_job, function=function):
            j = open_job(Job(loader + [password, function]))
            j.expect(b"Pass:")
            j.type(b"secret\n")
            j.expect(b"ok")
            check(b"secret" not in j.output, "the password shows: %r" % j.output)
            j.end([0])
        cases[function + " hides the password"] = secret

    failures = 0
    only = os.environ.get("TTY_CASES")
    for name, f in cases.items():
        if only and only not in name:
            continue
        jobs = []

        def open_job(j):
            jobs.append(j)
            return j

        try:
            f(open_job)
        except (Failed, OSError) as e:
            print("FAIL tty %s: %s" % (name, e), flush=True)
            failures += 1
        finally:
            for j in jobs:
                j.close()
    return failures


if __name__ == "__main__":
    sys.exit(main())
