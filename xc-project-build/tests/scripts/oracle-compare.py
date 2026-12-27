#!/usr/bin/env python3
# Compares the output of xc-project-build with the output of Apple's
# xcodebuild that was measured on a Mac (the "oracle", which is not part of
# the repository):
#
#   ORACLE/projects/<name>/   the test projects, written by hand
#   ORACLE/apple/<name>/      what Apple's xcodebuild printed for them:
#                             list.txt, list.json, settings/*.txt, *.json
#
# Each measured file starts with the command line that produced it
# ("Command line invocation:"), or, for JSON files, the command line is
# derived from the text file of the same name. The script runs
# xc-project-build with the same arguments in the project directory and compares:
#
#   list.txt, list.json   line by line, after the invocation line
#   settings/*            setting by setting; paths of the Mac (the project,
#                         the home directory, the SDK, the hash in the
#                         name of DerivedData) are replaced by placeholders
#                         on both sides
#   apple/_cli/*          the command line cases (<case>.cmd, .rc, .out,
#                         .err): the exit code, the error message, the
#                         invocation and, for -list and -showBuildSettings,
#                         the output. Cases for features that
#                         xc-project-build does not have (-version, -showsdks,
#                         -help) and builds are skipped.
#   build.txt             the build plan: the steps of the -verbose build log
#                         against the steps of -dry-run, see "The build plan"
#                         below
#
# Usage: oracle-compare.py [--oracle DIR] [--xcodebuild PATH] [--verbose]
#                          [--no-plan] [--build [--sdk PATH]] [name...]
#
# The SDK is found through the xcrun of OSXCross in PATH, as by the program
# itself. Exits with 1 if any file differs in a setting that both sides
# have or in a setting that only xc-project-build has; settings that only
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
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DEFAULT_ORACLE = os.path.join(os.path.dirname(os.path.dirname(ROOT)),
                              "_scratch", "xcodebuild", "oracle")
# The home directory on the Mac of the measurements. use_mac_home() replaces
# it, and the paths below it, with the one that the measured file names.
MAC_HOME = "/Users/macuser"
MAC_WORK = MAC_HOME + "/oc-xcodebuild.noindex/"
MAC_PROJECTS = MAC_WORK + "projects/"
# What an SDK that is not installed here decides: its path and version.
SDK_SETTINGS = ("SDKROOT", "LLVM_TARGET_TRIPLE_OS_VERSION")
# The build of the SDK: the SDK of OSXCross can come from another Xcode
# than the one of the measurements. Only whether both have them counts.
SDK_BUILD_SETTINGS = ("SDK_PRODUCT_BUILD_VERSION",
                      "PLATFORM_PRODUCT_BUILD_VERSION")
# The primary group of the user, "staff" on macOS.
HOST_SETTINGS = ("INSTALL_GROUP",)
MAC_DERIVED = MAC_WORK + "dd/"
MAC_XCODE = MAC_WORK + "Xcode.app/Contents/Developer/"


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


def use_mac_home(*texts):
    """Takes the paths of the Mac from the first one that the texts name. The
    logs of an oracle can come from different Macs."""
    global MAC_HOME, MAC_WORK, MAC_PROJECTS, MAC_DERIVED, MAC_XCODE
    home = "/Users/macuser"
    for text in texts:
        match = re.search(r"(/Users/[^/\s]+)/oc-xcodebuild\.noindex/", text)
        if match:
            home = match.group(1)
            break
    MAC_HOME = home
    MAC_WORK = MAC_HOME + "/oc-xcodebuild.noindex/"
    MAC_PROJECTS = MAC_WORK + "projects/"
    MAC_DERIVED = MAC_WORK + "dd/"
    MAC_XCODE = MAC_WORK + "Xcode.app/Contents/Developer/"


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
        # An SDK of another version than Apple's (the iOS 27.3 SDK of
        # OSXCross against Apple's 26.5) gives other names and versions,
        # and other deployment targets where they default to the SDK.
        other_sdk = not missing_sdk and \
            apple.get("SDK_VERSION") != ours.get("SDK_VERSION")
        if other_sdk:
            extra = [key for key in extra if not key.startswith("SDK_DIR_")]
            missing = [key for key in missing
                       if not key.startswith("SDK_DIR_")]
        for key in sorted(set(apple) & set(ours)):
            a = normalize(0, apple[key])
            o = normalize(1, ours[key])
            if (missing_sdk or other_sdk) and (
                    key in SDK_SETTINGS or key.endswith("_DEPLOYMENT_TARGET")
                    or (other_sdk and key.startswith("SDK_"))):
                skipped += 1
            elif a == o or key in SDK_BUILD_SETTINGS + HOST_SETTINGS:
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
                 ", %d skipped (%s)" % (
                     skipped, "SDK not installed" if missing_sdk
                     else "other SDK version") if skipped else ""))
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
    # parts of Xcode that xc-project-build does not have.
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
        use_mac_home(apple)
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
        use_mac_home(read(text_path), read(path))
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
        # The Mac of the oracle has no iOS platform support. For the scheme
        # of an iOS app, Apple's xcodebuild found no destination; for that
        # of an iOS library, it showed the settings for Mac Catalyst
        # (ios-arch-lib), which xc-project-build does not support. Here a
        # platform has a destination if xcrun finds its SDK.
        if "Found no destinations" in read(text_path) or any(
                values.get("EFFECTIVE_PLATFORM_NAME") == "-maccatalyst"
                for values in apple.values()):
            print("%s: skipped (the Mac had no platform for the scheme)"
                  % label)
            continue
        if code != 0 and apple:
            report.failed = True
            print("%s: xc-project-build failed: %s" % (label, err.strip()))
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


