# Writes synthetic Mach-O files for the tests, independently of the C++ code
# of codesign. The layout follows <mach-o/loader.h>: a header, the load
# commands, padding up to the first section ("headerpad"), the segments and
# __LINKEDIT at the end. PowerPC files are big-endian, all others
# little-endian; the packing of every field names its byte order. The content is deterministic filler, so the files
# cannot run, but every field that code signing reads is real.

import random
import struct

MH_MAGIC = 0xFEEDFACE
MH_MAGIC_64 = 0xFEEDFACF
FAT_MAGIC = 0xCAFEBABE
FAT_MAGIC_64 = 0xCAFEBABF

LC_SEGMENT = 0x1
LC_SEGMENT_64 = 0x19
LC_UUID = 0x1B
LC_CODE_SIGNATURE = 0x1D
LC_VERSION_MIN_MACOSX = 0x24
LC_VERSION_MIN_IPHONEOS = 0x25
LC_VERSION_MIN_TVOS = 0x2F
LC_VERSION_MIN_WATCHOS = 0x30
LC_BUILD_VERSION = 0x32

FILE_TYPES = {"exe": 2, "dylib": 6, "bundle": 8, "object": 1}

# name: (cputype, cpusubtype, 64-bit header)
ARCHS = {
    "x86_64": (0x01000007, 3, True),
    "x86_64h": (0x01000007, 8, True),
    "i386": (7, 3, False),
    "arm64": (0x0100000C, 0, True),
    "arm64e": (0x0100000C, 0x80000002, True),
    "arm64_32": (0x0200000C, 1, False),
    "armv7": (12, 9, False),
    "armv7s": (12, 11, False),
    "armv7k": (12, 12, False),
    # PowerPC files are big-endian (CPU_TYPE_POWERPC is 18).
    "ppc": (18, 0, False),
    "ppc970": (18, 100, False),
    "ppc64": (0x01000012, 0, True),
}

PLATFORMS = {
    "macos": 1, "ios": 2, "tvos": 3, "watchos": 4, "bridgeos": 5,
    "maccatalyst": 6, "iossim": 7, "tvossim": 8, "watchossim": 9,
    "driverkit": 10, "visionos": 11, "visionossim": 12,
}

VERSION_MIN = {"macos": LC_VERSION_MIN_MACOSX, "ios": LC_VERSION_MIN_IPHONEOS,
               "tvos": LC_VERSION_MIN_TVOS, "watchos": LC_VERSION_MIN_WATCHOS}


def byte_order(arch):
    return ">" if arch.startswith("ppc") else "<"


def vm_page_size(arch):
    return 0x4000 if arch.startswith("arm64") else 0x1000


def pack_version(text):
    parts = [int(p) for p in text.split(".")] + [0, 0]
    return parts[0] << 16 | parts[1] << 8 | parts[2]


def align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def name16(text):
    return text.encode().ljust(16, b"\0")


def filler(seed, size):
    rng = random.Random(repr(seed))
    return bytes(rng.getrandbits(8) for _ in range(size))


class Segment:
    def __init__(self, name, sections, size, prot):
        self.name = name
        self.sections = sections  # [(name, size, data or None for zerofill)]
        self.size = size          # file size before page rounding
        self.prot = prot


