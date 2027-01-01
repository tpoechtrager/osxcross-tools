#!/usr/bin/env python3
# Copyright (C) 2027 by Thomas Poechtrager
# SPDX-License-Identifier: GPL-2.0-only
"""Checks the model of iOS storyboards against Apple's products: which NIBs
there are and what Info.plist says, also for storyboards that ibtool refuses.
A storyboard that the model reports a problem for counts as different.

    storyboard-model.py <corpus> <reference> [--list]

<corpus> and <reference> are those of corpus.py. Build ibtool's tests first.
--list prints every storyboard, not only the different ones. Exits with 1 if
one is different."""

import argparse
import os
import plistlib
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))


def flatten(name, value, lines):
    if not isinstance(value, dict):
        mark = "#" if type(value) is int else ""
        lines.append("info %s %s%s" % (name, mark, value))
        return
    lines.append("info %s {}" % name)
    for key, entry in value.items():
        flatten("%s/%s" % (name, key), entry, lines)


def readProducts(folder):
    lines = ["nib " + name[:-4] for name in os.listdir(folder)
             if name.endswith(".nib")]
    with open(os.path.join(folder, "Info.plist"), "rb") as handle:
        for key, value in plistlib.load(handle).items():
            flatten(key, value, lines)
    return sorted(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus")
    parser.add_argument("reference")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--model", default=os.path.join(
        ROOT, "tests/obj/storyboard-model"))
    options = parser.parse_args()
    count = different = 0
    with open(os.path.join(options.reference, "list.tsv"),
              encoding="utf-8") as handle:
        rows = [line.rstrip("\n").split("\t") for line in handle]
    for number, runtime, document in rows:
        if not runtime.startswith("iOS") or \
                not document.endswith(".storyboard"):
            continue
        count += 1
        output = os.path.join(options.reference, "pass1", number)
        stem = os.path.splitext(os.path.basename(document))[0]
        folder = None
        for path, names, _ in os.walk(output):
            if stem + ".storyboardc" in names:
                folder = os.path.join(path, stem + ".storyboardc")
        result = subprocess.run(
            [options.model, os.path.join(options.corpus, document)],
            capture_output=True, text=True, timeout=60)
        ours = [line for line in result.stdout.splitlines()
                if line.startswith(("nib ", "info "))]
        apple = readProducts(folder) if folder else None
        same = result.returncode == 0 and ours == apple
        different += not same
        if options.list or not same:
            print("%s\t%s\t%s" % (number, "same" if same else "different",
                                  document))
        if not same:
            for line in sorted(set(apple or []) - set(ours)):
                print("  only Apple: " + line)
            for line in sorted(set(ours) - set(apple or [])):
                print("  only ours: " + line)
            for line in result.stderr.splitlines()[:3]:
                print("  " + line)
    print("%d storyboards, %d different" % (count, different))
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