# The cases of apple/_cli that xc-project-build does not run: they build, or
# are about -version, -showsdks and -help, or -showdestinations, which lists
# the devices and simulators that Xcode knows.
CLI_SKIPPED = ("configuration-nope", "no-action", "help", "version",
               "version-sdk", "version-sdk-path", "showsdks", "showsdks-json",
               "ios-showdestinations")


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

    # The directories of measure-cli2-mac.sh: two workspaces side by side,
    # a workspace next to a project, and .xcconfig files for -xcconfig.
    copy("workspace", "two-ws")
    if os.path.isdir(os.path.join(root, "two-ws")):
        shutil.copytree(os.path.join(projects, "workspace", "ws.xcworkspace"),
                        os.path.join(root, "two-ws", "ws2.xcworkspace"))
    copy("workspace", "ws-and-proj")
    if os.path.isdir(os.path.join(root, "ws-and-proj")):
        shutil.copytree(os.path.join(projects, "tool", "tool.xcodeproj"),
                        os.path.join(root, "ws-and-proj", "tool.xcodeproj"))
        for name in ("main.c", "version.h"):
            shutil.copy(os.path.join(projects, "tool", name),
                        os.path.join(root, "ws-and-proj", name))
    copy("modifiers", "modifiers")
    xcconfigs = {
        "simple": "S_ONE = 1\nS_TWO = 2\n",
        "inc-only": "#include \"extra-inc.xcconfig\"\n",
        "p-comment": "// comment\nP_ONE = 1\n",
        "p-cond": "P_ONE = 1\nP_SDK[sdk=macosx*] = mac\n",
        "p-hash": "P_ONE = 1\n   # hash line\nP_TWO = 2\n",
        "p-trailing": "P_ONE = 1 // trailing\nP_TWO = 2\n",
        "p-blank": "P_ONE = 1\n\n\nP_TWO = 2\n",
        "p-include": "#include \"extra-inc.xcconfig\"\nP_ONE = 1\n",
    }
    if os.path.isdir(os.path.join(root, "modifiers")):
        for name, text in xcconfigs.items():
            with open(os.path.join(root, "modifiers", name + ".xcconfig"),
                      "w") as f:
                f.write(text)


def cli_normalizer(oracle, root):
    """Replaces the directories of the Mac and of this run by placeholders,
    and the program by its name."""
    projects = os.path.join(oracle, "projects")

    def normalize(text):
        text = text.replace(MAC_PROJECTS, "<PROJECTS>/")
        text = text.replace(projects + "/", "<PROJECTS>/")
        # measure-cli2-mac.sh ran its cases in cli2.
        text = text.replace(MAC_WORK + "cli2", "<CLI>")
        text = text.replace(MAC_WORK + "cli", "<CLI>")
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
    # Directories that make_cli_dirs() does not make are the projects of
    # the same name; cases in others are not compared.
    if not os.path.isdir(os.path.join(root, directory)):
        if not os.path.isdir(os.path.join(projects, directory)):
            print("%s: skipped (no directory %s)" % (label, directory))
            return
        shutil.copytree(os.path.join(projects, directory),
                        os.path.join(root, directory))
    apple_out = read(os.path.join(cli_dir, case + ".out"))
    apple_err = read(os.path.join(cli_dir, case + ".err"))
    use_mac_home(command, apple_out, apple_err)
    rest = rest.replace(MAC_PROJECTS, projects + "/")
    for mac in (MAC_WORK + "cli2", MAC_WORK + "cli"):
        rest = rest.replace(mac, root)
    args = shlex.split(rest)
    out, err, code = run(xcodebuild, args, os.path.join(root, directory))
    apple_code = int(read(os.path.join(cli_dir, case + ".rc")).strip())

    # The Mac of the oracle has no iOS platform support; this host has a
    # destination if xcrun finds the SDK of the scheme.
    if "Found no destinations" in apple_err and \
            "Found no destinations" not in err:
        print("%s: skipped (Apple's xcodebuild found no destination)" % label)
        return

    # -sdk iphoneos shows the canonical name of the SDK, which has no
    # version here if the SDK is not installed.
    if "SDKROOT = iphoneos\n" in out:
        apple_out = re.sub(r"SDKROOT = iphoneos[0-9.]+\n",
                           "SDKROOT = iphoneos\n", apple_out)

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
# -dry-run prints the steps of xc-project-build in the same form. The steps
# are compared by kind and title, the commands argument by argument, after
# the paths of both sides have been replaced by placeholders. Apple's steps
# are run in parallel and in an order that depends on the scheduler; only
# the order listed in ORDERED_KINDS is compared.
#
# Apple's log has steps that xc-project-build does not have on purpose, and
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

# Arguments of Apple's commands that xc-project-build does not pass, with the
# number of arguments after it that belong to it.
SKIPPED_ARGUMENTS = {
    "-ivfsstatcache": (1, "stat cache of the SDK, only for Xcode's Clang"),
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
    # Below <OBJ>, or below <SRC>/build when OBJROOT is the default.
    r"^-[LF](<OBJ>|<SRC>/build)/EagerLinkingTBDs/":
        "the directory of the stubs of GenerateTAPI, which xc-project-build "
        "does not generate",
}

