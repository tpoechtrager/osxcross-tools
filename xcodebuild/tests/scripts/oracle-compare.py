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
#   build.txt             the build plan: the steps of the -verbose build log
#                         against the steps of -dry-run, see "The build plan"
#                         below
#
# Usage: oracle-compare.py [--oracle DIR] [--xcodebuild PATH] [--verbose]
#                          [--no-plan] [name...]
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
# The build of the SDK: the SDK of OSXCross can come from another Xcode
# than the one of the measurements. Only whether both have them counts.
SDK_BUILD_SETTINGS = ("SDK_PRODUCT_BUILD_VERSION",
                      "PLATFORM_PRODUCT_BUILD_VERSION")
MAC_DERIVED = "/Users/tester/oc-xcodebuild.noindex/dd/"
MAC_XCODE = ("/Users/tester/oc-xcodebuild.noindex/Xcode.app/Contents/"
             "Developer/")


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
            elif a == o or key in SDK_BUILD_SETTINGS:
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


# ---------------------------------------------------------------------------
# The build plan
#
# build.txt is the log of "xcodebuild -verbose build". It consists of steps:
#
#   <Kind> <title> (in target 'T' from project 'P')
#       cd <directory>
#       <command>
#
# -dry-run prints the steps of this xcodebuild in the same form. The steps
# are compared by kind and title, the commands argument by argument, after
# the paths of both sides have been replaced by placeholders. Apple's steps
# are run in parallel and in an order that depends on the scheduler; only
# the order listed in ORDERED_KINDS is compared.
#
# Apple's log has steps that this xcodebuild does not have on purpose, and
# arguments that it does not pass. They are listed here with their reasons.
# ---------------------------------------------------------------------------

# Steps of Apple's log that are not part of the plan. A step that is not in
# a target ("in target" is missing) belongs to the setup of Xcode's build
# system and is never compared.
SKIPPED_KINDS = {
    "ScanDependencies": "explicit module builds of Xcode's scheduler",
    "PrecompileModule": "explicit module builds of Xcode's scheduler",
    "ClangStatCache": "stat cache of the SDK, only for Xcode's Clang",
    "ExecuteExternalTool": "probes of the compiler and linker",
    "ProcessProductPackagingDER": "needs derq, a tool of macOS",
    "RegisterExecutionPolicyException":
        "registers the product with the execution policy of macOS",
    "RegisterWithLaunchServices":
        "registers the app with the Launch Services of macOS",
    "Validate": "check by Xcode that does not change the product",
    "GenerateTAPI": "stub for eager linking, needs Apple's tapi",
}

# Steps of Apple's log that are not part of the plan, by kind and a regular
# expression for the title.
SKIPPED_STEPS = [
    ("WriteAuxiliaryFile", r"\.Dependency(Static)?MetadataFileList$",
     "build graph metadata of Xcode's scheduler"),
    ("WriteAuxiliaryFile", r"-common-args\.resp$",
     "the arguments are on the command line instead of a response file"),
    ("SymLink", r"^<OBJ>/EagerLinkingTBDs/",
     "link of the stub of GenerateTAPI"),
]

# Arguments of Apple's commands that this xcodebuild does not pass, with the
# number of arguments after it that belong to it.
SKIPPED_ARGUMENTS = {
    "-ivfsstatcache": (1, "stat cache of the SDK, only for Xcode's Clang"),
    "-ivfsoverlay": (1, "headers of the product are copied before compiling"),
}
SKIPPED_ARGUMENT_PREFIXES = {
    "-fmodules-prune-interval=": "housekeeping of Xcode's module cache",
    "-fmodules-prune-after=": "housekeeping of Xcode's module cache",
    "-fbuild-session-file=": "housekeeping of Xcode's module cache",
    "-fmodules-validate-once-per-build-session":
        "housekeeping of Xcode's module cache",
}

# Arguments of Apple's commands that match one of these regular expressions
# are not compared.
SKIPPED_ARGUMENT_REGEXES = {
    r"^-[LF]<OBJ>/EagerLinkingTBDs/":
        "the directory of the stubs of GenerateTAPI, which this xcodebuild "
        "does not generate",
}

# The kinds whose order is compared, per target: all steps of one group come
# before all steps of the next group in both logs.
ORDERED_KINDS = [
    ["CompileC"],
    ["Ld", "Libtool"],
    ["CreateUniversalBinary"],
    ["CodeSign"],
    ["Touch"],
]

COMMAND_KINDS = ("CompileC", "Ld", "Libtool", "CreateUniversalBinary",
                 "CodeSign", "CpHeader", "CpResource", "Copy", "SymLink",
                 "MkDir", "Touch", "CopyStringsFile", "ProcessInfoPlistFile",
                 "PhaseScriptExecution", "ProcessProductPackaging")
NOT_STEPS = {"Build", "Command", "Prepare", "The", "Target"}
STEP_RE = re.compile(r"^([A-Z][A-Za-z]+) (.*)$")
TARGET_RE = re.compile(r" \(in target '(.*)' from project '(.*)'\)$")
SDK_RE = re.compile(r"(?:/[^/\s]+)*?/([A-Za-z]+)[0-9.]*\.sdk")


