# Phase "settings": the expansion and precedence of build settings.
#
# A case has settings at each level. '@' in it stands for the prefix of the
# case, so that many cases fit into one project.

import copy
import json
import os
import random
import re

from generated.project import (Project, new_directory, read, run_apple,
                               run_ours, write)

LEVELS = ("project_xcconfig", "project", "target_xcconfig", "target",
          "extra", "cli")
WORDS = ["a", "b c", "Hello World", "x/y/z.tar.gz", "/abs/./p/../q//", "a.b.c",
         "Foo-Bar_9", "..", "../up/x", "/", "a/", "ä1", "é/ü.ö", "1st", "-x",
         "a  b", " lead", "trail ", ".hidden", "dir.d/file", "A,B", "x=y",
         "YES", "NO", "a:b", "(p)", "{q}", "[r]", "~/t", "a;b", "#h", "%d",
         "it's", '"dq"', '"d q" e', "'s q' f", "back\\slash", "e\\ f", "&|<>",
         "日本", "@", "*", "?", "!", "a/b/", "//c", "a.", "x.y/", "./a", "-"]
MODIFIERS = ["lower", "upper", "dir", "file", "base", "suffix",
             "standardizepath", "default=", "default=x y", "default=$(@B)",
             "default=a/b.c", "rfc1034identifier", "c99extidentifier",
             "identifier", "quote", "relativeto=/a/b", "relativeto=$(@C)",
             "nonsense", "", "upper ", "Upper", "default", "dir=/n",
             "file=f.g", "base=n", "suffix=.z", "isEmpty", "not",
             "bundle", "path"]
CONDITIONS = ["sdk=macosx*", "sdk=*", "sdk=macosx", "sdk=iphoneos*",
              "sdk=macosx26.5", "config=Debug", "config=Release",
              "config=*", "config=D*", "config=*e*", "arch=*", "arch=x86_64",
              "arch=arm64", "arch=undefined_arch", "variant=normal",
              "variant=*", "config=debug", "sdk=MacOSX*", "config=[DR]*",
              "config=De?ug", "sdk=iphone*", "sdk=*os*", "config=",
              "platform=macosx", "sdk=driverkit*", "config=Debug*"]
NAMES = ["@A", "@B", "@C", "@D", "@E"]


def random_reference(r, depth):
    name = r.choice(NAMES + ["@N", "inherited", "inherited",
                             "CONFIGURATION", "TARGET_NAME"])
    if depth and r.random() < 0.08:
        name = "@$(%s)" % r.choice(["@X", "@Y"])  # makes @A or @B
    if depth and r.random() < 0.04:
        name = r.choice(["", " @A", "@A ", "@A.b", "@A-b", "1@A", "@A/x",
                         "a b", "$(@X)"])
    for _ in range(r.choice([0, 0, 0, 1, 1, 2, 3])):
        name += ":" + r.choice(MODIFIERS)
    form = r.random()
    if form < 0.75:
        return "$(" + name + ")"
    if form < 0.9:
        return "${" + name + "}"
    return "$" + name


def random_value(r):
    out = ""
    for _ in range(r.choice([1, 1, 1, 2, 2, 3, 4])):
        kind = r.random()
        if kind < 0.5:
            out += r.choice(WORDS)
        elif kind < 0.94:
            out += random_reference(r, 1)
        else:
            out += r.choice(["$", "$$", "$(", "${", "$()", "${}", "$ ", "$1",
                             "$-", "$$(@A)", "$(@A", "$(@A}", ")", "}",
                             "$(@A:", "$(@A:default=()", "$(@A:default=$(@B)",
                             "$[@A]", "$[@B:upper]", "$[@A"])
        if r.random() < 0.5:
            out += r.choice([" ", " ", "/", ".", "  ", "\t"])
    return out


def random_key(r):
    key = r.choice(NAMES)
    if r.random() < 0.3:
        # Xcode's result for two conditions on the same parameter is odd.
        used = set()
        for _ in range(r.choice([1, 1, 1, 2, 2, 3])):
            condition = r.choice(CONDITIONS)
            parameter = condition.split("=")[0]
            if parameter not in used:
                used.add(parameter)
                key += "[%s]" % condition
        if r.random() < 0.05:
            key = r.choice([key.replace("][", ","), key.replace("[", " ["),
                            key.replace("=", " = "), key + "x",
                            key.replace("]", "")])
    return key