def build(arch="arm64", filetype="exe", platform="macos", minos="11.0",
          sdk="14.0", version_min=False, text_size=0x3000, data_size=0x800,
          linkedit_size=0x400, headerpad=0x100, info_plist=None,
          uuid=b"\x11" * 16, seed=1, zerofill_size=0, extra_platforms=(),
          no_version=False, vmbase=None, room=None, build_versions=()):
    """Returns the bytes of a thin Mach-O file and a dict of its layout.

    build_versions are (platform, minos, sdk) of LC_BUILD_VERSION commands
    after the other version commands, as in zippered files with
    LC_VERSION_MIN_MACOSX first.
    no_version leaves out the version command; vmbase is the address of
    __TEXT (default: 0, or 4 GiB behind __PAGEZERO for a 64-bit program).
    room is the exact number of bytes between the load commands and the first
    section (a multiple of 4), instead of headerpad rounded up to 16."""
    cputype, cpusubtype, is64 = ARCHS[arch]
    E = byte_order(arch)
    page = vm_page_size(arch)
    header_size = 32 if is64 else 28
    seg_cmd = LC_SEGMENT_64 if is64 else LC_SEGMENT
    seg_size = 72 if is64 else 56
    sect_size = 80 if is64 else 68

    text_sections = [("__text", text_size)]
    if info_plist is not None:
        text_sections.append(("__info_plist", len(info_plist)))
    data_sections = [("__data", data_size)]
    if zerofill_size:
        data_sections.append(("__bss", zerofill_size))

    segments = []
    if filetype == "exe" and is64:
        segments.append(("__PAGEZERO", []))
    segments += [("__TEXT", text_sections), ("__DATA", data_sections),
                 ("__LINKEDIT", [])]

    commands_size = sum(seg_size + sect_size * len(s) for _, s in segments)
    commands_size += 24  # LC_UUID
    platforms = [] if no_version else [platform] + list(extra_platforms)
    commands_size += (16 if version_min else 24) * len(platforms)
    commands_size += 24 * len(build_versions)
    commands_end = header_size + commands_size
    first_section = align(commands_end + headerpad, 16)
    sect_align = 16
    if room is not None:
        first_section = commands_end + room
        sect_align = 4

    # Lay out the segments.
    layout = {"commands_end": commands_end, "first_content": first_section,
              "page": page}
    out = bytearray()
    vmaddr = 0x100000000 if (filetype == "exe" and is64) else 0
    if vmbase is not None:
        vmaddr = vmbase
    file_offset = 0
    seg_commands = []
    contents = bytearray()

    for name, sections in segments:
        if name == "__PAGEZERO":
            seg_commands.append((name, 0, 0x100000000, 0, 0, 0, 0, []))
            continue

        if name == "__TEXT":
            start = 0
            pos = first_section
        else:
            start = file_offset
            pos = start

        sect_entries = []
        seg_data = bytearray()
        for sname, ssize in sections:
            if sname == "__bss":
                sect_entries.append((sname, vmaddr + pos - start, ssize, 0,
                                     0x1))
                continue
            pos = align(pos, sect_align)
            if sname == "__info_plist":
                data = info_plist
            else:
                data = filler((seed, name, sname), ssize)
            sect_entries.append((sname, vmaddr + pos - start, ssize, pos,
                                 0x80000400 if sname == "__text" else 0))
            seg_data += b"\0" * (pos - start - len(seg_data)) + data
            pos += ssize

        if name == "__LINKEDIT":
            seg_data = bytearray(filler((seed, "linkedit"), linkedit_size))
            filesize = linkedit_size
            vmsize = align(filesize, page)
        else:
            filesize = align(max(len(seg_data), 1), page)
            seg_data += b"\0" * (filesize - len(seg_data))
            vmsize = filesize + align(zerofill_size, page) * (name == "__DATA")

        layout[name] = (start, filesize, len(seg_commands))
        seg_commands.append((name, vmaddr, vmsize, start, filesize,
                             7 if name != "__TEXT" else 5, 0, sect_entries))
        contents += b"\0" * (start - len(contents)) + seg_data
        file_offset = start + filesize
        vmaddr += vmsize

    commands = bytearray()
    for (name, addr, vmsize, fileoff, filesize, prot, _,
         sections) in seg_commands:
        if is64:
            cmd = struct.pack(E + "II16sQQQQiiII", seg_cmd,
                              seg_size + sect_size * len(sections),
                              name16(name), addr, vmsize, fileoff, filesize,
                              prot, prot, len(sections), 0)
        else:
            cmd = struct.pack(E + "II16sIIIIiiII", seg_cmd,
                              seg_size + sect_size * len(sections),
                              name16(name), addr, vmsize, fileoff, filesize,
                              prot, prot, len(sections), 0)
        for sname, saddr, ssize, soff, sflags in sections:
            if is64:
                cmd += struct.pack(E + "16s16sQQIIIIIIII", name16(sname),
                                   name16(name), saddr, ssize, soff, 4, 0, 0,
                                   sflags, 0, 0, 0)
            else:
                cmd += struct.pack(E + "16s16sIIIIIIIII", name16(sname),
                                   name16(name), saddr, ssize, soff, 2, 0, 0,
                                   sflags, 0, 0)
        commands += cmd

    commands += struct.pack(E + "II16s", LC_UUID, 24, uuid)
    for p in platforms:
        if version_min:
            commands += struct.pack(E + "IIII", VERSION_MIN[p], 16,
                                    pack_version(minos), pack_version(sdk))
        else:
            commands += struct.pack(E + "IIIIII", LC_BUILD_VERSION, 24,
                                    PLATFORMS[p], pack_version(minos),
                                    pack_version(sdk), 0)
    for p, bminos, bsdk in build_versions:
        commands += struct.pack(E + "IIIIII", LC_BUILD_VERSION, 24,
                                PLATFORMS[p], pack_version(bminos),
                                pack_version(bsdk), 0)

    assert len(commands) == commands_size
    ncmds = len(seg_commands) + 1 + len(platforms) + len(build_versions)
    header = struct.pack(E + "IIIIII", MH_MAGIC_64 if is64 else MH_MAGIC,
                         cputype, cpusubtype, FILE_TYPES[filetype], ncmds,
                         commands_size)
    header += struct.pack(E + "I", 0x200085) + (b"\0\0\0\0" if is64 else b"")
    out = bytearray(contents)
    out[0:commands_end] = header + commands
    layout["size"] = len(out)
    layout["ncmds"] = ncmds
    return bytes(out), layout


def fat(slices, fat64=False):
    """slices: [(arch, bytes, align)]; returns a universal file."""
    entry = 32 if fat64 else 20
    out = bytearray(struct.pack(">II", FAT_MAGIC_64 if fat64 else FAT_MAGIC,
                                len(slices)))
    offset = 8 + entry * len(slices)
    entries = []
    for arch, data, alignment in slices:
        offset = align(offset, 1 << alignment)
        entries.append((arch, offset, len(data), alignment, data))
        offset += len(data)
    for arch, off, size, alignment, _ in entries:
        cputype, cpusubtype, _ = ARCHS[arch]
        if fat64:
            out += struct.pack(">IIQQII", cputype, cpusubtype, off, size,
                               alignment, 0)
        else:
            out += struct.pack(">IIIII", cputype, cpusubtype, off, size,
                               alignment)
    for _, off, _, _, data in entries:
        out += b"\0" * (off - len(out)) + data
    return bytes(out), [(a, o, s, al) for a, o, s, al, _ in entries]
