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


#include "harness/toolchain.h"

#include <sstream>

#include "harness/sdk.h"
#include "harness/swift.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

std::string toolLog() { return ut::tmpDir() + "/tools.log"; }

std::string makeFakeToolchain() {
  const std::string bin = makeFakeSDKs();
  const std::string log = toolLog();
  REQUIRE(ut::writeFile(
      bin + "/xcrun",
      "#!/bin/sh\n"
      "log='" + log + "'\n"
      "if [ \"$1\" = --sdk ] && [ \"$3\" = --show-sdk-path ]; then\n"
      "  case $2 in\n"
      "  macosx|macosx26.5) echo " + fakeSDKPath("macosx") + " ;;\n"
      "  iphoneos|iphoneos26.5) echo " + fakeSDKPath("iphoneos") + " ;;\n"
      "  watchos|watchos26.5) echo " + fakeSDKPath("watchos") + " ;;\n"
      "  watchsimulator|watchsimulator26.5) echo "
      + fakeSDKPath("watchsimulator") + " ;;\n"
      "  *) exit 1 ;;\n"
      "  esac\n"
      "  exit 0\n"
      "fi\n"
      "sdk=\n"
      "if [ \"$1\" = --sdk ]; then\n"
      "  sdk=$2; shift 2\n"
      "fi\n"
      "if [ \"$1\" = -f ]; then\n"
      "  [ \"$2\" = dsymutil ] && [ -n \"$FAKE_NO_DSYMUTIL\" ] && exit 1\n"
      "  if [ \"$2\" = ibtool ]; then\n"
      "    echo \"xcrun-find $sdk\" >> \"$log\"\n"
      "    [ -n \"$FAKE_FIND\" ] && { echo \"$FAKE_FIND\"; exit 0; }\n"
      "  fi\n"
      "  echo \"" + bin + "/$2\"\n"
      "  exit 0\n"
      "fi\n"
      "if [ \"$*\" = 'clang --version' ]; then\n"
      "  echo \"clang version ${FAKE_VERSION:-1}\"\n"
      "  exit 0\n"
      "fi\n"
      "tool=$1\n"
      "shift\n"
      // Questions to the compiler; a Clang older than 23 does not find the
      // libraries of compiler-rt with -print-file-name.
      "case \"$*\" in\n"
      "*-Wl,-v*)\n"
      "  for option in $FAKE_LD_REJECTS; do\n"
      "    case \"$*\" in\n"
      "    *\"-Wl,$option \"*) echo \"ld: unknown option: $option\" >&2 ;;\n"
      "    esac\n"
      "  done\n"
      "  exit 1 ;;\n"
      "*-print-file-name=*) echo \"${*##*-print-file-name=}\"; exit 0 ;;\n"
      "*-print-resource-dir*) echo \"$FAKE_RESOURCES\"; exit 0 ;;\n"
      "esac\n"
      "[ \"$tool\" = swiftc ] && exec '" + bin +
      "/swiftc' --fake-sdk \"$sdk\" \"$@\"\n"
      "echo \"$tool $*\" >> \"$log\"\n"
      // As the clang of a cross toolchain, which SDKROOT or --sdk selects.
      "case \"$tool $*\" in\n"
      "clang*-macabi*) ;;\n"
      "clang*'-target '*-apple-ios*)\n"
      "  case ${sdk:-$SDKROOT} in\n"
      "  *iPhone*|iphoneos*) ;;\n"
      "  *) echo \"error: $tool builds for macOS\"; exit 1 ;;\n"
      "  esac ;;\n"
      "esac\n"
      "out=; dep=; src=; info=\n"
      "if [ \"$1\" = -E ] && [ -n \"$FAKE_NO_MACABI\" ]; then\n"
      "  case \"$*\" in *-macabi*) exit 1 ;; esac\n"
      "fi\n"
      // The preprocessor copies the source and replaces the definitions.
      "if [ \"$1\" = -E ]; then\n"
      "  script=\n"
      "  while [ $# -gt 0 ]; do\n"
      "    case $1 in\n"
      "    -o) out=$2; shift ;;\n"
      "    -D*=*) d=${1#-D}; script=\"$script;s/${d%%=*}/${d#*=}/g\" ;;\n"
      "    -include|-isysroot|-target|-MF|-MT|-x) shift ;;\n"
      "    -*) ;;\n"
      "    *) src=$1 ;;\n"
      "    esac\n"
      "    shift\n"
      "  done\n"
      "  sed \"$script\" \"$src\" > \"$out\"\n"
      "  exit 0\n"
      "fi\n"
      "while [ $# -gt 0 ]; do\n"
      "  case $1 in\n"
      "  -o|-output) out=$2; shift ;;\n"
      "  -MF) dep=$2; shift ;;\n"
      "  -c) src=$2; shift ;;\n"
      "  -dependency_info) info=$3 ;;\n"
      "  esac\n"
      "  shift\n"
      "done\n"
      "case $tool in\n"
      "clang|clang++)\n"
      "  if [ -n \"$FAKE_FAIL\" ] && [ \"${src##*/}\" = \"$FAKE_FAIL\" ]\n"
      "  then\n"
      "    echo \"$src:1:1: error: fake failure\"\n"
      "    exit 1\n"
      "  fi\n"
      "  if [ -n \"$FAKE_SLEEP\" ] && [ -n \"$src\" ]; then\n"
      "    echo start >> \"$log.parallel\"\n"
      "    sleep \"$FAKE_SLEEP\"\n"
      "    echo end >> \"$log.parallel\"\n"
      "  fi\n"
      // A file that the linker read, as ld writes it.
      "  if [ -n \"$info\" ] && [ -n \"$FAKE_LINK_INPUT\" ]; then\n"
      "    printf '\\000ld\\000\\020%s\\000' \"$FAKE_LINK_INPUT\" > \"$info\"\n"
      "  fi\n"
      // What a link writes, for a test that reads the product.
      "  if [ -z \"$src\" ] && [ -n \"$FAKE_LINKED\" ]; then\n"
      "    cp \"$FAKE_LINKED\" \"$out\"\n"
      "    exit 0\n"
      "  fi\n"
      "  [ -n \"$dep\" ] && echo \"dependencies: $src $FAKE_HEADER\" > "
      "\"$dep\"\n"
      "  echo object > \"$out\" ;;\n"
      "libtool|lipo)\n"
      "  if [ -n \"$FAKE_LINKED\" ]; then cp \"$FAKE_LINKED\" \"$out\"\n"
      "  else echo binary > \"$out\"; fi ;;\n"
      "strip) ;;\n"
      "dsymutil) mkdir -p \"$out/Contents/Resources/DWARF\" ;;\n"
      "strip) ;;\n"
      "*) echo \"fake xcrun: unknown tool $tool\" >&2; exit 1 ;;\n"
      "esac\n",
      0755));
  makeFakeSwiftc(bin, log);
  REQUIRE(ut::writeFile(bin + "/codesign",
                        "#!/bin/sh\n"
                        "echo \"codesign $*\" >> '" + log + "'\n"
                        "for last; do :; done\n"
                        "[ -e \"$last\" ] || { echo \"$last: No such file\"; "
                        "exit 1; }\n",
                        0755));
  return bin;
}

std::string readToolLog(const std::string &tool) {
  std::string text;
  ut::readFile(toolLog(), text);
  std::istringstream lines(text);
  std::string line;
  std::string out;

  while (std::getline(lines, line)) {
    if (line.compare(0, tool.size(), tool) == 0)
      out += line + "\n";
  }

  return out;
}

} // namespace harness
