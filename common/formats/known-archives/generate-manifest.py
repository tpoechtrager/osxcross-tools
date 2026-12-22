#!/usr/bin/env python3
# OSXCross tools
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: GPL-2.0-only
#
# Writes manifest.tsv from its inputs (see README.md):
#
#   --checksums FILE   SHA-256 of the archives, in sha256sum format
#   --sha1 FILE        SHA-1 of the same files, in sha1sum format
#   --sizes FILE       size in bytes and file name of each file, one per line
#                      separated by a tab
#   --releases FILE    data.json of xcodereleases.com
#   --output FILE      the manifest (default: manifest.tsv next to this script)
#
# A file counts as a release only if its SHA-1 is the one that xcodereleases
# lists for it, never because of its name. Files without such a match are
# listed on standard error and left out. Releases with a SHA-1 and a size in
# xcodereleases that no file has are added with that SHA-1 alone. Only releases
# before Xcode 6 are used: later disk images and all XIP archives are signed.
#
# Exit status 1 if an input is malformed or if the entries cannot be used by
# the lookup (see make-table.sh).

import argparse
import collections
import json
import os
import re
import sys

LAST_UNSIGNED_MAJOR = 5

SUFFIXES = (("beta", "beta"), ("dp", "developer preview"), ("rc", "RC"),
            ("gmSeed", "GM seed"), ("gm", "GM"))


def fail(text):
    sys.stderr.write("generate-manifest.py: %s\n" % text)
    sys.exit(1)


def read_lines(path):
    with open(path, "r", encoding="utf-8", newline="") as stream:
        text = stream.read()
    return [line.rstrip("\r") for line in text.split("\n") if line.strip()]


def read_sums(path, digits):
    """Name to hash of a sha256sum or sha1sum file."""
    sums = {}
    pattern = re.compile(r"^([0-9a-fA-F]{%d}) [ *](.+)$" % digits)

    for line in read_lines(path):
        match = pattern.match(line)

        if not match:
            fail("%s: invalid line: %s" % (path, line))

        name = match.group(2)

        if name in sums:
            fail("%s: %s twice" % (path, name))

        sums[name] = match.group(1).lower()

    return sums


def read_sizes(path):
    sizes = {}

    for line in read_lines(path):
        fields = line.split("\t")

        if len(fields) != 2 or not fields[0].isdigit():
            fail("%s: invalid line: %s" % (path, line))

        sizes[fields[1]] = int(fields[0])

    return sizes


def describe_release(release):
    """The version text: the number, and the kind unless it is final."""
    version = release["version"]
    text = version["number"]
    kind = version.get("release", {})

    for key, label in SUFFIXES:
        if key in kind:
            text += " " + label

            if kind[key] is not True:
                text += " %s" % kind[key]

    return text


def read_releases(path):
    """Releases before Xcode 6 that have a SHA-1: a list of dicts."""
    with open(path, "r", encoding="utf-8") as stream:
        data = json.load(stream)

    releases = []

    for item in data:
        sha1 = item.get("checksums", {}).get("sha1", "")
        number = item["version"]["number"]
        match = re.match(r"^([0-9]+)(\.|$)", number)

        if not sha1 or not match or int(match.group(1)) > LAST_UNSIGNED_MAJOR:
            continue

        download = item.get("links", {}).get("download", {})
        url = download.get("url", "")
        releases.append({
            "sha1": sha1.lower(),
            "size": download.get("size"),
            "product": item["name"],
            "version": describe_release(item),
            "build": item["version"].get("build", ""),
            "name": url.rsplit("/", 1)[-1],
        })

    return releases


def check_field(text):
    if "\t" in text or "\n" in text or '"' in text or "\\" in text:
        fail("not allowed in a manifest field: %r" % text)

    return text


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser()
    parser.add_argument("--checksums", required=True)
    parser.add_argument("--sha1", required=True)
    parser.add_argument("--sizes", required=True)
    parser.add_argument("--releases", required=True)
    parser.add_argument("--output", default=os.path.join(here, "manifest.tsv"))
    args = parser.parse_args()

    sha256 = read_sums(args.checksums, 64)
    sha1 = read_sums(args.sha1, 40)
    sizes = read_sizes(args.sizes)
    releases = read_releases(args.releases)

    by_sha1 = collections.defaultdict(list)

    for release in releases:
        by_sha1[release["sha1"]].append(release)

    entries = []
    unmatched = []
    seen = set()

    for name in sorted(sha1):
        if name not in sizes:
            fail("%s has a SHA-1 but no size" % name)

        found = by_sha1.get(sha1[name])

        if not found:
            unmatched.append((name, sizes[name]))
            continue

        if len(found) > 1:
            sys.stderr.write("%s matches %d releases, using the first: %s\n" %
                             (name, len(found),
                              ", ".join(r["version"] for r in found)))

        release = found[0]

        if name not in sha256:
            fail("%s has no SHA-256 in %s" % (name, args.checksums))

        if release["size"] not in (None, sizes[name]):
            sys.stderr.write("%s: xcodereleases lists %d bytes, the file has "
                             "%d\n" % (name, release["size"], sizes[name]))

        seen.add(sha1[name])
        entries.append((sizes[name], sha256[name], sha1[name], release,
                        "own,xcr", name))

    skipped = []

    for release in releases:
        if release["sha1"] in seen:
            continue

        seen.add(release["sha1"])

        if not isinstance(release["size"], int):
            skipped.append(release)
            continue

        entries.append((release["size"], "-", release["sha1"], release,
                        "xcr", release["name"]))

    entries.sort(key=lambda e: (e[0], e[3]["version"], e[3]["build"], e[5]))

    sizes_seen = {}

    for entry in entries:
        kind = entry[1] != "-"

        if sizes_seen.setdefault(entry[0], kind) != kind:
            fail("two entries of size %d need different hashes" % entry[0])

    lines = [
        "# Known Xcode archives, written by generate-manifest.py (see README.md).",
        "# size\tSHA-256\tSHA-1\tproduct\tversion\tbuild\tsources\tfile name",
    ]
    counts = collections.Counter()

    for size, digest256, digest1, release, sources, name in entries:
        fields = [str(size), digest256, digest1,
                  check_field(release["product"]),
                  check_field(release["version"]),
                  check_field(release["build"]), sources, check_field(name)]
        lines.append("\t".join(fields))
        counts[sources] += 1

    with open(args.output, "w", encoding="utf-8", newline="\n") as stream:
        stream.write("\n".join(lines) + "\n")

    for name, size in unmatched:
        sys.stderr.write("not matched by SHA-1: %s (%d bytes)\n" % (name, size))

    for release in skipped:
        sys.stderr.write("not added, no size: %s %s %s\n" %
                         (release["product"], release["version"],
                          release["build"]))

    sys.stderr.write("%d entries (own,xcr %d, xcr only %d), %d files not "
                     "matched, %d releases without size\n" %
                     (len(entries), counts["own,xcr"], counts["xcr"],
                      len(unmatched), len(skipped)))


main()
