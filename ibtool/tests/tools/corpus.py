#!/usr/bin/env python3
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: GPL-2.0-only
"""Compiles the interface files of the corpus with the options of the reference
run and prints for each one whether the output is the same as Apple's, the
document is refused (with the first reason) or the output is different.

    corpus.py <corpus> <reference> [--targets] [--expect <file>] [--jobs N]
              [--list] [--loaded <file>]

<corpus> and <reference> are the unpacked archives of the corpus and of Apple's
outputs. Build ibtool and its tests first. --targets compiles the files with
several targets for each of these. --expect names a file with one name per line
(the first column of the reference's lists) that must be "same". --list prints
every file, not only the different ones.

An XIB with constraints may differ in frames only (tests/harness/frames.h). It
is "same" if --loaded names a file with a line for it: the load check
(tests/mac/load.m) passed for this pair. The first three columns are the hash of
our output, the hash of Apple's and the deployment target. Else it is "frames"
(same but for frames), and printed with the three.

A document that needs the tolerance of the order of the storyboard outlets
(tests/harness/outlet-order.h) is "outlets", which --expect accepts.

A document that needs the tolerance of repeated trait storages
(tests/harness/storages.h) is "copies", which --expect accepts.

A file that Apple's ibtool refused in the reference run is "apple-refused" if
ibtool refuses it too and "different" if it does not. Exits with 1 if an output
is different or an expected file is not the same."""

import argparse
import collections
import concurrent.futures
import hashlib
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
NOT_PRODUCTS = ("log.txt", "status")


def readList(path):
    with open(path, encoding="utf-8") as handle:
        return [line.rstrip("\n").split("\t") for line in handle if line.strip()]


def getArguments(document, output, devices, target):
    """The command of the reference run, see reference-command.sh."""
    directory = output
    parent = os.path.basename(os.path.dirname(document))
    if parent.endswith(".lproj"):
        directory = os.path.join(output, parent)
    os.makedirs(directory, exist_ok=True)
    arguments = [
        "--errors", "--warnings", "--notices", "--module", "App",
        "--output-partial-info-plist", os.path.join(output, "partial.plist"),
        "--auto-activate-custom-fonts"]
    if devices == "cat":
        arguments += ["--target-device", "ipad", "--platform", "macosx"]
    else:
        for device in devices.split(","):
            arguments += ["--target-device", device]
    arguments += ["--minimum-deployment-target", target,
                  "--output-format", "human-readable-text"]
    stem = os.path.splitext(os.path.basename(document))[0]
    if document.endswith(".storyboard"):
        arguments += ["--compilation-directory", directory, document]
    else:
        arguments += ["--compile", os.path.join(directory, stem + ".nib"),
                      document]
    return arguments


def listFiles(directory):
    files = []
    for path, _, names in os.walk(directory):
        files += [os.path.relpath(os.path.join(path, name), directory)
                  for name in names]
    return files


def getHash(directory, names=None):
    digest = hashlib.sha256()
    for name in sorted(names or listFiles(directory)):
        with open(os.path.join(directory, name), "rb") as handle:
            data = handle.read()
        digest.update(b"%s\0%d\0" % (name.encode(), len(data)))
        digest.update(data)
    return digest.hexdigest()


