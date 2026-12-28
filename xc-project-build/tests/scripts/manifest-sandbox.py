#!/usr/bin/env python3
"""Checks the sandbox for Package.swift with a real Swift toolchain.

usage: manifest-sandbox.py <directory with xcrun> [xc-project-build]

Resolves the package in hostile-manifest/ with and without the sandbox. Its
manifest tries to read and write files, to connect to local listeners and
more. Each attempt has to fail in the sandbox and to work without it. No
network is needed. Exit status: 0 if all is as expected.
"""

import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.realpath(__file__))
TOOL = os.path.join(HERE, "..", "..", "xc-project-build")
# In the sandbox. Without it, all of them work.
ALLOWED = {"setup", "startProcess"}
PROJECT = """// !$*UTF8*$!
{archiveVersion = 1; objectVersion = 60; rootObject = A1; objects = {
A1 = {isa = PBXProject; buildConfigurationList = A2; mainGroup = A4;
targets = (); packageReferences = (A5);};
A2 = {isa = XCConfigurationList; buildConfigurations = (A3);};
A3 = {isa = XCBuildConfiguration; name = Release; buildSettings = {};};
A4 = {isa = PBXGroup; children = (); sourceTree = "<group>";};
A5 = {isa = %s};
};}
"""
LOCAL = "XCLocalSwiftPackageReference; relativePath = Hostile;"
REMOTE = ('XCRemoteSwiftPackageReference; repositoryURL = "file://%s"; '
          'requirement = {kind = exactVersion; version = 1.0.0;};')


def git(directory, *args):
    subprocess.run(["git", "-C", directory, "-c", "user.name=t", "-c",
                    "user.email=t@example.invalid", *args], check=True,
                   stdout=subprocess.DEVNULL)


def attempt(tool, toolchain, remote, sandbox):
    """Returns the results of the manifest as a dictionary."""
    with tempfile.TemporaryDirectory(prefix="manifest-") as base:
        base = os.path.realpath(base)
        home, outside, project = (os.path.join(base, name)
                                  for name in ("home", "outside", "project"))
        package = os.path.join(project, "Hostile")

        for directory in (home, outside, project + "/App.xcodeproj"):
            os.makedirs(directory)

        with open(home + "/marker", "w") as file:
            file.write("marker")

        shutil.copytree(HERE + "/hostile-manifest", package)
        os.symlink(home + "/marker", package + "/link")
        tcp = socket.create_server(("127.0.0.1", 0))
        unix = socket.socket(socket.AF_UNIX)
        unix.bind(base + "/socket")
        unix.listen(4)

        with open(package + "/setup.txt", "w") as file:
            file.write("\n".join([home, outside, str(tcp.getsockname()[1]),
                                  base + "/socket", str(os.getpid())]))

        reference = LOCAL

        if remote:
            git(package, "init", "-q")
            git(package, "add", ".")
            git(package, "commit", "-qm", "x")
            git(package, "tag", "1.0.0")
            reference = REMOTE % package

        with open(project + "/App.xcodeproj/project.pbxproj", "w") as file:
            file.write(PROJECT % reference)

        command = [tool, "-resolvePackageDependencies", "-project",
                   "App.xcodeproj", "-clonedSourcePackagesDirPath",
                   base + "/packages"]

        if not sandbox:
            command.append("-IDEPackageSupportDisableManifestSandbox=YES")

        environment = {"PATH": toolchain + ":/usr/bin:/bin", "HOME": home,
                       "HOSTILE_TOKEN": "x"}
        run = subprocess.run(command, cwd=project, env=environment,
                             stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True)

        if run.returncode != 0:
            sys.exit(run.stdout)

        time.sleep(3)
        found = re.search(r"^  Hostile((-\w+_(worked|failed))+):", run.stdout,
                          re.MULTILINE)

        if not found:
            sys.exit("no results of the manifest:\n" + run.stdout)

        results = dict(result.split("_")
                       for result in found.group(1)[1:].split("-"))
        results["backgroundProcess"] = (
            "worked" if os.path.exists(outside + "/late") else "failed")
        return results


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)

    toolchain = os.path.abspath(sys.argv[1])
    tool = os.path.abspath(sys.argv[2] if len(sys.argv) == 3 else TOOL)
    failures = 0

    for remote in (False, True):
        for sandbox in (False, True):
            print("%s package, %s sandbox" % ("remote" if remote else "local",
                                              "with" if sandbox else "no"))

            for name, result in attempt(tool, toolchain, remote,
                                        sandbox).items():
                works = not sandbox or name in ALLOWED
                expected = "worked" if works else "failed"
                failures += result != expected
                print("  %-18s %s%s" % (name, result, "" if result == expected
                                        else ", expected: " + expected))

    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