class Step:
    def __init__(self, kind, title, target):
        self.kind = kind
        self.title = title
        self.target = target
        self.lines = []

    def directory(self):
        for line in self.lines:
            if line.startswith("    cd "):
                return line[7:]
        return ""

    def command_line(self):
        """The last indented line: the command that the step runs."""
        for line in reversed(self.lines):
            if line.startswith("    ") and line.strip():
                return line.strip()
        return ""

    def content(self):
        """What WriteAuxiliaryFile writes: the lines after write-file."""
        out = []
        found = False
        for line in self.lines:
            if found:
                if not line:
                    break
                out.append(line)
            elif line.startswith("    write-file "):
                found = True
        return "\n".join(out)


def parse_steps(text):
    steps = []
    previous_empty = True
    for line in text.splitlines():
        m = STEP_RE.match(line)
        if m and previous_empty and m.group(1) not in NOT_STEPS:
            title = m.group(2)
            target = None
            t = TARGET_RE.search(title)
            if t:
                target = t.group(1)
                title = title[:t.start()]
            steps.append(Step(m.group(1), title, target))
        elif steps:
            steps[-1].lines.append(line)
        previous_empty = not line
    return steps


class PlanNormalizer:
    """Replaces the paths of one side by placeholders."""

    def __init__(self, project, side_is_apple, name):
        if side_is_apple:
            self.pairs = [
                (MAC_PROJECTS + name, "<SRC>"),
                (MAC_DERIVED + name + "/Build/Intermediates.noindex", "<OBJ>"),
                (MAC_DERIVED + name + "/Build/Products", "<SYM>"),
                (MAC_XCODE + "Toolchains/XcodeDefault.xctoolchain/usr/bin",
                 "<BIN>"),
            ]
        else:
            # The invocation of Apple's log, with its SYMROOT and OBJROOT,
            # is used for this xcodebuild too.
            self.pairs = [
                (project, "<SRC>"),
                (MAC_DERIVED + name + "/Build/Intermediates.noindex", "<OBJ>"),
                (MAC_DERIVED + name + "/Build/Products", "<SYM>"),
            ]

    def text(self, value):
        for old, new in self.pairs:
            value = value.replace(old, new)
        # Objects of sources with the same name have the MD5 of the path of
        # the source in their name, which differs between the machines.
        value = re.sub(r"-[0-9a-f]{32}\.(o|d|dia)\b", r"-<MD5>.\1", value)
        return SDK_RE.sub(lambda m: "<SDK:%s>" % m.group(1), value)

    def tokens(self, line):
        try:
            tokens = shlex.split(line)
        except ValueError:
            tokens = line.split()
        return [self.text(token) for token in tokens]


def expand_response_files(tokens, files):
    out = []
    for token in tokens:
        if token.startswith("@") and token[1:] in files:
            out.extend(files[token[1:]])
        else:
            out.append(token)
    return out


def drop_skipped_arguments(tokens):
    out = []
    skip = 0
    for token in tokens:
        if skip:
            skip -= 1
        elif token in SKIPPED_ARGUMENTS:
            skip = SKIPPED_ARGUMENTS[token][0]
        elif any(token.startswith(prefix)
                 for prefix in SKIPPED_ARGUMENT_PREFIXES):
            pass
        elif any(re.search(pattern, token)
                 for pattern in SKIPPED_ARGUMENT_REGEXES):
            pass
        else:
            out.append(token)
    return out


def normalize_command(tokens):
    """Reduces the program to its name: Apple calls the tools of the
    toolchain by their path, this xcodebuild through xcrun."""
    if tokens and tokens[0] == "xcrun":
        tokens = tokens[1:]
    if tokens:
        tokens = [os.path.basename(tokens[0])] + tokens[1:]
    # The tool that builtin-copy strips with.
    for i, token in enumerate(tokens[:-1]):
        if token == "-strip-tool":
            tokens[i + 1] = os.path.basename(tokens[i + 1])
    return tokens


class PlanSide:
    """The steps of one log, normalized."""

    def __init__(self, steps, normalizer):
        self.steps = []
        responses = {}
        for step in steps:
            if (step.kind == "WriteAuxiliaryFile"
                    and step.title.endswith(".resp")):
                responses[normalizer.text(step.title)] = normalizer.tokens(
                    step.content())
        for step in steps:
            if step.target is None or step.kind in SKIPPED_KINDS:
                continue
            title = normalizer.text(step.title)
            if any(step.kind == kind and re.search(pattern, title)
                   for kind, pattern, _ in SKIPPED_STEPS):
                continue
            command = []
            if step.kind in COMMAND_KINDS:
                command = normalizer.tokens(step.command_line())
                command = expand_response_files(command, responses)
                command = normalize_command(command)
            self.steps.append({
                "kind": step.kind,
                "title": title,
                "target": step.target,
                "directory": normalizer.text(step.directory()),
                "command": command,
            })

    def keyed(self):
        """{(target, kind, title, occurrence): step}"""
        seen = {}
        out = {}
        for step in self.steps:
            key = (step["target"], step["kind"], step["title"])
            seen[key] = seen.get(key, 0) + 1
            out[key + (seen[key],)] = step
        return out


