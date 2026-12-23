# Phases "info-plist" and "resources": the files of finished products.
#
# A case has several targets and files. The products are compared file by
# file: kind, permissions, contents, and property lists key by key.

import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import unicodedata

from generated import builds, random_plists, random_resources
from generated.project import (Project, new_directory, read, run_apple,
                               write)

COLLECT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       "collect.py")
KINDS = {".c": "sourcecode.c.c", ".h": "sourcecode.c.h", ".txt": "text",
         ".strings": "text.plist.strings", ".plist": "text.plist.xml",
         ".stringsdict": "text.plist.stringsdict", ".json": "text.json",
         ".sh": "text.script.sh", ".html": "text.html",
         ".modulemap": "sourcecode.module-map",
         ".bundle": "wrapper.plug-in", ".framework": "wrapper.framework"}
VARIANTS = {
    "mac": ["-configuration", "Debug", "ARCHS=arm64"],
    "mac-release": ["-configuration", "Release", "ARCHS=arm64"],
    "simulator": ["-configuration", "Debug", "-sdk", "iphonesimulator",
                  "ARCHS=arm64"],
    "ios": ["-configuration", "Release", "-sdk", "iphoneos",
            "CODE_SIGNING_ALLOWED=NO", "DEBUG_INFORMATION_FORMAT=dwarf"]}


def kind_of(path):
    return KINDS.get(os.path.splitext(path)[1], "text")


def write_file(path, content):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if "link" in content:
        os.symlink(content["link"], path)
        return
    with open(path, "wb") as f:
        f.write(bytes.fromhex(content["hex"]) if "hex" in content
                else content["text"].encode())
    os.chmod(path, int(content.get("mode", "644"), 8))


class CaseWriter:
    """Adds the files and targets of a case to a project."""

    def __init__(self, project, directory, name, case):
        self.project = project
        self.directory = directory
        self.name = name
        self.case = case
        self.products = {}
        for path, content in case["files"].items():
            write_file("%s/%s/%s" % (directory, name, path), content)
        for target in case["targets"]:
            self.add_target(target)

    def reference(self, path):
        """path may start with product:, folder: or variant:."""
        if path in self.products:
            return self.products[path]
        kind, _, rest = path.rpartition(":")
        if kind == "folder":
            return self.project.file(self.name + "/" + rest, "folder")
        if kind != "variant":
            return self.project.file(self.name + "/" + path, kind_of(path))
        children = []
        for language in ("en", "de", "Base"):
            file = "%s.lproj/%s" % (language, rest)
            if file in self.case["files"]:
                children.append(self.project.add(
                    "PBXFileReference", self.name + "/" + file,
                    lastKnownFileType=kind_of(rest), name=language,
                    path=self.name + "/" + file, sourceTree="<group>"))
        group = self.project.add("PBXVariantGroup", self.name + "/" + rest,
                                 children=children, name=rest,
                                 sourceTree="<group>")
        if group not in self.project.children:
            self.project.children.append(group)
        return group

    def build_file(self, path, attributes):
        reference = self.reference(path)
        return (reference, {"ATTRIBUTES": attributes}) if attributes \
            else reference

    def add_target(self, target):
        name = self.name + target["name"]
        kind = target["type"]
        function = "main" if kind in ("app", "tool") else "f_" + name
        source = name + ".c"
        write("%s/%s/%s" % (self.directory, self.name, source),
              "int %s(void);\nint %s(void) { return 0; }\n" % (function,
                                                              function))
        phases = []
        add = lambda isa, key, files, **fields: phases.append(
            self.project.phase(isa, name + key, files, **fields))
        if target.get("headers"):
            add("PBXHeadersBuildPhase", "-headers",
                [self.build_file(path, [role] if role else None)
                 for path, role in target["headers"]])
        add("PBXSourcesBuildPhase", "-sources", [self.reference(source)])
        if target.get("frameworks"):
            add("PBXFrameworksBuildPhase", "-frameworks",
                [self.reference(path) for path in target["frameworks"]])
        if target.get("resources"):
            add("PBXResourcesBuildPhase", "-resources",
                [self.reference(path) for path in target["resources"]])
        for number, phase in enumerate(target.get("copies", [])):
            add("PBXCopyFilesBuildPhase", "-copy%d" % number,
                [self.build_file(path, phase.get("attributes"))
                 for path in phase["files"]],
                dstPath=phase["path"], dstSubfolderSpec=str(phase["spec"]))
        settings = {"PRODUCT_NAME": "$(TARGET_NAME)",
                    "PRODUCT_BUNDLE_IDENTIFIER": "org.example." + name}
        for key, value in target["settings"].items():
            settings[key] = value.replace("@@", self.name)
        product_type, product, file_type = builds.TYPES[kind]
        self.products["product:" + target["name"]] = self.project.target(
            name, product_type, product % name, file_type, phases,
            {"Debug": (settings, None), "Release": (settings, None)},
            [self.name + other for other in target.get("dependencies", [])])


