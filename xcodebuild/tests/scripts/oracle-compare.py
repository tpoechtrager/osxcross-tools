#!/usr/bin/env python3
# Compares the output of this xcodebuild with the output of Apple's
# xcodebuild that was measured on a Mac (the "oracle", which is not part of
# the repository):
#
#   ORACLE/projects/<name>/   the test projects, written by hand
#   ORACLE/apple/<name>/      what Apple's xcodebuild printed for them:
#                             list.txt, list.json, settings/*.txt, *.json
#
# Each measured file starts with the command line that produced it
# ("Command line invocation:"), or, for JSON files, the command line is
# derived from the text file of the same name. The script runs this
# xcodebuild with the same arguments in the project directory and compares:
#
#   list.txt, list.json   line by line, after the invocation line
#   settings/*            setting by setting; paths of the Mac (the project,
#                         the home directory, the SDK, the hash in the
#                         name of DerivedData) are replaced by placeholders
#                         on both sides
#
# Usage: oracle-compare.py [--oracle DIR] [--xcodebuild PATH] [--verbose]
#                          [name...]
#
# The SDK is found through the xcrun of OSXCross in PATH, as by xcodebuild
# itself. Exits with 1 if any file differs in a setting that both sides
# have or in a setting that only this xcodebuild has; settings that only
# Apple's has are counted, and listed with --verbose.
#
# If Apple's xcodebuild found an SDK that this host does not have (the
# iPhoneOS SDK of the Mac, when xcrun has only a macOS SDK), the settings
# that come from the SDK are left out of the comparison and counted as
# skipped.

import argparse
import json
import os
import re
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DEFAULT_ORACLE = os.path.join(os.path.dirname(os.path.dirname(ROOT)),
                              "_scratch", "xcodebuild", "oracle")
MAC_PROJECTS = "/Users/tester/oc-xcodebuild.noindex/projects/"
MAC_HOME = "/Users/tester"
# What an SDK that is not installed here decides: its path and version.
SDK_SETTINGS = ("SDKROOT", "LLVM_TARGET_TRIPLE_OS_VERSION")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def invocation(text):
    """The arguments of the invocation line, without the program."""
    lines = text.splitlines()
    for i, line in enumerate(lines):
        if line == "Command line invocation:" and i + 1 < len(lines):
            return shlex.split(lines[i + 1].strip())[1:]
    return None


