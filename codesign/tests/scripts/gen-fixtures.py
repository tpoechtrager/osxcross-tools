#!/usr/bin/env python3
# Writes the test data of codesign into the directory given by --out:
#
#   macho/<name>          synthetic Mach-O files (fixtures/macho.py)
#   macho/manifest.txt    one line per file: "<name> key=value ...", with
#                         the values that the generator used, for the tests
#                         to compare with what codesign reads
#   dmg/<name>            synthetic disk images (fixtures/dmg.py)
#
# Run by tests/Makefile. Python 3.4 or later, standard library only.

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from fixtures import common, dmg, macho  # noqa: E402

INFO_PLIST = b"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" \
"http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleIdentifier</key>
	<string>com.example.tool</string>
</dict>
</plist>
"""


def thin_fixtures():
    """(name, build() arguments)"""
    fixtures = []
    for arch in macho.ARCHS:
        platform = {"armv7k": "watchos", "arm64_32": "watchos",
                    "armv7": "ios", "armv7s": "ios"}.get(arch, "macos")
        args = dict(arch=arch, platform=platform, seed=arch)
        if arch.startswith("ppc"):
            # Mac OS X 10.4 and 10.5 binaries have LC_VERSION_MIN_MACOSX at
            # best.
            args.update(version_min=True, minos="10.4", sdk="10.4.11")
        fixtures.append(("%s-exe" % arch, args))
    for arch in ("arm64", "x86_64"):
        for filetype in ("dylib", "bundle"):
            fixtures.append(("%s-%s" % (arch, filetype),
                             dict(arch=arch, filetype=filetype, seed=arch)))
    for platform in ("ios", "tvos", "visionos", "driverkit", "iossim",
                     "maccatalyst", "bridgeos"):
        fixtures.append(("arm64-%s" % platform,
                         dict(arch="arm64", platform=platform, minos="14.0",
                              sdk="17.0")))
    fixtures += [
        ("x86_64-iossim", dict(arch="x86_64", platform="iossim")),
        ("arm64-zippered", dict(arch="arm64", platform="macos",
                                extra_platforms=("maccatalyst",))),
        ("x86_64-versionmin", dict(arch="x86_64", version_min=True,
                                   minos="10.9", sdk="10.13")),
        ("armv7-versionmin", dict(arch="armv7", platform="ios",
                                  version_min=True, minos="9.0", sdk="11.0")),
        ("ppc-dylib", dict(arch="ppc", filetype="dylib", version_min=True,
                           minos="10.5", sdk="10.5", seed="ppc")),
        ("ppc64-dylib", dict(arch="ppc64", filetype="dylib",
                             version_min=True, minos="10.5", sdk="10.5",
                             vmbase=0x123450000, seed="ppc64")),
        ("ppc-bundle", dict(arch="ppc", filetype="bundle", version_min=True,
                            minos="10.4", sdk="10.4.11", seed="ppc")),
        ("ppc-noversion", dict(arch="ppc", no_version=True, seed="ppc")),
        ("ppc64-noversion", dict(arch="ppc64", no_version=True,
                                 seed="ppc64")),
        ("ppc-noroom", dict(arch="ppc", room=12, version_min=True,
                            minos="10.4", sdk="10.4.11")),
        ("ppc-exactroom", dict(arch="ppc", room=16, version_min=True,
                               minos="10.4", sdk="10.4.11")),
        ("ppc64-big", dict(arch="ppc64", text_size=0x51234,
                           data_size=0x8000, linkedit_size=0x3333,
                           version_min=True, minos="10.5", sdk="10.5")),
        ("ppc-infoplist", dict(arch="ppc", info_plist=INFO_PLIST,
                               version_min=True, minos="10.4",
                               sdk="10.4.11")),
        ("arm64-infoplist", dict(arch="arm64", info_plist=INFO_PLIST)),
        ("arm64-noroom", dict(arch="arm64", headerpad=0)),
        ("arm64-exactroom", dict(arch="arm64", headerpad=8)),
        ("arm64-big", dict(arch="arm64", text_size=0x51234,
                           data_size=0x8000, linkedit_size=0x3333)),
        ("x86_64-big", dict(arch="x86_64", text_size=0x51234,
                            data_size=0x8000, linkedit_size=0x3333)),
        ("arm64-bss", dict(arch="arm64", zerofill_size=0x10000)),
        ("arm64-object", dict(arch="arm64", filetype="object")),
        ("arm64-nouuid-name", dict(arch="arm64", uuid=bytes(range(16)))),
    ]
    return fixtures


def manifest_line(name, layout, args):
    arch = args.get("arch", "arm64")
    cputype, cpusubtype, is64 = macho.ARCHS[arch]
    novers = args.get("no_version", False)
    values = [
        ("arch", arch), ("cputype", cputype), ("cpusubtype", cpusubtype),
        ("is64", int(is64)),
        ("filetype", macho.FILE_TYPES[args.get("filetype", "exe")]),
        ("bigendian", int(macho.byte_order(arch) == ">")),
        ("platform", 0 if novers else
         macho.PLATFORMS[args.get("platform", "macos")]),
        ("minos", 0 if novers else
         macho.pack_version(args.get("minos", "11.0"))),
        ("sdk", 0 if novers else
         macho.pack_version(args.get("sdk", "14.0"))),
        ("text_vmaddr", args["vmbase"] if "vmbase" in args else
         0x100000000 if is64 and args.get("filetype", "exe") == "exe" else 0),
        ("size", layout["size"]), ("ncmds", layout["ncmds"]),
        ("commands_end", layout["commands_end"]),
        ("first_content", layout["first_content"]),
        ("linkedit_offset", layout["__LINKEDIT"][0]),
        ("linkedit_size", layout["__LINKEDIT"][1]),
        ("text_size", layout["__TEXT"][1]),
        ("vmpage", layout["page"]),
        ("platforms", 0 if novers else
         1 + len(args.get("extra_platforms", ()))),
    ]
    return name + " " + " ".join("%s=%s" % kv for kv in values)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    common.DATA_DIR = os.path.abspath(out)
    machodir = os.path.join(out, "macho")
    os.makedirs(machodir, exist_ok=True)
    lines = []
    built = {}

    for name, args in thin_fixtures():
        data, layout = macho.build(**args)
        built[name] = data
        with open(os.path.join(machodir, name), "wb") as f:
            f.write(data)
        lines.append(manifest_line(name, layout, args))

    # Data after __LINKEDIT, which code signing cannot handle.
    with open(os.path.join(machodir, "arm64-trailing"), "wb") as f:
        f.write(built["arm64-exe"] + b"trailing data")

    universals = [
        ("universal", [("x86_64", 12), ("arm64", 14)], False),
        ("universal3", [("x86_64", 12), ("arm64", 14), ("arm64e", 14)],
         False),
        ("universal64", [("x86_64", 12), ("arm64", 14)], True),
        ("universal-ios", [("armv7", 14), ("arm64", 14)], False),
        ("universal-ppc", [("ppc", 12), ("i386", 12)], False),
        ("universal-i386-ppc", [("i386", 12), ("ppc", 12)], False),
        ("universal-ppc-ppc64", [("ppc", 12), ("ppc64", 12), ("i386", 12),
                                 ("x86_64", 12)], False),
        ("universal64-ppc64", [("ppc64", 12), ("x86_64", 12)], True),
    ]
    for name, archs, fat64 in universals:
        slices = [(arch, built["%s-exe" % arch], alignment)
                  for arch, alignment in archs]
        data, entries = macho.fat(slices, fat64)
        with open(os.path.join(machodir, name), "wb") as f:
            f.write(data)
        lines.append(name + " fat=1 fat64=%d slices=%s size=%d" % (
            int(fat64), ",".join("%s:%d:%d:%d" % e for e in entries),
            len(data)))

    with open(os.path.join(machodir, "manifest.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")

    # small.dmg and mid.dmg are the images that Apple's codesign signed for
    # the expected values of tests/program/dmg.cpp. offset.dmg has the
    # offset of a signature without its length.
    for name, args in (("small.dmg", dict(size=5000)),
                       ("mid.dmg", dict(size=100000)),
                       ("offset.dmg", dict(size=5000,
                                           signature_offset=1000))):
        common.write_file(os.path.join(out, "dmg", name), dmg.build(**args))


if __name__ == "__main__":
    main()