def make_batch(directory, cases, variant):
    new_directory(directory)
    project = Project("p")
    for name, case in cases:
        CaseWriter(project, directory, name, case)
    settings = {"SDKROOT": "macosx", "MACOSX_DEPLOYMENT_TARGET": "11.0",
                "IPHONEOS_DEPLOYMENT_TARGET": "15.0",
                "ALWAYS_SEARCH_USER_PATHS": "NO", "ONLY_ACTIVE_ARCH": "NO"}
    project.write(directory, {
        "Debug": (dict(settings, GCC_OPTIMIZATION_LEVEL="0"), None),
        "Release": (settings, None)})
    write(directory + "/args.json", json.dumps(
        ["-project", "p.xcodeproj", "-alltargets"] + VARIANTS[variant] +
        ["-IDEBuildingContinueBuildingAfterErrors=YES", "build"]))
    write(directory + "/cases.json", json.dumps(cases))


def normalize(text):
    """The tree without what the SDK and the version of Xcode decide."""
    # The file system of a Mac can decompose the characters of names.
    tree = json.loads(unicodedata.normalize(
        "NFC", re.sub(r"(?<=\")(macosx|iphoneos|iphonesimulator)\d+\.\d+",
                      r"\1", json.dumps(json.loads(text),
                                        ensure_ascii=False))))
    for path, entry in tree.items():
        if entry[0] == "plist" and isinstance(entry[3], dict):
            if path.endswith("/_CodeSignature/CodeResources"):
                # Apple's codesign lists the main executable of an iOS
                # bundle if its name is not ASCII.
                for key in ("files", "files2"):
                    entry[3][key] = [name for name in entry[3].get(key, [])
                                     if "/" in name or name.isascii()]
            entry[3].pop("BuildMachineOSBuild", None)
            for key in entry[3]:
                if key.startswith("DT"):
                    entry[3][key] = "<%s>" % type(entry[3][key]).__name__
    return tree


def differences_of(apple, ours):
    out = []

    def is_below_missing(path, other):
        parts = path.split("/")
        return any("/".join(parts[:i]) not in other and
                   "/".join(parts[:i]) in (apple if other is ours else ours)
                   for i in range(1, len(parts)))

    for path in sorted(set(apple) | set(ours)):
        a, o = apple.get(path), ours.get(path)
        if a == o:
            continue
        if a is None or o is None:
            if not is_below_missing(path, apple if a is None else ours):
                out.append("%s: only %s %s" % (
                    path, "apple" if a else "ours", json.dumps((a or o)[:3])))
        elif a[0] == o[0] == "plist" and isinstance(a[3], dict) and \
                isinstance(o[3], dict):
            if a[:3] != o[:3]:
                out.append("%s: apple %s | ours %s" % (path, a[:3], o[:3]))
            for key in sorted(set(a[3]) | set(o[3])):
                x, y = (json.dumps(e[3][key], sort_keys=True)
                        if key in e[3] else "none" for e in (a, o))
                if x != y:
                    out.append("%s %s: apple %s | ours %s" % (path, key, x,
                                                              y))
        else:
            out.append("%s: apple %s | ours %s" % (path, a, o))
    return out


