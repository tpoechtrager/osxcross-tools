#!/usr/bin/env python3
# Sends packets to a native helper (src/native-runner, format in protocol.h) as the loader does, and packets that it
# has to refuse. Usage: helper.py <helper> x86_64|i386|arm64|arm
import array, os, signal, socket, struct, subprocess, sys, time

PRIVATE, CTX_SAVE, CTX_RESTORE, SPAWN, SPAWN_ARGS, REAL_THREADS = 3, 4, 5, 7, 8, 9
FORK_LIFE, FORK, CONFIRM = 13, 14, 20
TRAP_SYSCALL, TRAP_APPLIED = 0, 6
CODE = 0x10000000  # where the program of the test is mapped

# registers: number, bytes of each, slots of sp, pc and the flags with their value at the start; then the code of a
# program that makes one system call
ARCHS = {
    "x86_64": (18, 8, 7, 10, 17, 0x202, bytes.fromhex("b8010000000f050f0b")),
    "i386": (10, 4, 7, 8, 9, 0x202, bytes.fromhex("b801000000cd800f0b")),
    "arm64": (34, 8, 31, 32, 33, 0, struct.pack("<II", 0xd2801588, 0xd4000001)),
    "arm": (18, 4, 13, 15, 16, 0x10, struct.pack("<II", 0xe3a07014, 0xef000000)),
}
helper, arch = sys.argv[1], sys.argv[2]
NREGS, WSIZE, SP, PC, FLAGS, FLAGS_VALUE, PROGRAM = ARCHS[arch]
BLOCK = NREGS * WSIZE


class Helper:
    def __init__(self):
        self.sock, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        fd = theirs.fileno()
        self.process = subprocess.Popen([helper], pass_fds=[3], preexec_fn=lambda: os.dup2(fd, 3))
        theirs.close()
        self.sock.settimeout(5)

    def send(self, ops, fds=(), run=0, regs=None, nops=None, extra=b""):
        data = struct.pack("<QQQ", len(ops) if nops is None else nops, run, 0) + (regs or bytes(BLOCK))
        for op in ops:
            data += struct.pack("<4Q", *(list(op) + [0] * (4 - len(op))))
        rights = [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", fds))] if fds else []
        self.sock.sendmsg([data + extra], rights)

    def receive(self):
        """The kind of the next message of the helper, or None at the end of the channel."""
        data = self.sock.recv(4096)
        return struct.unpack_from("<Q", data, BLOCK)[0] if data else None

    def start(self):
        """Maps the program and runs it up to its system call."""
        memory = os.memfd_create("program")
        os.ftruncate(memory, 8192)
        os.pwrite(memory, PROGRAM, 0)
        regs = [0] * NREGS
        regs[SP], regs[PC], regs[FLAGS] = CODE + 8192 - 64, CODE, FLAGS_VALUE
        self.send([(PRIVATE, CODE, 8192, 7)], [memory], run=1,
                  regs=struct.pack("<%d%s" % (NREGS, "Q" if WSIZE == 8 else "I"), *regs))
        os.close(memory)
        kind = self.receive()
        assert kind == TRAP_SYSCALL, "the program of the test did not start: %s" % kind

    def interrupt(self, sig):
        """Sends the signal once the helper waits for a message."""
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            with open("/proc/%d/stat" % self.process.pid) as stat:
                if stat.read().rsplit(")", 1)[1].split()[0] == "S":
                    break
            time.sleep(0.001)
        self.process.send_signal(sig)

    def end(self):
        self.sock.close()
        try:
            return self.process.wait(5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            return self.process.wait()


failed = 0


def check(name, wanted, packets, running=False, sig=None):
    """Sends the packets. 'wanted' is the exit status of the helper, or None when it has to take them all."""
    global failed
    h = Helper()
    got = None
    try:
        if running:
            h.start()
        if sig:
            h.interrupt(sig)
        for packet in packets:
            h.send(**packet)
        if wanted is None:
            kind = h.receive()
            got = None if kind == TRAP_APPLIED else "answer %s" % kind
        else:
            while h.receive() is not None:  # answers to what it took
                got = "took the packet"
                break
    except (OSError, AssertionError) as error:
        got = str(error)
    status = h.end()
    if wanted is not None and got is None:
        got = None if status == wanted else "exit status %d" % status
    if got is not None:
        failed = 1
        print("%s %s: %s (expected %s)" % (arch, name, got, wanted or "an answer"))


fd = os.open("/dev/null", os.O_RDONLY)
table = os.memfd_create("table")
os.ftruncate(table, 8192 * 512)
confirm = {"ops": [(CONFIRM,)]}

check("whole message", None, [confirm])
check("saved context", None, [{"ops": [(CTX_SAVE, 1), (CTX_RESTORE, 1), (CONFIRM,)]}], running=True)
# two operations (SET_NAME) first, so that the buffer of the helper still has a second one
check("short message", 120, [{"ops": [(10,), (10,)]}, {"ops": [(CONFIRM,)], "nops": 2}])
# 128 operations (MAX_OPS) fill the buffer of a 64-bit helper: only the truncation shows what follows them
check("long message", 120, [{"ops": [(10,)] * 127 + [(CONFIRM,)], "extra": bytes(8)}])
check("descriptor too many", 121, [{"ops": [(CONFIRM,)], "fds": [fd]}])
check("descriptor missing", 121, [{"ops": [(FORK_LIFE,), (FORK_LIFE,), (CONFIRM,)], "fds": [fd]}])
check("SPAWN without SPAWN_ARGS", 121, [{"ops": [(SPAWN,), (CONFIRM,)], "fds": [fd]}])
check("SPAWN_ARGS alone", 121, [{"ops": [(SPAWN_ARGS,), (CONFIRM,)]}])
check("FORK before the end", 121, [{"ops": [(FORK_LIFE,), (FORK,), (CONFIRM,)], "fds": [fd, fd]}])
check("record number", 121, [{"ops": [(REAL_THREADS, 100000 << 8 | WSIZE), (CONFIRM,)], "fds": [table]}])
check("unknown operation", 121, [{"ops": [(99,), (CONFIRM,)]}], running=True)
check("context never saved", 125, [{"ops": [(CTX_RESTORE, 100), (CONFIRM,)]}], running=True)
def open_descriptors(operations, fds):
    """How many descriptors the helper holds after the message."""
    h = Helper()
    h.send(operations, fds)
    assert h.receive() == TRAP_APPLIED
    count = len(os.listdir("/proc/%d/fd" % h.process.pid))
    h.end()
    return count


# the first of two FORK_LIFE descriptors is closed, which no FORK has taken
one = open_descriptors([(FORK_LIFE,), (CONFIRM,)], [fd])
two = open_descriptors([(FORK_LIFE,), (FORK_LIFE,), (CONFIRM,)], [fd, fd])
if one != two:
    failed = 1
    print("%s second FORK_LIFE: %d descriptors open (expected %d)" % (arch, two, one))
# a sent signal that the helper handles, while it waits for a message
check("signal while waiting", None, [confirm], running=True, sig=signal.SIGTRAP)
sys.exit(failed)
