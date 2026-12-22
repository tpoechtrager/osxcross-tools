#!/usr/bin/env python3
"""Look into and damage arm64e images for run.sh.

image.py kinds FILE              the pointer formats of the chained fixups; "opcodes" for threaded binds with a table,
                                 a chain, and slots that bind, rebase and have signatures
image.py format FILE OLD NEW     another number for the pointer format of the segments
image.py DAMAGE FILE             one of the functions named damage_* below; exits with 1 when it finds nothing to change
"""

import struct
import sys

CHAINED, DYLD_INFO, SEGMENT = 0x80000034, 0x80000022, 0x19


def get(d, fmt, at):
    return struct.unpack_from("<" + fmt, d, at)[0]


def uleb(d, at):
    value = shift = 0
    while True:
        value |= (d[at] & 0x7F) << shift
        shift += 7
        at += 1
        if not d[at - 1] & 0x80:
            return value, at


class Image:
    def __init__(self, path):
        self.path = path
        self.d = bytearray(open(path, "rb").read())
        self.segments, self.sections, self.commands = [], {}, {}
        at = 32
        for _ in range(get(self.d, "I", 16)):
            cmd, size = struct.unpack_from("<II", self.d, at)
            self.commands[cmd] = at
            if cmd == SEGMENT:
                self.segments.append(struct.unpack_from("<QQQQ", self.d, at + 24))  # address, size, offset, file size
                for i in range(get(self.d, "I", at + 64)):
                    s = at + 72 + 80 * i
                    self.sections[bytes(self.d[s : s + 16]).rstrip(b"\0").decode()] = s
            at += size

    def offset(self, address):
        for va, _, off, fsize in self.segments:
            if va <= address < va + fsize:
                return address - va + off
        raise SystemExit("no file contents at %#x" % address)

    def slot(self, off):
        return get(self.d, "Q", off)

    def set_slot(self, off, value):
        struct.pack_into("<Q", self.d, off, value)

    def save(self):
        open(self.path, "wb").write(self.d)

    def starts(self):
        """(offset of the segment's record, index of the segment) of the chained fixups."""
        if CHAINED not in self.commands:
            return
        base = get(self.d, "I", self.commands[CHAINED] + 8)
        table = base + get(self.d, "I", base + 4)
        for i in range(get(self.d, "I", table)):
            o = get(self.d, "I", table + 4 + 4 * i)
            if o:
                yield table + o, i

    def chains(self):
        """The slots (file offsets) of every chain of the chained fixups."""
        for record, seg in self.starts():
            page_size, pages = get(self.d, "H", record + 4), get(self.d, "H", record + 20)
            for p in range(pages):
                start = get(self.d, "H", record + 22 + 2 * p)
                if start != 0xFFFF:
                    yield self.follow(self.segments[seg][2] + p * page_size + start)

    def follow(self, off):
        slots = [off]
        while self.slot(slots[-1]) >> 51 & 0x7FF:
            slots.append(slots[-1] + 8 * (self.slot(slots[-1]) >> 51 & 0x7FF))
        return slots

    def threaded(self):
        """The bind opcodes, decoded: offset of the table size, entries of the table, offsets of the operations and
        the chains (segment, offset) that they start."""
        info = {"size_at": None, "size": None, "binds": 0, "applies": []}
        if DYLD_INFO not in self.commands:
            return info
        at, size = struct.unpack_from("<II", self.d, self.commands[DYLD_INFO] + 16)
        end, seg, off = at + size, 0, 0
        while at < end:
            op, imm = self.d[at] & 0xF0, self.d[at] & 0x0F
            here = at
            at += 1
            if op == 0x00:
                break
            if op == 0x40:
                at = self.d.index(0, at) + 1
            elif op == 0x70:
                seg = imm
                off, at = uleb(self.d, at)
            elif op in (0x20, 0x60, 0x80, 0xA0):
                value, at = uleb(self.d, at)
                off += value if op == 0x80 else 0
            elif op == 0xC0:
                _, at = uleb(self.d, at)
                _, at = uleb(self.d, at)
            elif op == 0xD0 and imm == 0:
                info["size_at"] = at
                info["size"], at = uleb(self.d, at)
            elif op == 0xD0:
                info["applies"].append((here, seg, off))
            if op == 0x90:
                info["binds"] += 1
        return info

    def thread_chains(self):
        for _, seg, off in self.threaded()["applies"]:
            yield self.follow(self.segments[seg][2] + off)