# What only Apple's codesign rejects.
STRICT = re.compile(
    r"(?m)^CodeSign .*\(in target '([^']+)'.*\n(?:    .*\n|/.*replacing .*\n)*"
    r"/.*: (?:unsealed contents present in the bundle root|"
    r"code object is not signed at all|"
    r"internal error in Code Signing subsystem)$")


def compare_batch(options, directory):
    """[(name, case, lines)] of the cases that differ."""
    apple = normalize(read(directory + "/apple.tree"))
    failed = builds.failed_targets(read(directory + "/apple.err"))
    strict = set(STRICT.findall(read(directory + "/apple.out")))
    new_directory(directory + "/build")
    args = [a for a in json.loads(read(directory + "/args.json"))
            if a != "-alltargets" and not a.startswith("-IDE")]
    env = dict(os.environ)
    if options.codesign:
        env["PATH"] = options.codesign + os.pathsep + env["PATH"]
    cases = json.loads(read(directory + "/cases.json"))
    codes = {}
    with open(directory + "/ours.out", "wb") as log:
        # One target per run, as a build stops at the first error.
        for name, case in cases:
            for target in case["targets"]:
                target = name + target["name"]
                codes[target] = subprocess.run(
                    [options.xcodebuild, "-target", target] + args, env=env,
                    cwd=directory, stdout=log,
                    stderr=subprocess.STDOUT).returncode
    tree = subprocess.run([sys.executable, COLLECT, directory],
                          stdout=subprocess.PIPE, check=True).stdout.decode()
    write(directory + "/ours.tree", tree)
    shutil.rmtree(directory + "/build")
    ours = normalize(tree)
    out = []
    for name, case in cases:
        lines = []
        # How far a build gets that fails on both sides is not compared.
        broken = [name + target["name"] for target in case["targets"]
                  if name + target["name"] in failed and
                  (codes[name + target["name"]] or
                   name + target["name"] in strict)]
        broken += [name + target["name"] for target in case["targets"]
                   if any(name + other in broken
                          for other in target.get("dependencies", []))]
        for target in case["targets"]:
            target = name + target["name"]
            if (target in failed) != bool(codes[target]) and \
                    target not in broken:
                lines.append("%s fails only for %s" % (
                    target, "apple" if target in failed else "ours"))
        mine = re.compile(r"(^|/|lib)%s[A-Z]" % name)
        skip = re.compile("(%s)(?![A-Za-z0-9])" % "|".join(broken)
                          if broken else "$^")
        lines += differences_of(
            *({path: e for path, e in tree.items()
               if mine.search(path) and not skip.search(path)}
              for tree in (apple, ours)))
        if lines:
            out.append((name, case, lines))
    return out


def run(options):
    generator = random_plists if options.phase == "info-plist" \
        else random_resources
    cases = [("S%d" % seed, generator.random_case(seed)) for seed in
             range(options.first, options.first + options.count)]
    root = "%s/%s-%s-%d" % (options.work, options.phase, options.variant,
                            options.first)
    if options.cases:
        cases = [("C%d" % i, json.loads(line)) for i, line in
                 enumerate(read(options.cases).splitlines())]
        root = "%s/%s-%s" % (options.work, os.path.basename(options.cases),
                             options.variant)
    # Xcode stops a build when it finds a cycle.
    size = options.size or (20 if options.phase == "info-plist" else 3)
    if not options.only_compare:
        new_directory(root)
        for i in range(0, len(cases), size):
            make_batch("%s/%04d" % (root, i), cases[i:i + size],
                       options.variant)
        run_apple(options, root, read(COLLECT))
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        found = sum(pool.map(
            lambda directory: compare_batch(options, root + "/" + directory),
            sorted(os.listdir(root))), [])
    print("%d of %d cases differ" % (len(found), len(cases)))
    for name, case, lines in found[:options.show]:
        print("--- %s %s" % (name, json.dumps(case["targets"])[:600]))
        for line in lines[:60]:
            print("  " + line[:400])