def order_violations(side):
    """The steps of a target that come after a step of a later group."""
    rank = {}
    for index, group in enumerate(ORDERED_KINDS):
        for kind in group:
            rank[kind] = index
    problems = []
    last = {}
    for step in side.steps:
        if step["kind"] not in rank:
            continue
        mine = rank[step["kind"]]
        later = last.get(step["target"], -1)
        if mine < later:
            problems.append("%s: %s %s comes after a later step" % (
                step["target"], step["kind"], step["title"]))
        last[step["target"]] = max(later, mine)
    return problems


def diff_commands(apple, ours):
    import difflib
    matcher = difflib.SequenceMatcher(None, apple, ours, autojunk=False)
    lines = []
    for tag, a1, a2, b1, b2 in matcher.get_opcodes():
        if tag == "equal":
            continue
        lines.append("      %s: apple %s | ours %s" % (
            tag, " ".join(apple[a1:a2]) or "-", " ".join(ours[b1:b2]) or "-"))
    return lines


def missing_sdk(text):
    """The platform of Apple's log whose SDK xcrun does not find."""
    for platform in sorted(set(re.findall(r"/Platforms/(\w+)\.platform/",
                                          text))):
        result = subprocess.run(
            ["xcrun", "--sdk", platform.lower(), "--show-sdk-path"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode != 0:
            return platform
    return None


def build_logs(apple_dir):
    """build.txt and the logs of other configurations (build-Release.txt),
    not those of schemes and of the second build."""
    names = []
    for file_name in sorted(os.listdir(apple_dir)):
        if re.match(r"^build(-[A-Za-z0-9_]+)?\.txt$", file_name) and \
                file_name not in ("build-scheme.txt", "build-second.txt"):
            names.append(file_name)
    return names


def compare_plan(name, oracle, xcodebuild, report):
    apple_dir = os.path.join(oracle, "apple", name)
    for file_name in build_logs(apple_dir):
        compare_build_log(name, file_name, oracle, xcodebuild, report)


def compare_build_log(name, file_name, oracle, xcodebuild, report):
    apple_dir = os.path.join(oracle, "apple", name)
    project_dir = os.path.join(oracle, "projects", name)
    label = "%s/%s" % (name, file_name)
    apple_text = read(os.path.join(apple_dir, file_name))
    args = invocation(apple_text)
    if args is None:
        return
    platform = missing_sdk(apple_text)
    if platform:
        print("%s: skipped, there is no %s SDK" % (label, platform))
        return
    # -verbose is accepted and does nothing here.
    out, err, code = run(xcodebuild, args + ["-dry-run"], project_dir)
    if code != 0:
        report.failed = True
        print("%s: xcodebuild failed: %s" % (label, err.strip()))
        return

    apple = PlanSide(parse_steps(apple_text),
                     PlanNormalizer(project_dir, True, name))
    ours = PlanSide(parse_steps(out),
                    PlanNormalizer(project_dir, False, name))
    apple_steps = apple.keyed()
    our_steps = ours.keyed()
    # Apple's build stopped at the first failing step.
    failed = "** BUILD FAILED **" in apple_text
    same = 0
    lines = []

    for key in sorted(set(apple_steps) - set(our_steps)):
        lines.append("    only Apple's: %s %s [%s]" % (key[1], key[2],
                                                        key[0]))
    for key in sorted(set(our_steps) - set(apple_steps)):
        if not failed:
            lines.append("    only ours: %s %s [%s]" % (key[1], key[2],
                                                         key[0]))
    for key in sorted(set(apple_steps) & set(our_steps)):
        a = apple_steps[key]
        o = our_steps[key]
        a_command = drop_skipped_arguments(a["command"])
        problems = []
        if a["directory"] != o["directory"]:
            problems.append("      cd: apple %s, ours %s" % (a["directory"],
                                                            o["directory"]))
        if a_command != o["command"]:
            problems.extend(diff_commands(a_command, o["command"]))
        if problems:
            lines.append("    %s %s [%s]:" % (key[1], key[2], key[0]))
            lines.extend(problems)
        else:
            same += 1

    for side, text in ((apple, "Apple's"), (ours, "ours")):
        if side is ours and failed:
            continue
        for problem in order_violations(side):
            lines.append("    order in %s log: %s" % (text, problem))

    print("%s: %d steps same, %d different or missing%s"
          % (label, same, sum(1 for line in lines
                              if not line.startswith("      ")),
             " (Apple's build failed)" if failed else ""))
    if lines:
        report.failed = True
        print("\n".join(lines))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--oracle", default=DEFAULT_ORACLE)
    parser.add_argument("--xcodebuild", default=os.path.join(ROOT,
                                                             "xcodebuild"))
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--no-plan", action="store_true",
                        help="do not compare the build plan")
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
            if not options.no_plan:
                compare_plan(name, options.oracle, xcodebuild, report)

    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