def kinds(im):
    found = {str(get(im.d, "H", r + 6)) for r, _ in im.starts()}
    t = im.threaded()
    slots = [im.slot(s) for c in im.thread_chains() for s in c]
    if t["size"] and t["size"] == t["binds"] and t["applies"]:
        if {(s >> 63, s >> 62 & 1) for s in slots} >= {(0, 0), (0, 1), (1, 0), (1, 1)}:
            found.add("opcodes")
    print(" ".join(sorted(found)))
    return True


def all_chains(im):
    return list(im.chains()) + list(im.thread_chains())


def damage_ordinal(im):
    """The last bind refers to an import that does not exist; the slots before it are valid."""
    binds = [s for c in all_chains(im) for s in c if im.slot(s) >> 62 & 1]
    if len(binds) < 2:
        return False
    im.set_slot(binds[-1], im.slot(binds[-1]) | 0xFFFF)
    return True


def damage_leave(im):
    """The last slot of a chain links to one 16 KB further on: outside the page, and for opcodes the segment."""
    last = all_chains(im)[-1][-1]
    im.set_slot(last, im.slot(last) | 0x7FF << 51)
    return True


def damage_page(im):
    """A chain of the chained fixups goes on in the next page of its segment."""
    for record, seg in im.starts():
        page, first = get(im.d, "H", record + 4), im.segments[seg][2]
        starts = [get(im.d, "H", record + 22 + 2 * p) for p in range(get(im.d, "H", record + 20))]
        for p in range(len(starts) - 1):
            if 0xFFFF in starts[p : p + 2]:
                continue
            last = im.follow(first + p * page + starts[p])[-1]
            step = first + (p + 1) * page + starts[p + 1] - last
            if step // 8 <= 0x7FF:
                im.set_slot(last, im.slot(last) | (step // 8) << 51)
                return True
    return False


def damage_table(im):
    """The table of threaded binds is declared one entry too small."""
    t = im.threaded()
    if not t["size_at"]:
        return False
    im.d[t["size_at"]] -= 1
    return True


def damage_opcode(im):
    """A bind with an operand (BIND_OPCODE_DO_BIND_ADD_ADDR_ULEB) in the table of threaded binds."""
    at = im.threaded()["size_at"]
    if not at:
        return False
    at = im.d.index(0x90, at)
    im.d[at] = 0xA0
    return True


def damage_addend(im):
    """Every bind without a signature gets an inline addend of -8."""
    done = False
    for c in all_chains(im):
        for s in c:
            if im.slot(s) >> 62 == 1:
                im.set_slot(s, im.slot(s) | (-8 & 0x7FFFF) << 32)
                done = True
    return done


def static_starts(im):
    s = im.sections.get("__thread_starts")
    return s, s and get(im.d, "I", s + 48)


def damage_static_flags(im):
    s, off = static_starts(im)
    if s:
        struct.pack_into("<I", im.d, off, 6)
    return bool(s)


def damage_static_size(im):
    s, off = static_starts(im)
    if s:
        struct.pack_into("<Q", im.d, s + 40, 2)
    return bool(s)


def damage_static_start(im):
    s, off = static_starts(im)
    if s:
        struct.pack_into("<I", im.d, off + 4, 0x7FFFFFF0)
    return bool(s)


def damage_static_overlap(im):
    s, off = static_starts(im)
    if s and get(im.d, "Q", s + 40) >= 12:
        im.d[off + 8 : off + 12] = im.d[off + 4 : off + 8]
        return True
    return False


def main():
    what, image = sys.argv[1], Image(sys.argv[2])
    if what == "kinds":
        kinds(image)
        return 0
    if what == "format":
        old, new = int(sys.argv[3]), int(sys.argv[4])
        records = [r for r, _ in image.starts() if get(image.d, "H", r + 6) == old]
        for r in records:
            struct.pack_into("<H", image.d, r + 6, new)
        done = bool(records)
    else:
        done = globals()["damage_" + what.replace("-", "_")](image)
    image.save()
    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