# Arguments that Xcode 27.3 passes and the logs of an older Xcode do not
# have. They are only removed from our command if Apple's lacks them.
ADDED_BY_XCODE_27 = (("-Xlinker", "-no_warn_duplicate_libraries"),
                     ("--strip-disallowed-xattrs",))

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
        """The command that the step runs: the last line indented by four
        spaces before the output of the command, whose diagnostics have
        indented source lines of their own ("  12 | ...")."""
        command = ""
        for line in self.lines:
            if re.match(r"^(\S+:\d+:\d+: |In file included from |ld: |"
                        r"clang: )", line):
                break
            if re.match(r"^    \S", line) and \
                    not re.match(r"^\s*\d+ \|", line):
                command = line.strip()
        return command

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
        # A step usually follows an empty line. The content of a response
        # file that WriteAuxiliaryFile printed has no newline at its end, so
        # the next step can follow it directly; its title names the target.
        if m and m.group(1) not in NOT_STEPS and (
                previous_empty or TARGET_RE.search(line)):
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
    """Replaces the paths of one side by placeholders. args is the
    invocation of Apple's log, whose SYMROOT and OBJROOT are used for
    xc-project-build too."""

    def __init__(self, project, side_is_apple, name, args):
        roots = dict(arg.split("=", 1) for arg in args
                     if arg.startswith(("SYMROOT=", "OBJROOT=")))
        objroot = roots.get("OBJROOT", MAC_DERIVED + name +
                            "/Build/Intermediates.noindex")
        symroot = roots.get("SYMROOT", MAC_DERIVED + name + "/Build/Products")
        if side_is_apple:
            self.pairs = [
                (MAC_PROJECTS + name, "<SRC>"),
                (objroot, "<OBJ>"),
                (symroot, "<SYM>"),
                (MAC_XCODE + "Toolchains/XcodeDefault.xctoolchain/usr/bin",
                 "<BIN>"),
            ]
        else:
            self.pairs = [
                (project, "<SRC>"),
                (objroot, "<OBJ>"),
                (symroot, "<SYM>"),
            ]

    def text(self, value):
        for old, new in self.pairs:
            value = value.replace(old, new)
        # Objects of sources with the same name have the MD5 of the path of
        # the source in their name, which differs between the machines.
        value = re.sub(r"-[0-9a-f]{32}\.(o|d|dia)\b", r"-<MD5>.\1", value)
        # The directory of the overlay of the product headers has
        # PROJECT_GUID in its name, whose input is not known.
        value = re.sub(r"-[0-9a-f]{32}-VFS", "-<GUID>-VFS", value)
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
    toolchain by their path, xc-project-build through
    xcrun."""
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
                # The title escapes the spaces of the path, @<path> in the
                # command does not.
                path = step.title.replace("\\ ", " ")
                responses[normalizer.text(path)] = normalizer.tokens(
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


def step_arch(step):
    """The architecture of a compile or link step, None for the steps of
    all architectures. Its title has "normal <arch>"."""
    m = re.search(r" normal (\S+)", step["title"])
    if step["kind"] in ("CompileC", "Ld", "Libtool") and m:
        return m.group(1)
    return None


def order_violations(side):
    """The steps of a target that come after a step of a later group. The
    compile and link steps of one architecture are not ordered against
    those of another: Apple links x86_64 while it compiles arm64."""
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
        arch = step_arch(step)
        target = step["target"]
        if arch is None:
            later = max([rank for (t, _), rank in last.items()
                         if t == target] + [-1])
        else:
            later = max(last.get((target, arch), -1),
                        last.get((target, None), -1))
        if mine < later:
            problems.append("%s: %s %s comes after a later step" % (
                target, step["kind"], step["title"]))
        last[(target, arch)] = max(last.get((target, arch), -1), mine)
    return problems


def drop_added_arguments(apple, ours):
    """Our command without the arguments of ADDED_BY_XCODE_27 that Apple's
    command does not have."""
    for added in ADDED_BY_XCODE_27:
        if added[-1] in apple:
            continue
        for i in range(len(ours) - len(added) + 1):
            if tuple(ours[i:i + len(added)]) == added:
                ours = ours[:i] + ours[i + len(added):]
                break
    return ours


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
    not those of schemes and of the second build. Logs of builds with
    other SDKs or settings on the command line (build-m3_Sim.txt) are
    compared as plans; --build leaves them out, as they do not start with
    a capital letter."""
    names = []
    for file_name in sorted(os.listdir(apple_dir)):
        if re.match(r"^build(-[A-Za-z0-9_]+)?\.txt$", file_name) and \
                file_name not in ("build-scheme.txt", "build-second.txt"):
            names.append(file_name)
    return names


# Projects whose build plan and build are not compared, with the reason.
# Their settings are.
PLAN_SKIPPED_PROJECTS = {
    "resources": "asset catalogs, .xib and .xcstrings files need actool, "
                 "ibtool and xcstringstool of Xcode, which xc-project-build "
                 "does not run (README)",
}


# Logs whose build plan is not compared, with the reason.
PLAN_SKIPPED_LOGS = {
    ("prefix-header", "build-m3_PchYes.txt"):
        "Xcode precompiles the prefix header (ProcessPCH) into folders "
        "named after a hash of its own; xc-project-build includes the "
        "header as it is",
    ("prefix-header", "build-m3_PchYesNotUsed.txt"):
        "the same as build-m3_PchYes.txt",
    ("framework", "build-m3_Sim.txt"):
        "the deployment target is the version of the simulator SDK: "
        "26.5 on the Mac, that of OSXCross here",
    ("tool", "build-m3_Sim.txt"):
        "the same as framework/build-m3_Sim.txt",
    ("m3-types", "build-m3_Mac.txt"):
        "a .defs file needs mig, which OSXCross does not have",
    ("m3-types", "build-m3_Ios.txt"):
        "the same as build-m3_Mac.txt",
    ("m3-types", "build-m3_Sim.txt"):
        "the same as build-m3_Mac.txt",
}


def compare_plan(name, oracle, xcodebuild, report):
    if name in PLAN_SKIPPED_PROJECTS:
        print("%s/build.txt: skipped, %s" % (name,
                                              PLAN_SKIPPED_PROJECTS[name]))
        return
    apple_dir = os.path.join(oracle, "apple", name)
    for file_name in build_logs(apple_dir):
        if (name, file_name) in PLAN_SKIPPED_LOGS:
            print("%s/%s: skipped, %s" % (
                name, file_name, PLAN_SKIPPED_LOGS[(name, file_name)]))
            continue
        compare_build_log(name, file_name, oracle, xcodebuild, report)


def compare_build_log(name, file_name, oracle, xcodebuild, report):
    apple_dir = os.path.join(oracle, "apple", name)
    project_dir = os.path.join(oracle, "projects", name)
    label = "%s/%s" % (name, file_name)
    apple_text = read(os.path.join(apple_dir, file_name))
    use_mac_home(apple_text)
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
        print("%s: xc-project-build failed: %s" % (label, err.strip()))
        return

    apple = PlanSide(parse_steps(apple_text),
                     PlanNormalizer(project_dir, True, name, args))
    ours = PlanSide(parse_steps(out),
                    PlanNormalizer(project_dir, False, name, args))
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
        o_command = drop_added_arguments(a_command, o["command"])
        problems = []
        if a["directory"] != o["directory"]:
            problems.append("      cd: apple %s, ours %s" % (a["directory"],
                                                            o["directory"]))
        if a_command != o_command:
            problems.extend(diff_commands(a_command, o_command))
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