def run(xcodebuild, args, cwd):
    result = subprocess.run([xcodebuild] + args, cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    return (result.stdout.decode("utf-8", "replace"),
            result.stderr.decode("utf-8", "replace"), result.returncode)


def parse_text_settings(text):
    """{target: {name: value}} of -showBuildSettings text output."""
    blocks = {}
    current = None
    for line in text.splitlines():
        m = re.match(r"^Build settings for action \S+ and target (.+):$", line)
        if m:
            current = blocks.setdefault(m.group(1), {})
            continue
        m = re.match(r"^    ([A-Za-z0-9_]+) = (.*)$", line)
        if m and current is not None:
            current[m.group(1)] = m.group(2)
        elif not line:
            current = None
    return blocks


def parse_json_settings(text):
    try:
        data = json.loads(text)
    except ValueError:
        return {}
    return {entry.get("target"): entry.get("buildSettings", {})
            for entry in data if isinstance(entry, dict)}


def normalizer(apple, ours, project_dir, name):
    """A function that replaces machine-specific paths in a value."""
    pairs = []
    for settings, project, home in ((apple, MAC_PROJECTS + name, MAC_HOME),
                                    (ours, project_dir,
                                     os.path.expanduser("~"))):
        sdk = settings.get("SDKROOT", "")
        sdk = sdk if sdk.startswith("/") else ""
        user = settings.get("USER", "")
        pairs.append([(project, "<PROJECT>"), (sdk, "<SDK>"),
                      (home, "<HOME>"), (user, "<USER>")])

    def normalize(side, value):
        for old, new in pairs[side]:
            if old:
                value = value.replace(old, new)
        # The name of a DerivedData directory depends on the path of the
        # project.
        return re.sub(r"(DerivedData/[^/]+)-[a-z]{28}", r"\1-<HASH>", value)

    return normalize


class Report:
    def __init__(self, verbose):
        self.verbose = verbose
        self.failed = False

    def compare_settings(self, label, apple, ours, project_dir, name):
        normalize = normalizer(apple, ours, project_dir, name)
        same = different = skipped = 0
        missing = sorted(set(apple) - set(ours))
        extra = sorted(set(ours) - set(apple))
        lines = []
        missing_sdk = (apple.get("SDKROOT", "").startswith("/")
                       and not ours.get("SDKROOT", "/").startswith("/"))
        for key in sorted(set(apple) & set(ours)):
            a = normalize(0, apple[key])
            o = normalize(1, ours[key])
            if missing_sdk and (key in SDK_SETTINGS
                                or key.endswith("_DEPLOYMENT_TARGET")):
                skipped += 1
            elif a == o:
                same += 1
            else:
                different += 1
                lines.append("    %s:\n      apple: %s\n      ours:  %s"
                             % (key, a, o))
        for key in extra:
            lines.append("    %s: only ours: %s"
                         % (key, normalize(1, ours[key])))
        print("%s: %d same, %d different, %d only Apple's, %d only ours%s"
              % (label, same, different, len(missing), len(extra),
                 ", %d skipped (SDK not installed)" % skipped
                 if skipped else ""))
        if lines:
            print("\n".join(lines))
            self.failed = True
        if self.verbose and missing:
            print("    only Apple's: " + " ".join(missing))

    def compare_text(self, label, apple, ours):
        apple_lines = strip_invocation(apple)
        ours_lines = strip_invocation(ours)
        if apple_lines == ours_lines:
            print("%s: same" % label)
            return
        self.failed = True
        print("%s: different" % label)
        import difflib
        for line in difflib.unified_diff(apple_lines, ours_lines, "apple",
                                         "ours", lineterm=""):
            print("    " + line)


def strip_invocation(text):
    lines = text.splitlines()
    if lines[:1] == ["Command line invocation:"]:
        lines = lines[3:]
    # Messages of IDERunDestination and the destination warning come from
    # parts of Xcode that this xcodebuild does not have.
    return [line for line in lines
            if "IDERunDestination" not in line
            and "WARNING: Using the first of multiple" not in line
            and not line.startswith("{ platform:")]


def compare_project(name, oracle, xcodebuild, report):
    apple_dir = os.path.join(oracle, "apple", name)
    project_dir = os.path.join(oracle, "projects", name)

    for list_file in ("list.txt", "list.json"):
        path = os.path.join(apple_dir, list_file)
        if not os.path.exists(path):
            continue
        apple = read(path)
        args = invocation(read(os.path.join(apple_dir, "list.txt")))
        if args is None:
            continue
        if list_file.endswith(".json"):
            args = args + ["-json"]
        out, err, _ = run(xcodebuild, args, project_dir)
        report.compare_text("%s/%s" % (name, list_file), apple, out + err)

    settings_dir = os.path.join(apple_dir, "settings")
    if not os.path.isdir(settings_dir):
        return

    for file_name in sorted(os.listdir(settings_dir)):
        path = os.path.join(settings_dir, file_name)
        text_path = re.sub(r"\.json$", ".txt", path)
        if not os.path.exists(text_path):
            continue
        args = invocation(read(text_path))
        if args is None:
            continue
        label = "%s/settings/%s" % (name, file_name)
        if file_name.endswith(".json"):
            args = args + ["-json"]
            apple = parse_json_settings(read(path))
            out, err, code = run(xcodebuild, args, project_dir)
            ours = parse_json_settings(out)
        else:
            apple = parse_text_settings(read(path))
            out, err, code = run(xcodebuild, args, project_dir)
            ours = parse_text_settings(out)
        if code != 0 and apple:
            report.failed = True
            print("%s: xcodebuild failed: %s" % (label, err.strip()))
            continue
        for target in sorted(set(apple) | set(ours)):
            if target not in ours or target not in apple:
                report.failed = True
                print("%s: target %s only in %s" % (
                    label, target, "ours" if target in ours else "Apple's"))
                continue
            report.compare_settings("%s [%s]" % (label, target),
                                    apple[target], ours[target],
                                    project_dir, name)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--oracle", default=DEFAULT_ORACLE)
    parser.add_argument("--xcodebuild", default=os.path.join(ROOT,
                                                             "xcodebuild"))
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("names", nargs="*")
    options = parser.parse_args()

    names = options.names or sorted(os.listdir(os.path.join(options.oracle,
                                                            "apple")))
    report = Report(options.verbose)

    for name in names:
        compare_project(name, options.oracle,
                        os.path.abspath(options.xcodebuild), report)

    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
