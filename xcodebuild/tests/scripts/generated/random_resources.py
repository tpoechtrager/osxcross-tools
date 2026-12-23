# Random resources, copy phases, headers and embedded products.

import plistlib
import random

NAMES = ["a", "b c", "x-y", "\u00fc", "data.v2", "README", "it's", "p+q",
         "D$x", ".hid", "Info", "z@2x"]
MODES = ["644", "644", "644", "755", "600", "444", "664"]
STRINGS = [
    '"a" = "b";\n', "", "// only a comment\n", '{ "x" = "y"; }\n',
    '/* c */\n"k 1" = "v\\n\\U00e4\\"q\\"";\nplain = value;\n'
    '"\u00e4" = "\u65e5";\n',
    '"dup" = "1";\n"dup" = "2";\n', '"key";\n']
FOLDER_FILES = [
    "f.txt", "sub/g.txt", "sub/deep/h.sh", ".hidden", "sub/.DS_Store",
    ".DS_Store", ".git/x", "CVS/y", ".svn/z", "x.strings", "i.plist",
    "sub/.gitignore", "Headers/h.h", "PrivateHeaders/p.h",
    "Modules/module.modulemap", "a~", "u\u00e4.txt"]
# The values of dstSubfolderSpec.
PRODUCTS, WRAPPER, EXECUTABLES, RESOURCES = 16, 1, 6, 7
FRAMEWORKS, SHARED_FRAMEWORKS, SHARED_SUPPORT, PLUG_INS, JAVA = \
    10, 11, 12, 13, 15
FOLDERS = {
    "app": [WRAPPER, EXECUTABLES, RESOURCES, FRAMEWORKS, SHARED_FRAMEWORKS,
            SHARED_SUPPORT, PLUG_INS, JAVA, PRODUCTS],
    "bundle": [WRAPPER, EXECUTABLES, RESOURCES, FRAMEWORKS, SHARED_SUPPORT,
               PLUG_INS, PRODUCTS],
    "framework": [WRAPPER, EXECUTABLES, RESOURCES, FRAMEWORKS,
                  SHARED_SUPPORT, PLUG_INS, PRODUCTS],
    "tool": [PRODUCTS, WRAPPER, EXECUTABLES, RESOURCES, FRAMEWORKS],
    "dynamic": [PRODUCTS]}
SETTINGS = {
    "STRINGS_FILE_OUTPUT_ENCODING": ["UTF-8", "UTF-16", "binary",
                                     "UTF-16BE", "UTF-16LE"],
    "PLIST_FILE_OUTPUT_FORMAT": ["XML", "binary", "same-as-input"],
    "APPLY_RULES_IN_COPY_FILES": ["YES"], "COPY_PHASE_STRIP": ["YES"],
    "UNLOCALIZED_RESOURCES_FOLDER_PATH": ["$(CONTENTS_FOLDER_PATH)/Res"],
    "REMOVE_CVS_FROM_RESOURCES": ["NO"], "REMOVE_SVN_FROM_RESOURCES": ["NO"],
    "REMOVE_GIT_FROM_RESOURCES": ["NO"], "REMOVE_HG_FROM_RESOURCES": ["NO"],
    "PUBLIC_HEADERS_FOLDER_PATH": ["$(CONTENTS_FOLDER_PATH)/Inc"],
    "PRIVATE_HEADERS_FOLDER_PATH": ["Priv"], "FRAMEWORK_VERSION": ["B"],
    "GENERATE_PKGINFO_FILE": ["YES", "NO"], "DEFINES_MODULE": ["YES"],
    "PRODUCT_NAME": ["$(TARGET_NAME) p"], "WRAPPER_EXTENSION": ["xx"],
    "SHALLOW_BUNDLE": ["YES"], "INSTALL_MODE_FLAG": ["go-w"],
    "EXCLUDED_SOURCE_FILE_NAMES": ["*.json", "*.txt *.strings"],
    "INCLUDED_SOURCE_FILE_NAMES": ["*.txt"], "CODE_SIGNING_ALLOWED": ["NO"]}


def with_mode(r, data):
    return {"hex": data.hex(), "mode": r.choice(MODES)}


def text_file(r):
    return with_mode(r, bytes(r.randrange(32, 127)
                              for _ in range(r.randrange(40))))


def strings_file(r):
    text = r.choice(STRINGS)
    return with_mode(r, r.choice([
        b"\xff\xfe" + text.encode("utf-16-le"),
        b"\xfe\xff" + text.encode("utf-16-be"),
        plistlib.dumps({"k": "v", "u": "\u00fc"}),
        plistlib.dumps({"k": "v"}, fmt=plistlib.FMT_BINARY),
        b"\xef\xbb\xbf" + text.encode(),
        text.encode(), text.encode(), text.encode()]))