def random_line(r):
    kind = r.random()
    if kind < 0.93:
        value = random_value(r)
        line = random_key(r) + r.choice([" = ", "=", " =", "= ", "\t=\t"]) + \
            value
        line += r.choice([""] * 12 + [";", " ;", "; // c", " // c", "//c",
                                      " ", ";;", " \\", "\\", "\r",
                                      " /* c */", "; x"])
        return r.choice(["", "", "", " ", "\t"]) + line
    return r.choice(["", "// c", "# x", "@A", "@A =", "=", "= x", "@A += b",
                     "@A == b", "@A b = c", "@A[] = x", "@A[sdk] = x",
                     "@A[sdk=*]", "@A[sdk=*]] = x", "@A-b = x", "/* @A = x */",
                     ";", "@A = b = c", "@A[sdk=*][ = x", "[sdk=*] = x"])


def settings_case(seed):
    r = random.Random("settings-%d" % seed)
    case = {level: [] for level in LEVELS}
    case["extra"] = []
    if r.random() < 0.7:
        case["project_xcconfig"].append("@X = " + r.choice("AB"))
        case["project_xcconfig"].append("@Y = " + r.choice("CDN"))
    weights = {"project_xcconfig": 3, "project": 2, "target_xcconfig": 2,
               "target": 2, "extra": 1, "cli": 1}
    for level in LEVELS:
        for _ in range(r.randint(0, weights[level])):
            if level in ("project_xcconfig", "target_xcconfig", "extra"):
                case[level].append(random_line(r))
            elif level == "cli":
                case[level].append([random_key(r), random_value(r)])
            elif r.random() < 0.25:
                case[level].append([random_key(r), [
                    random_value(r) for _ in range(r.randint(0, 4))]])
            else:
                case[level].append([random_key(r), random_value(r)])
    return case


def with_prefix(value, prefix):
    if isinstance(value, list):
        return [with_prefix(item, prefix) for item in value]
    return re.sub(r"@(?=[A-Za-z$])", lambda m: prefix, value)


def settings_batch(directory, cases, variant):
    """Writes one project with all cases; returns the arguments."""
    merged = {level: [] for level in LEVELS}
    for name, case in cases:
        for level in LEVELS:
            merged[level] += with_prefix(case[level], name + "_")
            if "xcconfig" in level or level == "extra":
                merged[level] += ["", ""]
    project = Project("p")
    write(directory + "/main.c", "int main(void) { return 0; }\n")
    for name in ("project_xcconfig", "target_xcconfig", "extra"):
        write("%s/%s.xcconfig" % (directory, name.split("_")[0]),
              "\n".join(merged[name]) + "\n")
    kind = "text.xcconfig"
    base = {"SDKROOT": "macosx", "MACOSX_DEPLOYMENT_TARGET": "11.0"}

    # A setting can occur only once in each level of a project file.
    def settings(level, start):
        out = dict(start)
        out.update((key, value) for key, value in merged[level])
        return out

    configs = {name: (settings("project", base),
                      project.file("project.xcconfig", kind))
               for name in ("Debug", "Release")}
    source = project.phase("PBXSourcesBuildPhase", "sources",
                           [project.file("main.c", "sourcecode.c.c")])
    target = {name: (settings("target", {"PRODUCT_NAME": "$(TARGET_NAME)"}),
                     project.file("target.xcconfig", kind))
              for name in ("Debug", "Release")}
    project.target("tool", "com.apple.product-type.tool", "tool",
                   "compiled.mach-o.executable", [source], target)
    project.write(directory, configs)
    args = ["-project", "p.xcodeproj", "-target", "tool",
            "-xcconfig", "extra.xcconfig"] + variant
    args += [key + "=" + value for key, value in merged["cli"]]
    return args + ["-showBuildSettings", "-json"]


VARIANTS = [["-configuration", "Debug"],
                     ["-configuration", "Release"],
                     ["-configuration", "Debug", "-sdk", "iphoneos"],
                     ["-configuration", "Debug", "-arch", "arm64"]]


def settings_result(output, name):
    """The settings of a case, without its prefix."""
    try:
        entry = json.loads(output[output.index("["):])[0]
    except (ValueError, IndexError):
        return {"error": output[-3000:]}
    if "error" in entry:
        return {"error": entry["error"]}
    settings = entry["buildSettings"]
    prefix = name + "_"
    # xc-project-build changes the case of ASCII letters only.
    fold = str.maketrans("ÄÖÜÉ", "äöüé")
    return {key[len(prefix):]: value.replace(prefix, "@").translate(fold)
            for key, value in settings.items() if key.startswith(prefix)}


