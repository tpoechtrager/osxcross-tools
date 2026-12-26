/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see csreq/COPYING.                          *
 ***********************************************************************/

#include <string>

#include "common/base/util/bytes.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages and the handling of the options are those of Apple's csreq on
// macOS 27. The compiled bytes are written out from the layout of
// requirement.h; the language itself is tested in common/.

namespace {

const std::string Usage =
    "Usage: csreq [-v] -r requirement           # check\n"
    "       csreq [-v] -r requirement -t        # text output\n"
    "       csreq [-v] -r requirement -b output # binary output\n";
const std::string Corrupted =
    "error: invalid or corrupted code requirement(s)\n";

// The requirement "always".
const char *const Always = "fade0c00" "00000010" "00000001" "00000001";

std::string bytes(const std::string &hex) {
  util::Bytes data;
  REQUIRE(util::fromHex(hex, data));
  return util::toString(data);
}

std::string path(const std::string &name) { return ut::tmpDir() + "/" + name; }

std::string write(const std::string &name, const std::string &content) {
  const std::string file = path(name);
  REQUIRE(ut::writeFile(file, content));
  return file;
}

std::string read(const std::string &file) {
  std::string content;
  REQUIRE(ut::readFile(file, content));
  return content;
}

void checkText(const std::vector<std::string> &args, const std::string &text,
               const std::string &input = std::string()) {
  const harness::Result result = harness::runTool(args, input);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, text);
  CHECK_EQ(result.err, "");
}

void checkFailure(const std::vector<std::string> &args, int status,
                  const std::string &message,
                  const std::string &input = std::string()) {
  const harness::Result result = harness::runTool(args, input);
  CHECK_EQ(result.status, status);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, message);
}

} // unnamed namespace

TEST("csreq: the sources of -r") {
  checkText({"-r=always", "-t"}, "always\n");
  checkText({"-r", "=always", "-t"}, "always\n");
  checkText({"-r", write("t.txt", "identifier a\n"), "-t"}, "identifier a\n");
  checkText({"-r-", "-t"}, "always\n", "always");
  checkText({"-r", "-", "-t"}, "always\n", bytes(Always));
  checkText({"-r", write("s.txt", "designated => identifier a\n"
                                  "host => anchor apple\n"),
             "-t"},
            "host => anchor apple\ndesignated => identifier a\n");
  checkText({"-r", write("t.bin", bytes(Always) + "trail"), "-t"}, "always\n");
  checkText({"-r-", "-t"}, "/* no requirements in set */\n",
            bytes("fade0c01" "0000000c" "00000000"));
}

TEST("csreq: binary output") {
  const std::string output = path("out.bin");
  checkText({"-r=always", "-b", output}, "");
  CHECK_EQ(read(output), bytes(Always));

  // The compiled form as input again. With -t, no file is written.
  const std::string second = path("out2.bin");
  checkText({"-r", output, "-b", second}, "");
  CHECK_EQ(read(second), bytes(Always));

  const std::string third = path("out3.bin");
  checkText({"-r", output, "-b", third, "-t"}, "always\n");
  std::string content;
  CHECK(!ut::readFile(third, content));

  checkText({"-r-", "-b", output}, "", bytes(Always) + "trail");
  CHECK_EQ(read(output), bytes(Always));

  checkFailure({"-r=always", "-b", ut::tmpDir() + "/none/x"}, 1,
               "No such file or directory\n");
}

TEST("csreq: -v") {
  checkFailure({"-r=always"}, 0, "");
  checkFailure({"-v", "-r=always"}, 0, "valid\n");
  checkFailure({"-r=always", "-vv"}, 0, "valid\n");
  checkText({"-v", "-r=always", "-t"}, "always\n");
}

TEST("csreq: options") {
  checkText({"--requirements", "=always", "--text"}, "always\n");
  checkText({"--req==always", "--te"}, "always\n");
  checkText({"-r=always", "-r=never", "-t", "extra"}, "never\n");

  checkFailure({}, 2, Usage);
  checkFailure({"-t"}, 2, Usage);
  checkFailure({"-h"}, 2, "csreq: invalid option -- h\n" + Usage);
  checkFailure({"--help"}, 2,
               "csreq: unrecognized option `--help'\n" + Usage);
  checkFailure({"-r"}, 2, "csreq: option requires an argument -- r\n" + Usage);
}

TEST("csreq: --version") {
  const harness::Result result = harness::runTool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out.compare(0, 15, "OSXCross csreq "), 0);
}

TEST("csreq: errors") {
  const std::string missing = path("missing");
  checkFailure({"-r", missing, "-t"}, 1,
               missing + ": No such file or directory\n"
                         "invalid requirement specification\n");
  // Without '=', the argument is a path.
  checkFailure({"-ralways", "-t"}, 1,
               "always: No such file or directory\n"
               "invalid requirement specification\n");
  checkFailure({"-r=cdhash H\"12\"", "-t"}, 1,
               Corrupted + "Requirement syntax error(s):\n"
                           " invalid hash length\n");
  checkFailure({"-r=certificate leaf[foo] = a"}, 1,
               Corrupted + "Requirement syntax error(s):\n"
                           " foo: unrecognized certificate field\n");

  // The text after the two header lines is our own.
  const harness::Result result = harness::runTool({"-r=always never"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.err.compare(0, Corrupted.size(), Corrupted), 0);

  checkFailure({"-r-"}, 1, "-: not a recognized requirement file\n",
               bytes("fade0c02" "0000000c" "00000000"));
  // Truncated: Apple's csreq crashes.
  checkFailure({"-r-", "-t"}, 1, Corrupted,
               bytes("fade0c00" "00000010" "00000001"));
}