# ---------------------------------------------------------------------------
# The build (--build)
#
# Builds each project in a temporary directory with the arguments of
# Apple's build.txt, with SYMROOT and OBJROOT moved there, and the other
# configurations of build-<Config>.txt into the same directories, as the
# measurement did. Then it compares with the measurements of the products:
#
#   exit code        that of Apple's build ("exit=N" at the end of the log)
#   build-second.txt a second build without changes runs the steps that
#                    Apple's second build runs, and no others
#   touch            after a source file is touched, the steps that run
#                    again are listed (there is no measurement yet); a
#                    compile step of another source is an error
#   tree.txt         files, directories and symbolic links with their
#                    modes; the size of the files in SIZE_COMPARED
#   otool.txt        per Mach-O file and architecture: platform, minos,
#                    install name, rpaths and the linked libraries; the
#                    SDK version against the SDK of each side
#   plists.txt       the Info.plist files, key by key
#   codesign.txt     what "codesign -dvvv --entitlements -" shows, without
#                    hashes and sizes (with the codesign of CODESIGN)
#   hmaps/*.hex      the header maps (xxd): the count field, the buckets
#                    and the strings, with the project directory replaced
#   resp/*.LinkFileList
#                    the lists of object files of the links, line by line
#
# build-scheme.txt is built into a DerivedData directory and compared with
# tree-scheme.txt in the same way. What is not compared on purpose is
# listed below with the reason.
# ---------------------------------------------------------------------------

# Paths of Apple's trees (regular expressions for the path below the build
# directory) that xc-project-build does not write.
TREE_APPLE_ONLY = [
    (r"/ExplicitPrecompiledModules(/|$)|/SwiftExplicitPrecompiledModules",
     "explicit module builds of Xcode's scheduler"),
    (r"/XCBuildData(/|$)", "the build database of Xcode"),
    (r"/EagerLinkingTBDs(/|$)", "stubs of GenerateTAPI, which needs tapi"),
    (r"\.o\.scan$", "the dependency scan of explicit modules"),
    (r"-common-args\.resp$", "the arguments are on the command line"),
    (r"\.Dependency(Static)?MetadataFileList$",
     "build graph metadata of Xcode's scheduler"),
    (r"\.xcent\.der$", "ProcessProductPackagingDER needs derq of macOS"),
    (r"^\./(CompilationCache|Index|ModuleCache|SDKStatCaches)\.noindex(/|$)",
     "caches and the index of Xcode in DerivedData"),
    (r"^\./(Logs|SourcePackages)(/|$)|^\./info\.plist$",
     "logs and the description of a DerivedData directory"),
]

# Paths that only xc-project-build writes.
TREE_OURS_ONLY = [
    (r"/\.xc-project-build-directory$",
     "the mark of a build directory, an extended attribute with Xcode"),
    (r"/XCBuildData/osxcross-build-state\.txt$",
     "the records of xc-project-build for incremental builds"),
    (r"_lto\.o$", "ld64.lld creates the path of -object_path_lto as a "
     "directory, also without LTO"),
]

# Files whose size is compared: they have no paths of the machine in them.
SIZE_COMPARED = [r"/PkgInfo$", r"\.strings$", r"/module\.modulemap$",
                 r"\.xcent$", r"/Entitlements\.plist$", r"/Script-[^/]*\.sh$"]

# Keys of Info.plist that are not compared.
PLIST_SKIPPED_KEYS = {
    "BuildMachineOSBuild": "the build of macOS on the Mac; this host has none",
}

# Keys of the Info.plist of a dSYM bundle that dsymutil writes. The
# dsymutil of LLVM reads the Info.plist of the product only on macOS
# (CFBundle); elsewhere the identifier comes from the name of the bundle.
PLIST_DSYM_SKIPPED_KEYS = ("CFBundleIdentifier",)

# Keys of Info.plist that come from the SDK. Only their presence is
# compared: the SDK of OSXCross can come from another Xcode (build 25F71
# instead of 25F70), and --sdk can name another version.
PLIST_SDK_KEYS = ("DTPlatformBuild", "DTPlatformVersion", "DTSDKBuild",
                  "DTSDKName")

# The lines of "codesign -dvvv" that are compared.
CODESIGN_FIELDS = ("Identifier", "Format", "Signature", "TeamIdentifier",
                   "Sealed Resources", "Internal requirements count")


def tree_of(root):
    """{path: (type, mode, size, link)} as measure-mac.sh lists it."""
    entries = {}
    for directory, dirs, files in os.walk(root):
        names = dirs + files
        if directory == root:
            names.append("")
        for name in names:
            path = os.path.join(directory, name) if name else directory
            rel = "./" + os.path.relpath(path, root) if name else "."
            rel = rel.replace("/./", "/")
            info = os.lstat(path)
            if stat.S_ISLNK(info.st_mode):
                entries[rel] = ("Symbolic Link", "", 0, os.readlink(path))
            elif stat.S_ISDIR(info.st_mode):
                entries[rel] = ("Directory", stat.filemode(info.st_mode), 0,
                                "")
            else:
                entries[rel] = ("Regular File", stat.filemode(info.st_mode),
                                info.st_size, "")
    return entries


def read_tree(path):
    entries = {}
    for line in read(path).splitlines():
        fields = line.split("|")
        if len(fields) >= 5:
            mode = "" if fields[0] == "Symbolic Link" else fields[2]
            entries[fields[3]] = (fields[0], mode, int(fields[1] or 0),
                                  fields[4])
    return entries


def matches(path, patterns):
    return any(re.search(pattern, path) for pattern, _ in patterns)


def compare_trees(apple, ours):
    """Lines that describe the differences of two trees."""
    lines = []
    # The MD5 of the path of a source in the name of its object, and
    # PROJECT_GUID in the directory of the overlay of the product headers.
    def normalize(path):
        path = re.sub(r"-[0-9a-f]{32}\.(o|d|dia)$", r"-<MD5>.\1", path)
        return re.sub(r"-[0-9a-f]{32}-VFS", "-<GUID>-VFS", path)
    apple = {normalize(p): e for p, e in apple.items()
             if not matches(p, TREE_APPLE_ONLY)}
    ours = {normalize(p): e for p, e in ours.items()
            if not matches(p, TREE_APPLE_ONLY + TREE_OURS_ONLY)}
    for path in sorted(set(apple) - set(ours)):
        lines.append("only Apple's: %s %s" % (apple[path][0], path))
    for path in sorted(set(ours) - set(apple)):
        lines.append("only ours: %s %s" % (ours[path][0], path))
    for path in sorted(set(apple) & set(ours)):
        a = apple[path]
        o = ours[path]
        if a[0] != o[0] or a[1] != o[1] or a[3] != o[3]:
            lines.append("%s: apple %s %s %s, ours %s %s %s"
                         % (path, a[0], a[1], a[3], o[0], o[1], o[3]))
        elif (a[0] == "Regular File"
              and any(re.search(p, path) for p in SIZE_COMPARED)
              and a[2] != o[2]):
            lines.append("%s: size apple %d, ours %d" % (path, a[2], o[2]))
    return lines


