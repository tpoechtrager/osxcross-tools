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

// The messages are those of Apple's csreq of Xcode 27.3, which may print a
// second one.
TEST("csreq: syntax errors have the line and column") {
  static const char *const Cases[][2] = {
      {"", "1:1: unexpected end of file"},
      {"always never", "1:8: expecting EOF, found 'never'"},
      {"identifier \"a\" and )", "1:20: unexpected token: )"},
      {"identifier 0x1", "1:12: unexpected token: 1"},
      {"identifier \"a", "1:14: expecting ''\"'', found 'EOF'"},
      {"identifier \"a\\x\"", "1:15: expecting ''\"'', found ''x''"},
      {"/**", "1:4: expecting ''/'', found 'EOF'"},
      {"/usr", "1:5: unexpected char: EOF"},
      {"a..b", "1:3: unexpected char: '.'"},
      {"identifier a\r", "1:13: unexpected char: 0x0D"},
      {"cdhash H\"zz\"", "1:10: unexpected char: 'z'"},
      {"cdhash foo", "1:8: expecting HASHCONSTANT, found 'foo'"},
      {"platform", "1:9: unexpected end of file"},
      {"platform = x", "1:12: expecting INTEGER, found 'x'"},
      {"certificate )", "1:1: unexpected token: certificate"},
      {"certificate -x", "1:14: expecting INTEGER, found 'x'"},
      {"anchor leaf", "1:1: unexpected token: anchor"},
      {"anchor generic", "1:15: expecting \"apple\", found ''"},
      {"anchor apple and", "1:17: unexpected end of file"},
      {"anchor apple identifier", "1:14: unexpected token: identifier"},
      {"anchor apple x y", "1:16: expecting EOF, found 'y'"},
      {"info a", "1:6: expecting LBRACK, found 'a'"},
      {"info[a", "1:7: expecting RBRACK, found ''"},
      {"info[a] junk", "1:9: unexpected token: junk"},
      {"info[a] >= )", "1:9: unexpected token: >="},
      {"info[a] ~ )", "1:11: unexpected token: )"},
      {"info[a] = a junk", "1:13: unexpected token: junk"},
      {"info[a] = a* junk", "1:14: expecting EOF, found 'junk'"},
      {"info[a] = timestamp 5", "1:21: expecting STRING, found '5'"},
      {"( and", "1:1: unexpected token: ("},
      {"(identifier a", "1:14: expecting RPAREN, found ''"},
      {"host", "1:5: expecting ARROW, found ''"},
      {"bogus => always", "1:1: unexpected token: bogus"},
      {"host => always bogus", "1:16: expecting EOF, found 'bogus'"},
      // Tab stops are 8 columns apart. A new line in a comment or string
      // does not count.
      {"\tidentifier \"a\" junk", "1:24: expecting EOF, found 'junk'"},
      {"# c\njunk", "2:1: unexpected token: junk"},
      {"identifier \"a\nb\" junk", "1:18: expecting EOF, found 'junk'"},
      {"identifier a /* c\nd */ junk", "1:24: expecting EOF, found 'junk'"},
  };

  for (const auto &entry : Cases) {
    ut::Context context(entry[0]);
    checkFailure({std::string("-r=") + entry[0]}, 1,
                 Corrupted + "Requirement syntax error(s):\nline " + entry[1] +
                     "\n");
  }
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

  checkFailure({"-r-"}, 1, "-: not a recognized requirement file\n",
               bytes("fade0c02" "0000000c" "00000000"));
  // Truncated: Apple's csreq crashes.
  checkFailure({"-r-", "-t"}, 1, Corrupted,
               bytes("fade0c00" "00000010" "00000001"));
}
