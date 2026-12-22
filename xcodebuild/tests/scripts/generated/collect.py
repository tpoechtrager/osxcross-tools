# Describes the files of the products in a build directory as JSON. It runs
# on both sides, on the Mac without the other files of this directory.

import datetime
import hashlib
import json
import os
import plistlib
import stat
import sys


def plain(value):
    if isinstance(value, dict):
        return {key: plain(item) for key, item in value.items()}
    if isinstance(value, list):
        return [plain(item) for item in value]
    if isinstance(value, bytes):
        return "data:" + value.hex()
    if isinstance(value, datetime.datetime):
        return "date:" + str(value)
    if isinstance(value, plistlib.UID):
        return "uid:%d" % value.data
    if isinstance(value, float):
        return "real:%r" % value
    return value


def describe(path):
    status = os.lstat(path)
    mode = "%o" % stat.S_IMODE(status.st_mode)
    if stat.S_ISLNK(status.st_mode):
        return ["link", os.readlink(path)]
    if stat.S_ISDIR(status.st_mode):
        return ["dir", mode]
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"!<ar"):
        return ["binary", mode]
    kind = "raw"
    for start, name in ((b"bplist", "binary plist"), (b"<?xml", "xml"),
                        (b"\xff\xfe", "utf-16"), (b"\xfe\xff", "utf-16")):
        if data.startswith(start):
            kind = name
    if kind in ("binary plist", "xml"):
        try:
            value = plain(plistlib.loads(data))
            if path.endswith("CodeResources"):
                value = {key: sorted(value.get(key, {}))
                         for key in ("files", "files2")}
            return ["plist", mode, kind, value]
        except Exception as error:
            kind += " " + type(error).__name__
    return ["file", mode, kind, repr(data) if len(data) <= 300
            else hashlib.sha1(data).hexdigest()]


def collect(directory):
    out = {}
    build = directory + "/build"
    for top in sorted(os.listdir(build)) if os.path.isdir(build) else []:
        if not top.startswith(("Debug", "Release")):
            continue
        for parent, dirs, files in os.walk(build + "/" + top):
            dirs[:] = [d for d in dirs if not d.endswith(".dSYM")]
            for name in dirs + files:
                path = os.path.join(parent, name)
                out[os.path.relpath(path, build + "/" + top)] = describe(path)
    for parent, _, files in os.walk(build + "/p.build"):
        for name in files:
            if name.endswith(".xcent"):
                path = os.path.join(parent, name)
                relative = os.path.relpath(path, build + "/p.build")
                out["temp/" + relative.split("/", 1)[1]] = describe(path)
    return out


if __name__ == "__main__":
    json.dump(collect(sys.argv[1]), sys.stdout)