def split_sections(text):
    """{path below the build directory: text} of "=== path" sections."""
    sections = {}
    current = None
    for line in text.splitlines():
        if line.startswith("=== "):
            current = line[4:].strip()
            sections[current] = []
        elif current is not None:
            sections[current].append(line)
    return {path: "\n".join(lines) for path, lines in sections.items()}


def parse_macho(text):
    """{arch: {...}} from the output of file, lipo -info, otool -L and
    otool -l of one file, as measure-mac.sh writes it."""
    archs = {}
    arch = None
    command = None
    listing = False
    for line in text.splitlines():
        m = re.search(r"\(architecture (\w+)\):$", line)
        if m:
            arch = m.group(1)
            info = archs.setdefault(arch, {"libraries": set(), "rpaths": [],
                                           "id": None, "build": {}})
            # otool -L lists the libraries; otool -l starts with
            # "Load command".
            listing = True
            continue
        m = re.match(r"^Non-fat file: .* is architecture: (\w+)", line)
        if m:
            arch = m.group(1)
            archs.setdefault(arch, {"libraries": set(), "rpaths": [],
                                    "id": None, "build": {}})
            # otool -L of a file that is not universal follows.
            listing = True
            continue
        if arch is None:
            continue
        info = archs[arch]
        if line.startswith("Load command"):
            listing = False
            continue
        if listing and line.startswith("\t"):
            info["libraries"].add(line.strip().split(" (compatibility")[0])
            continue
        fields = line.split()
        if len(fields) >= 2 and fields[0] == "cmd":
            command = fields[1]
        elif command == "LC_BUILD_VERSION" and len(fields) == 2 and \
                fields[0] in ("platform", "minos", "sdk"):
            info["build"][fields[0]] = fields[1]
        elif command == "LC_VERSION_MIN_MACOSX" and len(fields) == 2 and \
                fields[0] in ("version", "sdk"):
            info["build"]["minos" if fields[0] == "version" else "sdk"] = \
                fields[1]
        elif command == "LC_ID_DYLIB" and fields and fields[0] == "name":
            info["id"] = fields[1]
        elif command == "LC_RPATH" and fields and fields[0] == "path":
            info["rpaths"].append(fields[1])
    return archs


