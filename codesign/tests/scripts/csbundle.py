#!/usr/bin/env python3
# Checks a signed bundle independently of codesign's C++ code:
#
#   csbundle.py CONTENT_DIR MAIN_EXECUTABLE INFO_PLIST
#
# - the main executable with csverify.py, with the Info.plist and the
#   CodeResources of the bundle for special slots 1 and 3;
# - every "hash", "hash2" of "files2" against the file, every "cdhash"
#   against the first architecture of the nested code (the main executable
#   of a nested bundle, found through its Info.plist), every "symlink";
# - every SHA-1 of "files".
#
# Prints one "error=<text>" line per problem and "files2=<keys>" with the
# sorted keys of files2, joined by ",". Exit status 1 if there is a problem.

import hashlib
import os
import plistlib
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def first_slice(data):
    magic = struct.unpack_from(">I", data)[0]
    if magic == 0xCAFEBABE:
        _, _, off, size, _ = struct.unpack_from(">IIIII", data, 8)
        return data[off:off + size]
    if magic == 0xCAFEBABF:
        _, _, off, size, _, _ = struct.unpack_from(">IIQQII", data, 8)
        return data[off:off + size]
    return data


def cdhash(path):
    data = first_slice(open(path, "rb").read())
    E = "<" if struct.unpack_from("<I", data)[0] in (
        0xFEEDFACE, 0xFEEDFACF) else ">"
    is64 = struct.unpack_from(E + "I", data)[0] == 0xFEEDFACF
    ncmds = struct.unpack_from(E + "I", data, 16)[0]
    pos = 32 if is64 else 28
    for _ in range(ncmds):
        cmd, size = struct.unpack_from(E + "II", data, pos)
        if cmd == 0x1D:
            off, _ = struct.unpack_from(E + "II", data, pos + 8)
            count = struct.unpack_from(">I", data, off + 8)[0]
            best = None
            for i in range(count):
                slot, boff = struct.unpack_from(">II", data, off + 12 + 8 * i)
                if slot == 0 or 0x1000 <= slot < 0x1005:
                    cd = data[off + boff:]
                    length = struct.unpack_from(">I", cd, 4)[0]
                    cd = cd[:length]
                    hash_type = cd[37]
                    if best is None or best[0] < hash_type <= 2:
                        best = (hash_type, cd)
            name = {1: "sha1", 2: "sha256", 4: "sha384"}[best[0]]
            return hashlib.new(name, best[1]).digest()[:20]
        pos += size
    return None


def executable_of(path):
    if not os.path.isdir(path):
        return path
    for info, exedir in (("Contents/Info.plist", "Contents/MacOS"),
                         ("Versions/Current/Resources/Info.plist",
                          "Versions/Current"),
                         ("Info.plist", ""),
                         ("Resources/Info.plist", "")):
        full = os.path.join(path, info)
        if os.path.isfile(full):
            name = plistlib.load(open(full, "rb"))["CFBundleExecutable"]
            return os.path.join(path, exedir, name)
    return None


def main():
    content, executable, info = sys.argv[1:4]
    errors = []
    resources = os.path.join(content, "_CodeSignature", "CodeResources")
    check = subprocess.run(
        [sys.executable, "-I", os.path.join(HERE, "csverify.py"), executable,
         "--info", info, "--resources", resources],
        stdout=subprocess.PIPE, universal_newlines=True)
    for line in check.stdout.splitlines():
        if ".error=" in line:
            errors.append("main executable: " + line.split("=", 1)[1])
    plist = plistlib.load(open(resources, "rb"))
    for key, value in plist["files2"].items():
        full = os.path.join(content, key)
        if "symlink" in value:
            if os.readlink(full) != value["symlink"]:
                errors.append("symlink " + key)
            continue
        if "cdhash" in value:
            exe = executable_of(full)
            if exe is None or cdhash(exe) != value["cdhash"]:
                errors.append("cdhash of " + key)
            requirement = value["requirement"]
            # Code with SHA-1 and SHA-256 CodeDirectories (a deployment
            # target before 10.11.4) lists both CDHashes, joined by "or".
            if requirement.startswith("cdhash"):
                parts = requirement.split(" or ")
                wanted = 'cdhash H"%s"' % value["cdhash"].hex()
                if wanted not in parts or not all(
                        p.startswith('cdhash H"') for p in parts):
                    errors.append("requirement of " + key)
            continue
        data = open(full, "rb").read()
        if value["hash2"] != hashlib.sha256(data).digest():
            errors.append("hash2 of " + key)
        if "hash" in value and value["hash"] != hashlib.sha1(data).digest():
            errors.append("hash of " + key)
    for key, value in plist["files"].items():
        digest = value["hash"] if isinstance(value, dict) else value
        data = open(os.path.join(content, key), "rb").read()
        if digest != hashlib.sha1(data).digest():
            errors.append("files: " + key)
    for error in errors:
        print("error=" + error)
    print("files2=" + ",".join(sorted(plist["files2"])))
    print("files=" + ",".join(sorted(plist["files"])))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