def check(job, options, work):
    name, devices, target, document, reference, status = job
    # The reference run left out watchOS and tvOS, which have no status.
    apple = None
    if os.path.exists(status):
        with open(status, encoding="utf-8") as handle:
            apple = int(handle.read())
    output = os.path.join(work, name)
    os.makedirs(output)
    result = subprocess.run(
        [options.ibtool] + getArguments(document, output, devices, target),
        cwd=options.corpus, capture_output=True, timeout=60)
    text = result.stdout.decode("utf-8", "replace")
    if result.returncode == 1:
        reasons = re.findall(r"error: (.*?)(?: \[\d+\])?$", text, re.MULTILINE)
        if listFiles(output):
            return name, document, "different", "refused, but wrote a file"
        if not reasons:
            return name, document, "different", "refused without a reason"
        state = "apple-refused" if apple else "refused"
        return name, document, state, reasons[0]
    if result.returncode:
        return name, document, "different", \
            "exit status %d" % result.returncode
    if apple != 0:
        return name, document, "different", "Apple refused this document" \
            if apple else "Apple's ibtool did not compile this document"

    expected = sorted(entry for entry in os.listdir(reference)
                      if entry not in NOT_PRODUCTS)
    if sorted(os.listdir(output)) != expected:
        return name, document, "different", "other products"
    differences = []
    for entry in expected:
        arguments = [options.compare]
        if document.endswith(".xib"):
            arguments += ["--document",
                          os.path.join(options.corpus, document)]
        compared = subprocess.run(
            arguments + [os.path.join(reference, entry),
             os.path.join(output, entry)], capture_output=True)
        lines = compared.stdout.decode("utf-8", "replace").splitlines()
        errors = compared.stderr.decode("utf-8", "replace").splitlines()
        if compared.returncode or errors:
            differences += ["nib-compare: exit status %d" %
                            compared.returncode] + errors[:3] + lines
        else:
            differences += [line for line in lines
                            if line.startswith("tolerance ")]
    if any(not line.startswith("tolerance ") for line in differences):
        return name, document, "different", "\n".join(differences[:8])
    copies = any(line.startswith("tolerance storage copies:")
                 for line in differences)
    if any(line.startswith("tolerance frames:") for line in differences):
        # A load check is one of these two products at this target.
        products = [name for name in listFiles(reference)
                    if name.split(os.sep)[0] in expected]
        digest = (getHash(output), getHash(reference, products), target)
        if digest not in options.loads:
            return name, document, "frames", \
                "%s %s" % (" ".join(digest), ", ".join(differences))
    if any(line.startswith("tolerance storyboard outlet order:")
           for line in differences):
        return name, document, "outlets", ", ".join(differences)
    if copies:
        return name, document, "copies", ", ".join(differences)
    return name, document, "same", ", ".join(differences)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus")
    parser.add_argument("reference")
    parser.add_argument("--targets", action="store_true")
    parser.add_argument("--expect")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--loaded")
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--ibtool",
                        default=os.path.join(ROOT, "ibtool"))
    parser.add_argument("--compare",
                        default=os.path.join(ROOT, "tests/obj/nib-compare"))
    options = parser.parse_args()
    options.corpus = os.path.abspath(options.corpus)
    reference = os.path.abspath(options.reference)
    options.ibtool = os.path.abspath(options.ibtool)
    options.compare = os.path.abspath(options.compare)
    options.loads = set()
    if options.loaded:
        options.loads = {tuple(row[:3]) for row in readList(options.loaded)}

    jobs = []
    if options.targets:
        for name, devices, target, document in \
                readList(os.path.join(reference, "targets.tsv")):
            devices = {"mac": "mac", "cat": "cat"}.get(devices, devices)
            output = os.path.join(reference, "targets", name)
            jobs.append((name, devices, target, document, output,
                         os.path.join(output, "status")))
    else:
        for number, runtime, document in \
                readList(os.path.join(reference, "list.tsv")):
            mac = runtime.startswith("MacOSX")
            output = os.path.join(reference, "pass1", number)
            jobs.append((number, "mac" if mac else "iphone,ipad",
                         "14.0" if mac else "17.0", document, output,
                         os.path.join(output, "status")))

    expected = []
    if options.expect:
        expected = [row[0] for row in readList(options.expect)]
        if not expected:
            parser.error("--expect names no file")

    with tempfile.TemporaryDirectory() as work:
        with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
            results = list(pool.map(
                lambda job: check(job, options, work), jobs))

    counts = collections.Counter(result[2] for result in results)
    reasons = collections.Counter()
    for name, document, state, detail in results:
        if options.list or state in ("different", "frames"):
            print("%s\t%s\t%s\t%s" % (name, state, document, detail))
        if state == "refused":
            reasons[re.sub(r'"[^"<>]*"', '"..."', detail)] += 1
    print("%d files: %d same, %d refused, %d apple-refused, %d different" %
          (len(results), counts["same"], counts["refused"],
           counts["apple-refused"], counts["different"]))
    if counts["frames"]:
        print("%d same but for frames, without a load check" % counts["frames"])
    if counts["outlets"]:
        print("%d same but for the order of the storyboard outlets" %
              counts["outlets"])
    if counts["copies"]:
        print("%d same but for repeated trait storages" % counts["copies"])
    for reason, count in reasons.most_common(15):
        print("%6d  %s" % (count, reason))
    for name, document, state, _ in results:
        if state == "apple-refused":
            print("apple-refused: %s %s" % (name, document))
    states = {result[0]: result[2] for result in results}
    missing = [name for name in expected
               if states.get(name) not in ("same", "copies", "outlets")]
    for name in missing:
        print("expected to be same: %s is %s" %
              (name, states.get(name, "not in the reference")))
    return 1 if counts["different"] or missing else 0


if __name__ == "__main__":
    sys.exit(main())
