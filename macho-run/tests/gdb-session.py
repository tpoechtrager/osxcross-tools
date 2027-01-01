#!/usr/bin/env python3
"""A session with the debugger stub (macho-run --gdb) in the GDB remote protocol, for selftest/gdb-session.c.

    gdb-session.py <program> <macho-run> [loader options...]

The symbols of the program are read from its Mach-O file, so that no debugger is needed. Prints a line per failed part
and exits with the number of failures.
"""
import re
import select
import socket
import struct
import subprocess
import sys
import traceback

TIMEOUT = 60


class Failed(Exception):
    pass


def check(ok, what):
    if not ok:
        raise Failed(what)


def symbols(path):
    """The addresses of the symbols of a thin Mach-O file, and the address of its __TEXT segment."""
    data = open(path, "rb").read()
    magic = struct.unpack_from("<I", data)[0]
    wide = magic == 0xfeedfacf
    ncmds = struct.unpack_from("<I", data, 16)[0]
    offset, names, text = (32 if wide else 28), {}, 0
    for _ in range(ncmds):
        command, size = struct.unpack_from("<II", data, offset)
        if command in (0x1, 0x19) and data[offset + 8:offset + 14] == b"__TEXT":
            text = struct.unpack_from("<Q" if wide else "<I", data, offset + 24)[0]
        if command == 0x2:  # LC_SYMTAB
            symoff, count, stroff = struct.unpack_from("<III", data, offset + 8)
            for i in range(count):
                entry = symoff + i * (16 if wide else 12)
                index, kind = struct.unpack_from("<IB", data, entry)
                value = struct.unpack_from("<Q" if wide else "<I", data, entry + 8)[0]
                end = data.index(b"\0", stroff + index)
                if kind & 0xe0 == 0 and kind & 0x0e == 0x0e:  # defined in a section, no debug entry
                    names[data[stroff + index:end].decode()] = value
        offset += size
    return names, text


