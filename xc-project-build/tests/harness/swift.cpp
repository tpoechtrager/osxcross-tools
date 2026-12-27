/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "harness/swift.h"

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

void makeFakeSwiftc(const std::string &bin, const std::string &log) {
  REQUIRE(ut::writeFile(
      bin + "/swiftc",
      "#!/bin/sh\n"
      "log='" + log + "'\n"
      "sdk=\n"
      "if [ \"$1\" = --fake-sdk ]; then\n"
      "  sdk=$2; shift 2\n"
      "fi\n"
      "if [ -n \"$FAKE_NO_SWIFT\" ]; then\n"
      "  echo 'xcrun: cannot find the Swift toolchain' >&2\n"
      "  exit 1\n"
      "fi\n"
      "echo \"swiftc $* (SDK $sdk)\" >> \"$log\"\n"
      "case $1 in\n"
      "--version)\n"
      "  echo \"Swift version ${FAKE_SWIFT_VERSION:-6.4}\"\n"
      "  exit 0 ;;\n"
      "-print-target-info)\n"
      "  triple=$(echo \"$3\" | sed 's/\\(-apple-[a-z]*\\)[0-9.]*/\\1/')\n"
      "  echo '{\"target\": {\"moduleTriple\": \"'\"$triple\"'\"},'\n"
      "  echo ' \"paths\": {\"runtimeLibraryPaths\": [\"" + bin +
      "/../swift/macosx\", \"/usr/lib/swift\"]}}'\n"
      "  exit 0 ;;\n"
      "esac\n"
      "map=; outputs=\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  -output-file-map) map=$2; shift ;;\n"
      "  -emit-module-path|-emit-objc-header-path)\n"
      "    mkdir -p \"$(dirname \"$2\")\" && echo swift > \"$2\"; shift ;;\n"
      "  *.swift) outputs=\"$outputs $1\" ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n"
      "[ -n \"$map\" ] || exit 0\n"
      // Each "key": "path" of the output file map on a line.
      "grep -o '\"[a-z-]*\" *: *\"[^\"]*\"' \"$map\" |\n"
      "sed 's/^\"\\([a-z-]*\\)\" *: *\"\\(.*\\)\"$/\\1 \\2/' |\n"
      "while read -r key path; do\n"
      "  mkdir -p \"$(dirname \"$path\")\"\n"
      "  case $key in\n"
      "  object) echo object > \"$path\" ;;\n"
      "  dependencies|emit-module-dependencies)\n"
      "    echo \"outputs:$outputs\" > \"$path\" ;;\n"
      "  esac\n"
      "done\n",
      0755));
}

} // namespace harness
