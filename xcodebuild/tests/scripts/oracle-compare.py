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
#   apple/_cli/*          the command line cases (<case>.cmd, .rc, .out,
#                         .err): the exit code, the error message, the
#                         invocation and, for -list and -showBuildSettings,
#                         the output. Cases for features that this
#                         xcodebuild does not have (-version, -showsdks,
#                         -help) and builds are skipped.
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
import shutil
import subprocess
import sys
import tempfile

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


# The cases of apple/_cli that this xcodebuild does not run: they build, or
# are about -version, -showsdks and -help.
CLI_SKIPPED = ("configuration-nope", "no-action", "help", "version",
               "version-sdk", "version-sdk-path", "showsdks", "showsdks-json")


def make_cli_dirs(oracle, root):
    """The directories that measure-cli-mac.sh used for its cases."""
    projects = os.path.join(oracle, "projects")

    def copy(source, target):
        if os.path.isdir(os.path.join(projects, source)):
            shutil.copytree(os.path.join(projects, source),
                            os.path.join(root, target))

    copy("tool", "tool")
    copy("tool", "two")
    if os.path.isdir(os.path.join(root, "two")):
        shutil.copytree(os.path.join(projects, "tool", "tool.xcodeproj"),
                        os.path.join(root, "two", "other.xcodeproj"))
    copy("tool", "both")
    if os.path.isdir(os.path.join(root, "both")):
        workspace = os.path.join(root, "both", "both.xcworkspace")
        os.makedirs(workspace)
        with open(os.path.join(workspace, "contents.xcworkspacedata"),
                  "w") as f:
            f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Workspace\n'
                    '   version = "1.0">\n   <FileRef\n'
                    '      location = "group:tool.xcodeproj">\n'
                    '   </FileRef>\n</Workspace>\n')
    copy("cli-sort", "schemes-only")
    copy("schemes", "schemes")
    os.makedirs(os.path.join(root, "empty"))


def cli_normalizer(oracle, root):
    """Replaces the directories of the Mac and of this run by placeholders,
    and the program by its name."""
    projects = os.path.join(oracle, "projects")

    def normalize(text):
        text = text.replace(MAC_PROJECTS, "<PROJECTS>/")
        text = text.replace(projects + "/", "<PROJECTS>/")
        text = text.replace("/Users/tester/oc-xcodebuild.noindex/cli", "<CLI>")
        text = text.replace(root, "<CLI>")
        return re.sub(r"(?m)^    \S*xcodebuild( |$)", r"    xcodebuild\1", text)

    return normalize


def message_lines(text):
    """The messages of xcodebuild, without timestamps and the usage text."""
    return [line for line in text.splitlines()
            if line.startswith("xcodebuild: error:")
            or line.startswith("xcodebuild: warning:")]


def compare_cli(oracle, xcodebuild, report, only):
    cli_dir = os.path.join(oracle, "apple", "_cli")
    if not os.path.isdir(cli_dir):
        return
    root = tempfile.mkdtemp(prefix="oc-cli-")
    try:
        make_cli_dirs(oracle, root)
        normalize = cli_normalizer(oracle, root)
        for file_name in sorted(os.listdir(cli_dir)):
            if not file_name.endswith(".cmd"):
                continue
            case = file_name[:-4]
            if case in CLI_SKIPPED or (only and case not in only):
                continue
            compare_cli_case(case, cli_dir, os.path.join(oracle, "projects"),
                             root, xcodebuild, normalize, report)
    finally:
        shutil.rmtree(root)


def compare_cli_case(case, cli_dir, projects, root, xcodebuild, normalize,
                     report):
    label = "_cli/" + case
    command = read(os.path.join(cli_dir, case + ".cmd")).strip()
    directory, _, rest = command.partition("; xcodebuild")
    directory = directory[len("cd "):]
    args = shlex.split(rest.replace(MAC_PROJECTS, projects + "/"))
    out, err, code = run(xcodebuild, args, os.path.join(root, directory))
    apple_code = int(read(os.path.join(cli_dir, case + ".rc")).strip())
    apple_out = read(os.path.join(cli_dir, case + ".out"))
    apple_err = read(os.path.join(cli_dir, case + ".err"))

    problems = []
    if code != apple_code:
        problems.append("exit code: apple %d, ours %d" % (apple_code, code))
    apple_messages = message_lines(normalize(apple_err))
    our_messages = message_lines(normalize(err))
    if apple_messages != our_messages:
        problems.append("messages:\n      apple: %s\n      ours:  %s"
                        % (apple_messages, our_messages))

    if "-json" in args and "-showBuildSettings" in args:
        pass
    elif "-showBuildSettings" in args and apple_code == 0:
        # The blocks before the settings, and the settings themselves.
        marker = "Build settings for action"
        a_head = normalize(apple_out).split(marker)[0]
        o_head = normalize(out).split(marker)[0]
        if a_head != o_head:
            problems.append("output before the settings:\n      apple: %r"
                            "\n      ours:  %r" % (a_head, o_head))
        apple_settings = parse_text_settings(apple_out)
        our_settings = parse_text_settings(out)
        if sorted(apple_settings) != sorted(our_settings):
            problems.append("targets: apple %s, ours %s"
                            % (sorted(apple_settings), sorted(our_settings)))
    elif apple_code != 0 or "-list" in args:
        if normalize(apple_out).strip() != normalize(out).strip():
            problems.append("stdout:\n      apple: %r\n      ours:  %r"
                            % (normalize(apple_out), normalize(out)))

    if problems:
        report.failed = True
        print("%s: different" % label)
        for problem in problems:
            print("    " + problem)
    else:
        print("%s: same" % label)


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

    xcodebuild = os.path.abspath(options.xcodebuild)
    for name in names:
        if name == "_cli":
            compare_cli(options.oracle, xcodebuild, report, ())
        elif name.startswith("_cli/"):
            compare_cli(options.oracle, xcodebuild, report, (name[5:],))
        else:
            compare_project(name, options.oracle, xcodebuild, report)

    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
