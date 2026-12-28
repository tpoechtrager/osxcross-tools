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
      "/../swift/macosx\", \"/usr/lib/swift\"],'\n"
      "  echo '  \"runtimeResourcePath\": \"" + bin + "/../swift\"}}'\n"
      "  exit 0 ;;\n"
      "esac\n"
      "map=; module=; header=; list=; incremental=; interfaces=\n"
      "name=; frameworks=; underlying=; verify=1\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  -output-file-map) map=$2; shift ;;\n"
      "  -emit-module-path) module=${2%.swiftmodule}; shift ;;\n"
      "  -emit-objc-header-path) header=$2; shift ;;\n"
      "  -emit-module-interface-path|-emit-private-module-interface-path)\n"
      "    interfaces=\"$interfaces $2\"; shift ;;\n"
      "  -incremental) incremental=1 ;;\n"
      "  -module-name) name=$2; shift ;;\n"
      "  -F) frameworks=\"$frameworks $2\"; shift ;;\n"
      "  -import-underlying-module) underlying=1 ;;\n"
      "  -no-verify-emitted-module-interface) verify= ;;\n"
      "  @*) list=${1#@} ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n"
      // The check of the interfaces reads the module map of the framework
      // without the overlay, so that its Swift header must be there.
      "if [ -n \"$interfaces\" ] && [ -n \"$verify\" ] &&\n"
      "   [ -n \"$underlying\" ]; then\n"
      "  for dir in $frameworks; do\n"
      "    fw=$dir/$name.framework\n"
      "    if grep -q \"^  header \\\"$name-Swift.h\" "
      "\"$fw/Modules/module.modulemap\" \\\n"
      "         2>/dev/null && [ ! -f \"$fw/Headers/$name-Swift.h\" ]; then\n"
      "      echo \"error: header '$name-Swift.h' not found\"\n"
      "      exit 1\n"
      "    fi\n"
      "  done\n"
      "fi\n"
      // Without an output file map, only the module is made.
      "if [ -z \"$map\" ]; then\n"
      "  [ -z \"$module\" ] || { mkdir -p \"$(dirname \"$module\")\" &&\n"
      "                        : > \"$module.swiftmodule\"; }\n"
      "  exit 0\n"
      "fi\n"
      "write() {\n"
      "  [ -n \"$FAKE_SWIFT_SKIP\" ] && case $1 in\n"
      "  *\"$FAKE_SWIFT_SKIP\") return ;;\n"
      "  esac\n"
      "  mkdir -p \"$(dirname \"$1\")\" && echo \"$2\" > \"$1\"\n"
      "}\n"
      "priors=${map%-OutputFileMap.json}-primary.priors\n"
      "status=0; content=object; sources=; exported=; keep=\n"
      "[ -n \"$incremental\" ] && [ -e \"$priors\" ] && keep=1\n"
      // read without -r takes the backslashes of the list away.
      "while IFS= read path; do\n"
      "  sources=\"$sources $(echo \"$path\" | sed 's/ /\\\\ /g')\"\n"
      "  exported=$exported$(grep @objc \"$path\")\n"
      "  [ \"$path\" -nt \"$priors\" ] && keep=\n"
      "  if [ \"${path##*/}\" = \"$FAKE_FAIL\" ]; then\n"
      "    echo \"$path:1:1: error: ${FAKE_ERROR:-fake failure}\"\n"
      "    status=1; content=broken\n"
      "  fi\n"
      "done < \"$list\"\n"
      // Each "key": "path" of the output file map on a line.
      "grep -o '\"[a-z-]*\" *: *\"[^\"]*\"' \"$map\" |\n"
      "sed 's/^\"\\([a-z-]*\\)\" *: *\"\\(.*\\)\"$/\\1 \\2/' |\n"
      "while read -r key path; do\n"
      "  case $key in\n"
      "  object)\n"
      "    [ -n \"$keep\" ] && [ -e \"$path\" ] ||\n"
      "      write \"$path\" $content ;;\n"
      "  dependencies|emit-module-dependencies)\n"
      "    write \"$path\" "
      "\"outputs:$sources${FAKE_SWIFT_HEADER:+ $FAKE_SWIFT_HEADER}\" ;;\n"
      "  esac\n"
      "done\n"
      "[ -z \"$incremental\" ] || write \"$priors\" record\n"
      "[ $status = 0 ] || exit $status\n"
      "for ending in swiftmodule swiftdoc swiftsourceinfo abi.json; do\n"
      "  write \"$module.$ending\" $ending\n"
      "done\n"
      "if [ -n \"$FAKE_SWIFT_SLEEP\" ]; then\n"
      "  sleep \"$FAKE_SWIFT_SLEEP\"\n"
      "  echo 'swiftc end' >> \"$log\"\n"
      "fi\n"
      "for path in $interfaces; do\n"
      "  [ -e \"$path\" ] || write \"$path\" interface\n"
      "done\n"
      "[ -z \"$header\" ] || write \"$header\" \"// $exported\"\n",
      0755));
}

} // namespace harness