def plist_file(r):
    value = {"k": "$(PRODUCT_NAME)", "n": 3, "a": [1, "x", True],
             "d": {"r": 1.5}}
    return with_mode(r, r.choice([
        b"{ a = b; c = (1, 2); }\n", b"<!-- c -->" + plistlib.dumps(value),
        plistlib.dumps(value), plistlib.dumps(value),
        plistlib.dumps(value, fmt=plistlib.FMT_BINARY)]))


def random_file(r, name):
    if name.endswith(".strings"):
        return strings_file(r)
    if name.endswith((".plist", ".stringsdict")):
        return plist_file(r)
    return text_file(r)


def add_folder(r, files, folder):
    names = r.sample(FOLDER_FILES, r.randrange(1, 7))
    for name in names:
        files[folder + "/" + name] = random_file(r, name)
    if r.random() < .4:
        files[folder + "/link"] = {
            "link": r.choice([names[0], "missing", "..", "/etc/hosts"])}


def add_resource(r, files, target):
    """Adds a file and returns the reference to it."""
    kind = r.random()
    name = "%s%d-%s" % (target, len(files), r.choice(NAMES))
    if kind < .55:
        name += r.choice([".strings", ".plist", ".stringsdict", ".txt",
                          ".json", ".html", ".dat", "", ".h", ".md", ".sh"])
        files[name] = random_file(r, name)
        return name
    if kind < .75:
        name += r.choice([".strings", ".txt", ".plist", ".stringsdict"])
        for language in r.sample(["en", "de", "Base"], r.randrange(1, 4)):
            files["%s.lproj/%s" % (language, name)] = random_file(r, name)
        return "variant:" + name
    if kind < .95:
        name += r.choice(["", ".bundle", ".folder"])
        add_folder(r, files, name)
        return "folder:" + name
    files[name + ".txt"] = text_file(r)
    files[name + "-link"] = {"link": name + ".txt"}
    return name + "-link"


def random_target(r, files, kind, name):
    settings = {"GENERATE_INFOPLIST_FILE": "YES"}
    for key, values in SETTINGS.items():
        if r.random() < .05:
            settings[key] = r.choice(values)
    target = {"type": kind, "name": name, "settings": settings,
              "copies": []}
    if kind in ("framework", "bundle", "app"):
        target["resources"] = [add_resource(r, files, name)
                               for _ in range(r.randrange(5))]
    if kind in ("framework", "dynamic", "app") and r.random() < .6:
        target["headers"] = []
        for _ in range(r.randrange(1, 4)):
            header = "%s%d%s" % (name, len(files), r.choice(
                [".h", ".h", ".hpp", ".modulemap", ".txt"]))
            files[header] = text_file(r)
            target["headers"].append([header, r.choice(
                ["Public", "Public", "Private", None, "Project"])])
    for _ in range(r.choice([0, 0, 1, 2])):
        phase = {"spec": r.choice(FOLDERS[kind]),
                 "path": r.choice(["", "", "sub", "a/b", "x y",
                                   "$(TARGET_NAME)", "Sub/"]),
                 "files": [add_resource(r, files, name)
                           for _ in range(r.randrange(1, 4))]}
        if r.random() < .3:
            phase["attributes"] = r.sample(
                ["CodeSignOnCopy", "RemoveHeadersOnCopy"], r.randrange(1, 3))
        target["copies"].append(phase)
    return target


def random_case(seed):
    r = random.Random("resources-%d" % seed)
    files = {}
    targets = [random_target(r, files, kind, name) for kind, name in (
        ("framework", "Fw"), ("dynamic", "Dy"), ("bundle", "Bu"),
        ("tool", "Tl"), ("app", "App"))]
    # Most random bundles cannot be signed, and the first error hides others.
    if r.random() < .7:
        for target in targets:
            target["settings"]["CODE_SIGNING_ALLOWED"] = "NO"
    app = targets[-1]
    app["dependencies"] = []
    for name, folder in (("Fw", FRAMEWORKS), ("Dy", FRAMEWORKS),
                         ("Bu", PLUG_INS), ("Tl", EXECUTABLES)):
        if r.random() < .5:
            phase = {"spec": r.choice([folder, folder, WRAPPER, RESOURCES]),
                     "path": r.choice(["", "", "sub"]),
                     "files": ["product:" + name]}
            if r.random() < .7:
                phase["attributes"] = r.choice(
                    [["CodeSignOnCopy"], ["RemoveHeadersOnCopy"],
                     ["CodeSignOnCopy", "RemoveHeadersOnCopy"]])
            app["copies"].append(phase)
            app["dependencies"].append(name)
    return {"targets": targets, "files": files}