class Session:
    def __init__(self, program, loader):
        self.process = subprocess.Popen(loader + ["--gdb", "0", program], stdout=subprocess.PIPE,
                                        stderr=subprocess.PIPE)
        line = self.process.stderr.readline().decode()
        found = re.search(r"waiting for a debugger on 127\.0\.0\.1:(\d+)", line)
        check(found, "the loader does not wait for a debugger: " + line)
        self.socket = socket.create_connection(("127.0.0.1", int(found[1])), TIMEOUT)
        self.data = b""
        self.acks = True
        check(self.ask("QStartNoAckMode") == "OK", "QStartNoAckMode")
        self.acks = False
        self.registers = self.read_target()
        names, text = symbols(program)
        images = self.ask("jGetLoadedDynamicLibrariesInfos:x")
        found = re.search(r'"load_address":(\d+),"mod_date":0,"pathname":"[^"]*/gdb-session"', images)
        check(found, "the program is not in the list of images: " + images[:200])
        slide = int(found[1]) - text
        self.symbols = {name: value + slide for name, value in names.items()}

    def send(self, packet):
        body = packet.encode()
        self.socket.sendall(b"$%s#%02x" % (body, sum(body) & 0xff))

    def receive(self, timeout=TIMEOUT):
        self.socket.settimeout(timeout)
        while True:
            found = re.search(rb"\$([^#]*)#..", self.data)
            if found:
                self.data = self.data[found.end():]
                if self.acks:
                    self.socket.sendall(b"+")
                body = re.sub(rb"\}(.)", lambda m: bytes([m[1][0] ^ 0x20]), found[1], flags=re.S)
                return body.decode("latin-1")
            more = self.socket.recv(65536)
            check(more, "the stub closed the connection")
            self.data += more

    def ask(self, packet):
        self.send(packet)
        return self.receive()

    def silent(self, seconds=0.5):
        """Whether nothing comes: the program stays stopped or runs on."""
        return not self.data and not select.select([self.socket], [], [], seconds)[0]

    def read_target(self):
        """(name, bytes, generic) of the registers in the order of g."""
        xml = ""
        while True:
            part = self.ask("qXfer:features:read:target.xml:%x,1000" % len(xml))
            xml += part[1:]
            if part[0] == "l":
                break
        registers = []
        for tag in re.findall(r"<reg [^>]*>", xml):
            attributes = dict(re.findall(r'(\w+)="([^"]*)"', tag))
            registers.append((attributes["name"], int(attributes["bitsize"]) // 8, attributes.get("generic")))
        return registers

    def number(self, name):
        for i, (register, _, generic) in enumerate(self.registers):
            if name in (register, generic):
                return i
        raise Failed("no register " + name)

    def register(self, name, thread=None):
        suffix = ";thread:%x;" % thread if thread else ""
        reply = self.ask("p%x%s" % (self.number(name), suffix))
        check(not reply.startswith("E"), "p %s: %s" % (name, reply))
        return int.from_bytes(bytes.fromhex(reply), "little")

    def write_register(self, name, value, thread=None):
        size = self.registers[self.number(name)][1]
        suffix = ";thread:%x;" % thread if thread else ""
        return self.ask("P%x=%s%s" % (self.number(name), value.to_bytes(size, "little").hex(), suffix))

    def read(self, address, length):
        return bytes.fromhex(self.ask("m%x,%x" % (address, length)))

    def read_int(self, name):
        return int.from_bytes(self.read(self.symbols[name], 4), "little")

    def write_int(self, name, value):
        check(self.ask("M%x,4:%s" % (self.symbols[name], value.to_bytes(4, "little").hex())) == "OK", "M " + name)

    def breakpoint(self, name, on=True, kind=0):
        size = 2 if self.arm32() else 1
        check(self.ask("%s%d,%x,%x" % ("Z" if on else "z", kind, self.symbols[name], size)) == "OK", "Z " + name)

    def arm32(self):
        return any(register == "cpsr" for register, size, _ in self.registers) and self.registers[0][1] == 4

    def resume(self, packet="c"):
        """Continues and returns the stop reply."""
        self.send(packet)
        return self.receive()

    def run_to(self, name, packet="c"):
        self.breakpoint("_" + name if "_" + name in self.symbols else name)
        reply = self.resume(packet)
        check(reply.startswith("T05"), "run to %s: %s" % (name, reply))
        check(self.register("pc") == self.symbols["_" + name], "run to %s: pc" % name)
        self.breakpoint("_" + name, False)
        return reply


def threads(s):
    ids = [int(i, 16) for i in s.ask("qfThreadInfo")[1:].split(",")]
    check(s.ask("qsThreadInfo") == "l" and len(ids) == 2, "the threads: %s" % ids)
    current = int(s.ask("qC")[2:], 16)
    check(current in ids, "qC")
    return current, [i for i in ids if i != current][0]


def registers_of_threads(s):
    current, other = threads(s)
    check(s.ask("T%x" % other) == "OK" and s.ask("Tffff") == "E01", "T")
    check(s.ask("Hc-1") == "OK" and s.ask("Hg%x" % other) == "OK", "Hc, Hg")
    theirs = s.ask("g")
    check(s.ask("Hg0") == "OK", "Hg0")
    mine = s.ask("g")
    check(len(mine) == 2 * sum(size for _, size, _ in s.registers) and mine != theirs, "g of two threads")
    name = next(n for n, _, _ in s.registers if n in ("r15", "esi", "x19", "r6"))
    before = s.register(name), s.register(name, other)
    check(s.write_register(name, 0x1234, other) == "OK", "P of a thread")
    check((s.register(name), s.register(name, other)) == (before[0], 0x1234), "P changes the thread that it names")
    check(s.write_register(name, before[1], other) == "OK", "P back")
    check(s.write_register(name, 0x55) == "OK" and s.register(name) == 0x55, "P")
    check(s.write_register(name, before[0]) == "OK", "P back")
    check(s.ask("p%x;thread:ffff;" % s.number(name)) == "E01", "p of a thread that does not exist")
    check(s.write_register(name, 1, 0xffff) == "E01", "P of a thread that does not exist")
    check(s.ask("Hgffff") == "E01", "Hg of a thread that does not exist")
    # A thread id that is not a number is refused, and nothing is written.
    mine = s.ask("g")
    for bad in ("xyz", "%xz" % other, "1" + "0" * 16):
        for packet in ("T" + bad, "Hg" + bad, "Hc" + bad, "qThreadStopInfo" + bad, "p%x;thread:%s;" % (s.number(name), bad),
                       "P%x=%s;thread:%s;" % (s.number(name), "00" * s.registers[s.number(name)][1], bad)):
            check(s.ask(packet) == "E01", packet + " is refused")
    check(s.ask("T") == "E01" and s.ask("P%x=%s;thread:;" % (s.number(name), "00" * s.registers[s.number(name)][1]))
          == "E01", "an empty thread id is refused")
    check(s.ask("g") == mine, "a refused P writes nothing")
    check(s.ask("Hc") == "OK" and s.ask("Hg") == "OK" and s.ask("Hg0") == "OK", "Hc and Hg without an id")


def registers_at_once(s):
    mine = s.ask("g")
    check(s.ask("G" + mine) == "OK" and s.ask("g") == mine, "G")
    name = next(n for n, _, _ in s.registers if n in ("r15", "esi", "x19", "r6"))
    before = s.register(name)
    offset = 2 * sum(size for _, size, _ in s.registers[:s.number(name)])
    size = s.registers[s.number(name)][1]
    other = mine[:offset] + (before ^ 0x55).to_bytes(size, "little").hex() + mine[offset + 2 * size:]
    check(s.ask("G" + other) == "OK" and s.register(name) == before ^ 0x55 and s.ask("g") == other, "G of a changed register")
    check(s.ask("G" + mine) == "OK" and s.register(name) == before, "G back")
    changed = "%02x" % (int(mine[:2], 16) ^ 0xff) + mine[2:]
    for wrong in (changed[:-2], changed + "00", changed[:2]):
        check(s.ask("G" + wrong) == "E01", "G with %d of %d digits" % (len(wrong), len(mine)))
        check(s.ask("g") == mine, "a refused G writes nothing")


def memory(s):
    text = s.symbols["_text"]
    check(s.read(text, 4) == b"abcd", "m")
    check(s.ask("M%x,2:5859" % text) == "OK" and s.read(text, 4) == b"XYcd", "M")
    check(s.ask("M%x,2:6162" % text) == "OK", "M back")
    check(s.ask("M%x,3:58" % text) == "E01" and s.ask("m1,4").startswith("E"), "m and M that fail")


def bad_resume(s):
    mine = s.ask("g")
    for packet in ("vCont;", "vCont;;", "vCont;x", "vCont;C", "vCont;c;x", "vCont;cx", "vCont;c:", "vCont;s:xyz",
                   "vCont;c:1x", "vCont;c;s:"):
        check(s.ask(packet) == "E01", packet + " is refused")
        check(s.silent(0.1) and s.ask("g") == mine, packet + " leaves the program stopped")


def watchpoints(s):
    for kind, function, reason in ((2, "store", "watch"), (3, "load", "rwatch"), (4, "load", "awatch")):
        address = s.symbols["_watched"]
        check(s.ask("Z%d,%x,4" % (kind, address)) == "OK", "Z%d" % kind)
        reply = s.resume()
        check(reply.startswith("T05") and "%s:%x;" % (reason, address) in reply, "watchpoint %d: %s" % (kind, reply))
        check(s.ask("z%d,%x,4" % (kind, address)) == "OK", "z%d" % kind)
    s.run_to("watched_done")


def hardware_breakpoint_and_steps(s):
    s.breakpoint("_stepped", kind=1)
    check(s.resume("vCont;c").startswith("T05"), "Z1")
    check(s.register("pc") == s.symbols["_stepped"], "Z1: pc")
    s.breakpoint("_stepped", False, 1)
    for packet in ("s", "S00", "vCont;s:%s;c" % s.ask("qC")[2:], "vCont;S00;c"):
        pc = s.register("pc")
        reply = s.resume(packet)
        check(reply.startswith("T05") and s.register("pc") != pc, "%s: %s" % (packet, reply))


def signal_return(s):
    s.run_to("handler", "C00")
    main, end = s.symbols["_raise_signal"], s.symbols["_raise_signal_end"]
    for _ in range(3000):
        reply = s.resume("s")
        check(reply.startswith("T05"), "a step out of the handler: " + reply)
        if main <= s.register("pc") < end:
            break
    else:
        raise Failed("the steps do not arrive behind the signal")
    s.run_to("returned", "vCont;C00")
    check(s.read_int("_handled") == 1, "the handler ran once")


# A single step over the sigreturn that unblocks a pending signal goes into its handler.
def signal_in_return(s):
    s.run_to("own_handler", "C00")
    start, end = s.symbols["_raise_own"], s.symbols["_raise_own_end"]
    for _ in range(3000):
        reply = s.resume("s")
        check(reply.startswith("T05"), "a step out of the handler: " + reply)
        if start <= s.register("pc") < end:
            break
    else:
        raise Failed("the steps do not arrive behind the signal")
    check(s.read_int("_owned") == 2, "the pending signal of the handler: %d" % s.read_int("_owned"))
    s.run_to("returned", "vCont;C00")


# The leftmost action that matches a thread is the one that it gets.
def leftmost_action(s):
    thread = int(s.ask("qC")[2:], 16)
    s.breakpoint("_bad_load")
    check(s.resume("vCont;c:%x;s:%x" % (thread, thread)).startswith("T05"), "continue and step")
    check(s.register("pc") == s.symbols["_bad_load"], "the first action, a continue, holds")
    s.breakpoint("_bad_load", False)
    check(s.resume().startswith("T0b"), "the fault")
    s.breakpoint("_it_block")
    reply = s.resume("vCont;c:%x;C0b:%x" % (thread, thread))
    check(reply.startswith("T0b"), "continue before a signal discards it: " + reply)
    check(s.resume("vCont;C0b:%x;c:%x" % (thread, thread)).startswith("T05"), "a signal before continue")
    check(s.register("pc") == s.symbols["_it_block"] and s.read_int("_faulted") == 1, "the handler of the fault ran")
    s.breakpoint("_it_block", False)


def it_block(s):
    if "_it_stored" not in s.symbols:
        return
    address = s.symbols["_it_stored"]
    check(s.ask("Z2,%x,4" % address) == "OK", "Z2 in an IT block")
    reply = s.resume()
    check("watch:%x;" % address in reply, "a watchpoint in an IT block: " + reply)
    check(s.ask("z2,%x,4" % address) == "OK", "z2 in an IT block")


def interrupt(s):
    s.send("c")
    check(s.silent(), "the program runs")
    s.socket.sendall(b"\x03")
    reply = s.receive()
    check(reply.startswith("T02"), "the interrupt byte: " + reply)
    s.write_int("_go", 1)


def main():
    program, loader = sys.argv[1], sys.argv[2:]
    failures = 0
    s = None
    try:
        s = Session(program, loader)
        check(s.ask("?").startswith("T05"), "?")
        s.run_to("started")
        # In the order of the program; a part that fails does not stop the others.
        for part in (registers_of_threads, registers_at_once, memory, watchpoints,
                     hardware_breakpoint_and_steps, signal_return, signal_in_return, leftmost_action, it_block, bad_resume, interrupt):
            try:
                part(s)
            except Failed as e:
                print("FAIL gdb-session %s: %s" % (part.__name__, e))
                failures += 1
        check(s.ask("D") == "OK", "D")
        out = s.process.communicate(timeout=TIMEOUT)[0].decode()
        check(s.process.returncode == 0 and out == "gdb-session: result=6 handled=1\n",
              "the program: status %s, %r" % (s.process.returncode, out))
    except Exception as e:
        print("FAIL gdb-session: %s" % e)
        if not isinstance(e, Failed):
            traceback.print_exc()
        failures += 1
    finally:
        if s and s.process.poll() is None:
            s.process.kill()
    sys.exit(min(failures, 100))


if __name__ == "__main__":
    main()