def describe_macho(path):
    """What the otool of OSXCross shows of a file, in the form of
    otool.txt."""
    out = []
    for args in (["lipo", "-info"], ["otool", "-arch", "all", "-L"],
                 ["otool", "-arch", "all", "-l"]):
        result = subprocess.run(["xcrun"] + args + [path],
                                stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        out.append(result.stdout.decode("utf-8", "replace"))
    text = "\n".join(out)
    # A file that is not universal: otool shows no architecture.
    m = re.search(r"Non-fat file: .* is architecture: (\w+)", text)
    if m:
        text = re.sub(r"^(\S+):$", r"\1 (architecture %s):" % m.group(1),
                      text, flags=re.M)
    return text


def compare_macho(apple, ours, our_sdk):
    lines = []
    for arch in sorted(set(apple) | set(ours)):
        if arch not in ours or arch not in apple:
            lines.append("architecture %s: only %s" % (
                arch, "Apple's" if arch in apple else "ours"))
            continue
        a = apple[arch]
        o = ours[arch]
        # The output of Apple's otool -l is cut after 400 lines.
        for key in ("platform", "minos"):
            if key in a["build"] and a["build"].get(key) != \
                    o["build"].get(key):
                lines.append("%s %s: apple %s, ours %s" % (
                    arch, key, a["build"].get(key), o["build"].get(key)))
        if "sdk" in a["build"] and o["build"].get("sdk") != our_sdk:
            lines.append("%s sdk: ours %s, our SDK %s" % (
                arch, o["build"].get("sdk"), our_sdk))
        if a["id"] and a["id"] != o["id"]:
            lines.append("%s install name: apple %s, ours %s" % (
                arch, a["id"], o["id"]))
        if a["rpaths"] and a["rpaths"] != o["rpaths"]:
            lines.append("%s rpaths: apple %s, ours %s" % (
                arch, a["rpaths"], o["rpaths"]))
        if a["libraries"] != o["libraries"]:
            lines.append("%s libraries: only Apple's %s, only ours %s" % (
                arch, sorted(a["libraries"] - o["libraries"]),
                sorted(o["libraries"] - a["libraries"])))
    return lines


def parse_plist_section(text):
    import plistlib
    start = text.find("<?xml")
    if start < 0:
        return None
    try:
        return plistlib.loads(text[start:].encode("utf-8"))
    except Exception:
        return None


def compare_plists(apple, ours, dsym=False):
    lines = []
    for key in sorted(set(apple) | set(ours)):
        if key in PLIST_SKIPPED_KEYS or \
                (dsym and key in PLIST_DSYM_SKIPPED_KEYS):
            continue
        if key not in ours or key not in apple:
            lines.append("%s: only %s" % (key, "Apple's" if key in apple
                                          else "ours"))
        elif apple[key] != ours[key] and key not in PLIST_SDK_KEYS:
            lines.append("%s: apple %r, ours %r" % (key, apple[key],
                                                     ours[key]))
    return lines


def parse_codesign(text, skipped_plist_keys=0):
    """The compared fields of codesign -dvvv and the entitlements."""
    fields = {}
    for line in text.splitlines():
        name, _, value = line.partition("=")
        if name in CODESIGN_FIELDS:
            fields[name] = value
        elif name == "CodeDirectory v":
            m = re.search(r"flags=(\S+)", value)
            fields["CodeDirectory flags"] = m.group(1) if m else ""
        elif name == "Info.plist entries":
            fields[name] = str(int(value) - skipped_plist_keys)
        elif name == "Info.plist":
            fields[name] = value
    # codesign derives the identifier of a file without Info.plist from its
    # LC_UUID, which another linker computes differently.
    if "Identifier" in fields:
        fields["Identifier"] = re.sub(r"-55554944[0-9a-f]{32}$", "-<UUID>",
                                      fields["Identifier"])
    start = text.find("[Dict]")
    fields["entitlements"] = text[start:].strip() if start >= 0 else ""
    return fields


def exit_code(log):
    """The exit code that measure-mac.sh appends to a log."""
    m = re.search(r"^exit=(\d+)$", log, re.M)
    return int(m.group(1)) if m else 0


def build_args(text, dd, our_dd, sdk):
    args = invocation(text)
    if args is None:
        return None
    args = [arg.replace(dd, our_dd) for arg in args]
    if sdk:
        args += ["-sdk", sdk]
    return args


def run_kinds(output):
    """The kinds and titles of the steps that a build ran."""
    return [step for step in parse_steps(output)
            if step.target is not None and step.kind not in SKIPPED_KINDS]


# Builds that cannot be compared as measured because of a tool of OSXCross,
# with the reason. "patch" changes project.pbxproj of the copy that is
# built ((old, new) pairs), "logs" leaves out the logs of configurations
# (build-<Config>.txt), and "ignored" lists regular expressions for the
# lines of the comparison that are expected to differ.
BUILD_WORKAROUNDS = {
    "embed": {
        "reason": "osxcross-codesign does not sign a static framework "
                  "(FwS), Apple's codesign does; FwS is built unsigned",
        "patch": [("\t\t\t\tMACH_O_TYPE = staticlib;\n",
                   "\t\t\t\tMACH_O_TYPE = staticlib;\n"
                   "\t\t\t\tCODE_SIGNING_ALLOWED = NO;\n")],
        "logs": [],
        "ignored": [r"FwS\.framework/Versions/A/_CodeSignature",
                    r"^codesign: Build/Products/Debug/FwS\.framework:"],
    },
    "link-opts": {
        "reason": "the libtool of LLVM rejects -exported_symbols_list and "
                  "-unexported_symbols_list, which Apple's libtool ignores "
                  "for static libraries with a warning",
        "patch": [],
        "logs": ["build-ExportsFile.txt", "build-UnexportsFile.txt"],
        "ignored": [r"[/_](Unexports|Exports)File([/_ ]|$)"],
    },
}


# Projects that OSXCross cannot build as Apple did, with the reason.
BUILD_SKIPPED_PROJECTS = {
    "ios-arch": "ld64.lld links arm64e as arm64, and lipo does not put "
                "both into one file",
}


def sdk_for(apple_log):
    """The SDK of OSXCross for the platform of the SDK that Apple's build
    used: the same version if there is one, else the nearest one. SDKs
    without the headers of Foundation (a macOS SDK of the Command Line
    Tools packaged without them) cannot build the projects in Objective-C
    and are left out. None if xcrun has no SDK of that platform."""
    used = re.findall(r"/SDKs/([A-Za-z]+)([0-9.]+)\.sdk\b", apple_log)
    if not used:
        return None
    platform, version = max(set(used), key=used.count)
    result = subprocess.run(["xcrun", "--sdk", platform.lower(),
                             "--show-sdk-path"], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    if result.returncode != 0:
        return None
    sdks = os.path.dirname(result.stdout.decode().strip())

    def number(text):
        return tuple(int(part) for part in text.split(".") if part)

    found = []
    for entry in os.listdir(sdks):
        m = re.match(r"%s([0-9.]+)\.sdk$" % platform, entry)
        headers = os.path.join(sdks, entry, "System", "Library",
                               "Frameworks", "Foundation.framework",
                               "Headers", "Foundation.h")
        if m and os.path.exists(headers):
            found.append((m.group(1), os.path.join(sdks, entry)))
    if not found:
        return None
    wanted = number(version)
    return min(found, key=lambda item: [
        abs(a - b) for a, b in zip(number(item[0]) + (0, 0),
                                   wanted + (0, 0))][:2])[1]


def compare_build(name, oracle, xcodebuild, report, sdk):
    skipped = dict(PLAN_SKIPPED_PROJECTS, **BUILD_SKIPPED_PROJECTS)
    if name in skipped:
        print("%s/build: skipped, %s" % (name, skipped[name]))
        return
    if name in BUILD_WORKAROUNDS:
        print("%s/build: %s" % (name, BUILD_WORKAROUNDS[name]["reason"]))
    apple_dir = os.path.join(oracle, "apple", name)
    log_path = os.path.join(apple_dir, "build.txt")
    # A workspace was only built with its scheme; tree.txt and the products
    # are those of that build.
    if not os.path.exists(log_path):
        log_path = os.path.join(apple_dir, "build-scheme.txt")
    if not os.path.exists(os.path.join(apple_dir, "tree.txt")) or \
            not os.path.exists(log_path):
        return
    apple_log = read(log_path)
    if missing_sdk(apple_log):
        print("%s/build: skipped, there is no %s SDK" % (
            name, missing_sdk(apple_log)))
        return
    if not sdk:
        sdk = sdk_for(apple_log)
        if sdk:
            print("%s/build: SDK %s" % (name, os.path.basename(sdk)))
    root = tempfile.mkdtemp(prefix="oc-build-")
    try:
        compare_build_in(name, oracle, xcodebuild, report, sdk, root,
                         apple_dir, apple_log, log_path)
    finally:
        shutil.rmtree(root)


def compare_build_in(name, oracle, xcodebuild, report, sdk, root, apple_dir,
                     apple_log, log_path):
    use_mac_home(apple_log)
    project = os.path.join(root, "projects", name)
    shutil.copytree(os.path.join(oracle, "projects", name), project)
    workaround = BUILD_WORKAROUNDS.get(name, {"patch": [], "logs": [],
                                              "ignored": []})
    for old, new in workaround["patch"]:
        pbxproj = os.path.join(project, name + ".xcodeproj", "project.pbxproj")
        with open(pbxproj) as f:
            text = f.read()
        with open(pbxproj, "w") as f:
            f.write(text.replace(old, new))
    mac_dd = MAC_DERIVED + name
    our_dd = os.path.join(root, "dd", name)
    lines = []

    if "-derivedDataPath" in (invocation(apple_log) or []):
        mac_dd += "-scheme"
        our_dd += "-scheme"

    def build(text, label, dd=mac_dd):
        args = build_args(text, dd, dd.replace(mac_dd, our_dd), sdk)
        out, err, code = run(xcodebuild, args, project)
        apple_code = exit_code(text)
        if code != apple_code:
            lines.append("%s: exit code apple %d, ours %d" % (
                label, apple_code, code))
            lines.extend("  " + line for line in
                         (err + out).strip().splitlines()[-15:])
        return out

    build(apple_log, "build")

    # Apple's build of this project fails before it compiles (in
    # ScanDependencies); only the exit codes can be compared.
    if exit_code(apple_log) != 0:
        print("%s/build: %s" % (name, "same exit code" if not lines else
                                "%d differences" % len(lines)))
        if lines:
            report.failed = True
            print("\n".join("    " + line for line in lines))
        return

    for file_name in sorted(os.listdir(apple_dir)):
        m = re.match(r"build-([A-Z]\w*)\.txt$", file_name)
        if m and file_name not in workaround["logs"]:
            build(read(os.path.join(apple_dir, file_name)), file_name)

    # Without a measured second build, Apple's is taken to run nothing.
    second_path = os.path.join(apple_dir, "build-second.txt")
    second = read(second_path) if os.path.exists(second_path) else apple_log
    if second:
        apple_ran = {(s.kind, s.title) for s in run_kinds(second)} \
            if second is not apple_log else set()
        our_ran = set()
        for step in run_kinds(build(second, "build-second.txt")):
            title = step.title.replace(our_dd, mac_dd).replace(
                project, MAC_PROJECTS + name)
            our_ran.add((step.kind, title))
            if (step.kind, title) not in apple_ran:
                lines.append("second build ran: %s %s" % (step.kind,
                                                          step.title))
        for kind, title in sorted(apple_ran - our_ran):
            lines.append("second build did not run: %s %s" % (kind, title))

    lines.extend(compare_trees(read_tree(os.path.join(apple_dir, "tree.txt")),
                               tree_of(our_dd)))
    lines.extend(compare_products(apple_dir, our_dd))
    lines.extend(compare_hmaps(apple_dir, our_dd, MAC_PROJECTS + name,
                               project))
    lines.extend(compare_link_file_lists(apple_dir, mac_dd, our_dd,
                                         MAC_PROJECTS + name, project))
    lines.extend(compare_touch(apple_log, project, mac_dd, our_dd, sdk,
                               xcodebuild))

    scheme_path = os.path.join(apple_dir, "build-scheme.txt")
    tree_path = os.path.join(apple_dir, "tree-scheme.txt")
    # The Mac of the oracle has no destination for a scheme of a platform
    # that is not installed there, and builds nothing.
    if os.path.exists(scheme_path) and \
            "Found no destinations" in read(scheme_path):
        print("%s/build-scheme.txt: skipped, Apple's xcodebuild found no "
              "destination" % name)
    elif os.path.exists(scheme_path) and os.path.exists(tree_path) and \
            scheme_path != log_path:
        build(read(scheme_path), "build-scheme.txt", mac_dd + "-scheme")
        lines.extend("scheme: " + line for line in compare_trees(
            read_tree(tree_path), tree_of(our_dd + "-scheme")))

    lines = [line for line in lines
             if not any(re.search(pattern, line)
                        for pattern in workaround["ignored"])]
    print("%s/build: %s" % (name, "same" if not lines else
                            "%d differences" % len(lines)))
    if lines:
        report.failed = True
        print("\n".join("    " + line for line in lines))


def compare_products(apple_dir, our_dd):
    lines = []
    our_sdk = None
    otool = split_sections(read(os.path.join(apple_dir, "otool.txt"))) \
        if os.path.exists(os.path.join(apple_dir, "otool.txt")) else {}
    for path, text in sorted(otool.items()):
        ours_path = os.path.join(our_dd, path)
        if not os.path.exists(ours_path):
            lines.append("otool: %s: only Apple's" % path)
            continue
        if " ar archive" in text or "current ar archive" in text:
            continue
        ours = describe_macho(ours_path)
        if our_sdk is None:
            our_sdk = sdk_of(ours)
        lines.extend("otool: %s: %s" % (path, line) for line in
                     compare_macho(parse_macho(text), parse_macho(ours),
                                   our_sdk))

    skipped_keys = {}
    plists = split_sections(read(os.path.join(apple_dir, "plists.txt"))) \
        if os.path.exists(os.path.join(apple_dir, "plists.txt")) else {}
    for path, text in sorted(plists.items()):
        import plistlib
        apple = parse_plist_section(text)
        ours_path = os.path.join(our_dd, path)
        if apple is None:
            continue
        if not os.path.exists(ours_path):
            lines.append("plist: %s: only Apple's" % path)
            continue
        with open(ours_path, "rb") as f:
            ours = plistlib.load(f)
        skipped_keys[path] = sum(1 for key in PLIST_SKIPPED_KEYS
                                 if key in apple and key not in ours)
        lines.extend("plist: %s: %s" % (path, line)
                     for line in compare_plists(apple, ours,
                                                ".dSYM/" in path))

    codesign = os.environ.get("CODESIGN", "codesign")
    signs = split_sections(read(os.path.join(apple_dir, "codesign.txt"))) \
        if os.path.exists(os.path.join(apple_dir, "codesign.txt")) else {}
    for path, text in sorted(signs.items()):
        ours_path = os.path.join(our_dd, path)
        if not os.path.exists(ours_path):
            lines.append("codesign: %s: only Apple's" % path)
            continue
        result = subprocess.run([codesign, "-dvvv", "--entitlements", "-",
                                 ours_path], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        # Info.plist entries counts the keys that are not compared. A tool
        # has its Info.plist in the binary (CREATE_INFOPLIST_SECTION_IN_
        # BINARY), which plists.txt does not list; Apple's has these keys
        # there as well.
        info = [k for k in skipped_keys
                if k.startswith(path + "/") and k.endswith("Info.plist")]
        apple = parse_codesign(text, skipped_keys[info[0]] if info
                               else len(PLIST_SKIPPED_KEYS))
        ours = parse_codesign(result.stdout.decode("utf-8", "replace"))
        for key in sorted(set(apple) | set(ours)):
            a = apple.get(key, "-").replace(MAC_DERIVED, "<DD>/")
            o = ours.get(key, "-").replace(os.path.dirname(our_dd) + "/",
                                           "<DD>/")
            if a != o:
                lines.append("codesign: %s: %s: apple %r, ours %r" % (
                    path, key, a, o))
    return lines


def compare_link_file_lists(apple_dir, mac_dd, our_dd, mac_project,
                            project):
    """The LinkFileList files of resp/, named after their path below the
    DerivedData directory with "/" replaced by "_", line by line."""
    resp = os.path.join(apple_dir, "resp")
    if not os.path.isdir(resp):
        return []
    ours = {}
    for directory, _, files in os.walk(our_dd):
        for file_name in files:
            if file_name.endswith(".LinkFileList"):
                path = os.path.join(directory, file_name)
                ours[os.path.relpath(path, our_dd).replace("/", "_")] = path

    def normalize(text, dd, source):
        text = text.replace(dd, "<DD>").replace(source, "<SRC>")
        return re.sub(r"-[0-9a-f]{32}\.o\b", "-<MD5>.o", text).splitlines()

    lines = []
    for file_name in sorted(os.listdir(resp)):
        if not file_name.endswith(".LinkFileList"):
            continue
        if file_name not in ours:
            lines.append("LinkFileList: %s: only Apple's" % file_name)
            continue
        apple = normalize(read(os.path.join(resp, file_name)), mac_dd,
                          mac_project)
        mine = normalize(read(ours[file_name]), our_dd, project)
        if apple != mine:
            lines.append("LinkFileList: %s: apple %s, ours %s" % (
                file_name, apple, mine))
    return lines


def parse_hmap(data, project):
    """The count field, the keys, prefixes and suffixes of the buckets, and
    the strings of a header map, with the project directory replaced."""
    import struct
    strings_offset, count, buckets = struct.unpack_from("<III", data, 8)

    def string(offset):
        start = strings_offset + offset
        return data[start:data.index(b"\0", start)].decode(
            "utf-8", "replace").replace(project, "<SRC>")

    table = []
    for i in range(buckets):
        key, prefix, suffix = struct.unpack_from("<III", data, 24 + 12 * i)
        table.append((string(key), string(prefix), string(suffix))
                     if key else None)
    strings = data[strings_offset:].decode("utf-8", "replace").replace(
        project, "<SRC>").split("\0")
    return count, table, strings


def unhex(text):
    """The bytes of an xxd dump."""
    out = bytearray()
    for line in text.splitlines():
        m = re.match(r"^[0-9a-f]+: ((?:[0-9a-f]{2,4} ?)+)", line)
        if m:
            out += bytes.fromhex(m.group(1).replace(" ", ""))
    return bytes(out)


def compare_hmaps(apple_dir, our_dd, mac_project, our_project):
    """The header maps of hmaps/, named after their path below the build
    directory with "/" replaced by "_"."""
    hmap_dir = os.path.join(apple_dir, "hmaps")
    if not os.path.isdir(hmap_dir):
        return []
    ours = {}
    for directory, _, files in os.walk(our_dd):
        for name in files:
            if name.endswith(".hmap"):
                path = os.path.join(directory, name)
                ours[os.path.relpath(path, our_dd).replace("/", "_")] = path
    lines = []
    for name in sorted(os.listdir(hmap_dir)):
        if not name.endswith(".hmap.hex"):
            continue
        if name[:-4] not in ours:
            lines.append("hmap: %s: only Apple's" % name[:-4])
            continue
        apple = parse_hmap(unhex(read(os.path.join(hmap_dir, name))),
                           mac_project)
        with open(ours[name[:-4]], "rb") as f:
            mine = parse_hmap(f.read(), our_project)
        for label, a, o in (("count", apple[0], mine[0]),
                            ("buckets", apple[1], mine[1]),
                            ("strings", apple[2], mine[2])):
            if a != o:
                lines.append("hmap: %s: %s differ" % (name[:-4], label))
    return lines


def sdk_of(otool_text):
    m = re.search(r"^\s+sdk (\S+)$", otool_text, re.M)
    return m.group(1) if m else None


def compare_touch(apple_log, project, mac_dd, our_dd, sdk, xcodebuild):
    """Touches the first compiled source and lists what runs again."""
    sources = [step.title.split(" ")[1] for step in parse_steps(apple_log)
               if step.kind == "CompileC" and step.target]
    if not sources:
        return []
    source = sources[0].replace(MAC_PROJECTS.rstrip("/"),
                                os.path.dirname(project))
    # Only the copy of the project: a path of the log that was not replaced
    # can name a file of this host.
    copies = os.path.dirname(project) + os.sep
    if not os.path.normpath(source).startswith(copies) or \
            not os.path.exists(source):
        return []
    later = os.stat(source).st_mtime + 100
    os.utime(source, (later, later))
    out, err, code = run(xcodebuild, build_args(apple_log, mac_dd, our_dd,
                                                sdk), project)
    kinds = [step.kind for step in run_kinds(out)]
    print("    touch %s: %s" % (os.path.basename(source), ",".join(kinds)))
    lines = []
    for step in run_kinds(out):
        if step.kind == "CompileC" and step.title.split(" ")[1] != source:
            lines.append("touch: compiled another source: %s" % step.title)
    if code != 0:
        lines.append("touch: exit code %d" % code)
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--oracle", default=DEFAULT_ORACLE)
    # The program under test. The default is its link xcodebuild, so that the
    # invocation line compares with Apple's.
    parser.add_argument("--xcodebuild", default=os.path.join(ROOT,
                                                             "xcodebuild"))
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--no-plan", action="store_true",
                        help="do not compare the build plan")
    parser.add_argument("--build", action="store_true",
                        help="build the projects and compare the products")
    parser.add_argument("--sdk", help="the SDK for --build (-sdk)")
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
            if options.build:
                compare_build(name, options.oracle, xcodebuild, report,
                              options.sdk)

    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