def make_batch(directory, cases, variant):
    new_directory(directory)
    args = settings_batch(directory, cases, variant)
    write(directory + "/args.json", json.dumps(args))
    write(directory + "/cases.json", json.dumps(cases, ensure_ascii=False))


def compare_batch(options, directory):
    """[(name, case, apple, ours)] of the cases that differ."""
    apple = read(directory + "/apple.out")
    if read(directory + "/apple.rc") != "0":
        apple += read(directory + "/apple.err")
    ours, err, _ = run_ours(
        options, directory, json.loads(read(directory + "/args.json")))
    out = []
    for name, case in json.loads(read(directory + "/cases.json")):
        a = settings_result(apple, name)
        o = settings_result(ours or err, name)
        if a != o:
            out.append((name, case, a, o))
    return out


def print_case(case):
    for level in LEVELS:
        for line in case[level]:
            print("    %-16s %s" % (level, json.dumps(line,
                                                      ensure_ascii=False)))


def print_difference(name, case, apple, ours):
    print("--- " + name)
    print_case(case)
    for key in sorted(set(apple) | set(ours)):
        if apple.get(key) != ours.get(key):
            print("  %s\n    apple: %s\n    ours:  %s" % (
                key, json.dumps(apple.get(key), ensure_ascii=False),
                json.dumps(ours.get(key), ensure_ascii=False)))


def smaller(case):
    """The cases with one line, or a part of one value, less."""
    for level in LEVELS:
        for i in range(len(case[level])):
            new = copy.deepcopy(case)
            del new[level][i]
            yield new
    for level in LEVELS:
        for i, entry in enumerate(case[level]):
            line = isinstance(entry, str)
            value = entry if line else entry[1]
            if isinstance(value, list):
                variants = [value[:j] + value[j + 1:]
                            for j in range(len(value))]
                variants += value
            else:
                start = value.find("=") + 1 if line else 0
                tokens = re.findall(r"\$?[({]|[A-Za-z0-9_@.]+|:|\s+|.",
                                    value[start:], re.S)
                variants = []
                for size in (8, 4, 2, 1):
                    for j in range(0, len(tokens), size):
                        variants.append(value[:start] + "".join(
                            tokens[:j] + tokens[j + size:]))
            for variant in variants:
                new = copy.deepcopy(case)
                if line:
                    new[level][i] = variant
                else:
                    new[level][i][1] = variant
                yield new


def reduce_cases(options, found, variant, work):
    """Shrinks all cases at the same time, one round per batch."""
    current = {name: (case, a, o) for name, case, a, o in found}
    active = set(current)
    size = options.size or 100
    for _ in range(options.rounds):
        candidates = []
        origin = {}
        for name in sorted(active):
            seen = set()
            for case in smaller(current[name][0]):
                text = json.dumps(case)
                if text in seen:
                    continue
                seen.add(text)
                new = "R%d" % len(candidates)
                candidates.append((new, case))
                origin[new] = name
        if not candidates:
            break
        root = work + "/reduce"
        new_directory(root)
        for i in range(0, len(candidates), size):
            make_batch("%s/%04d" % (root, i), candidates[i:i + size],
                       variant)
        run_apple(options, root)
        done = set()
        for directory in sorted(os.listdir(root)):
            for new, case, a, o in compare_batch(options,
                                                 root + "/" + directory):
                name = origin[new]
                if name not in done and "error" not in a:
                    done.add(name)
                    current[name] = (case, a, o)
        active = done
    return [(name,) + current[name] for name in sorted(current)]


def run(options):
    root = "%s/settings-%d" % (options.work, options.first)
    size = options.size or 100
    variants = {}
    for number, i in enumerate(range(0, options.count, size)):
        name = "%04d" % number
        variants[name] = VARIANTS[(options.first // size + number) % 4]
        if not options.only_compare:
            seeds = range(options.first + i,
                          options.first + min(i + size, options.count))
            make_batch(root + "/" + name,
                       [("S%d" % seed, settings_case(seed))
                        for seed in seeds], variants[name])
    if not options.only_compare:
        run_apple(options, root)
    total = 0
    groups = {}
    for directory in sorted(os.listdir(root)):
        found = compare_batch(options, root + "/" + directory)
        total += len(found)
        groups.setdefault(json.dumps(variants[directory]), []).extend(found)
    print("%d of %d cases differ" % (total, options.count))
    for variant, found in groups.items():
        print("== " + variant)
        if options.reduce:
            found = reduce_cases(options, found[:options.reduce],
                                 json.loads(variant), options.work)
        for entry in found[:options.show]:
            print_difference(*entry)
