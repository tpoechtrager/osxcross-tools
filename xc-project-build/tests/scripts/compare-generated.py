#!/usr/bin/env python3
# Compares xc-project-build with Apple's on generated projects. The projects
# go to a Mac with ssh and rsync, Apple's xcodebuild runs there, and its
# output comes back. A seed always gives the same case.
#
#   compare-generated.py --host MAC PHASE FIRST COUNT
#
# PHASE:
#   settings     the expansion of build settings (-showBuildSettings)
#   build        the steps and command lines of builds with random settings
#   info-plist   the products of targets with random Info.plist files
#   resources    the products of targets with random resources, copy phases,
#                headers and embedded products
#
# The last two build with the xcrun and SDKs of OSXCross in PATH. See
# "Generated projects" in tests/README.md.

import argparse
import os
import sys
import tempfile

sys.dont_write_bytecode = True

from generated import builds, products, settings  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
PHASES = {"settings": settings, "build": builds, "info-plist": products,
          "resources": products}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", help="the Mac, as for ssh")
    parser.add_argument("--remote", default="osxcross-generated",
                        help="a directory on the Mac for the projects")
    parser.add_argument("--developer-dir", default="",
                        help="DEVELOPER_DIR of the Xcode on the Mac")
    parser.add_argument("--xcodebuild",
                        default=os.path.join(ROOT, "xcodebuild"))
    parser.add_argument("--codesign", default="", metavar="DIR",
                        help="the directory of the codesign for products")
    parser.add_argument("--work", default=os.path.join(
        tempfile.gettempdir(), "xc-project-build-generated"))
    parser.add_argument("--variant", default="mac",
                        help="mac, mac-release, simulator, ios, and for "
                        "build also ios-release and universal")
    parser.add_argument("--cases", metavar="FILE",
                        help="build, info-plist, resources: compare the cases "
                        "of a file, one JSON object for each line")
    parser.add_argument("--single", metavar="TYPE",
                        help="build: one case for each value of each "
                        "setting, for a tool, static, dynamic, bundle, "
                        "framework or app")
    parser.add_argument("--exclude", default="", metavar="NAME,...",
                        help="build: settings to leave out")
    parser.add_argument("--reduce", type=int, default=0, metavar="NUM",
                        help="settings, build: shrink this many cases")
    parser.add_argument("--rounds", type=int, default=12,
                        help="the most rounds for --reduce")
    parser.add_argument("--only-compare", action="store_true",
                        help="use the output of the last run on the Mac")
    parser.add_argument("--size", type=int, default=0,
                        help="how many cases one project has")
    parser.add_argument("--show", type=int, default=20, metavar="NUM")
    parser.add_argument("phase", choices=sorted(PHASES))
    parser.add_argument("first", type=int, nargs="?", default=0)
    parser.add_argument("count", type=int, nargs="?", default=100)
    options = parser.parse_args()
    if not options.host and not options.only_compare:
        parser.error("--host is missing")
    options.xcodebuild = os.path.abspath(options.xcodebuild)
    options.work = os.path.abspath(options.work)
    if options.cases:
        options.cases = os.path.abspath(options.cases)
    PHASES[options.phase].run(options)


if __name__ == "__main__":
    main()
