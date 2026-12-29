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
 *  exception for OpenSSL; see plutil/COPYING.                   *
 ***********************************************************************/

// -lint, -convert, -p and -create. The options, messages and outputs are those
// of plutil of macOS 27 (measured with inputs like these), except the texts of
// parse errors.

#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string wrap(const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
         "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
         "<plist version=\"1.0\">\n" +
         body + "</plist>\n";
}

const char *const Sample =
    "<dict>\n"
    "\t<key>z</key>\n\t<string>a/b \"q\" \\</string>\n"
    "\t<key>a10</key>\n\t<integer>-5</integer>\n"
    "\t<key>a2</key>\n\t<real>0.1</real>\n"
    "\t<key>E</key>\n\t<true/>\n"
    "\t<key>e</key>\n\t<array/>\n"
    "\t<key>list</key>\n\t<array>\n\t\t<dict/>\n\t</array>\n"
    "</dict>\n";

std::string folderName() {
  return ut::tmpDir().substr(ut::tmpDir().find_last_of('/') + 1);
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

harness::Result run(const std::vector<std::string> &args,
                    const std::string &input = std::string()) {
  return harness::runTool(args, input);
}

std::string output(const std::vector<std::string> &args,
                   const std::string &input = std::string()) {
  const harness::Result result = run(args, input);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  return result.out;
}

void checkFailure(const std::vector<std::string> &args,
                  const std::string &message,
                  const std::string &input = std::string()) {
  const harness::Result result = run(args, input);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, message);
}

} // unnamed namespace

TEST("plutil: the arguments") {
  checkFailure({}, "No files specified.\n");
  checkFailure({"-lint"}, "No files specified.\n");
  checkFailure({"-s"}, "No files specified.\n");
  checkFailure({"-lint", "--"}, "No files specified.\n");
  checkFailure({"-convert"}, "Missing format specifier for command.\n");
  checkFailure({"-create"}, "'Create' requires a plist format.\n");
  checkFailure({"-insert", "k"},
               "'Insert' and 'Replace' require a key path, a type, and a "
               "value.\n");
  checkFailure({"-insert", "k", "-string"},
               "'Insert' and 'Replace' require a key path, a type, and a "
               "value2.\n");
  checkFailure({"-frobnicate", "a"}, "unrecognized option: -frobnicate\n");
  checkFailure({"-h"}, "unrecognized option: -h\n");
  checkFailure({"--help"}, "unrecognized option: --help\n");
  checkFailure({"-s", "-lint", "a"}, "unrecognized option: -lint\n");
  checkFailure({"-p", "-lint", "a"}, "unrecognized option: -lint\n");
  checkFailure({"-convert", "xml1", "-expect", "bool", "a"},
               "unrecognized option: -expect\n");
  checkFailure({"-remove", "k", "-append", "a"},
               "unrecognized option: -append\n");
  checkFailure({"-convert", "xml1", "a", "-o"}, "Missing argument for -o.\n");
  checkFailure({"-convert", "openstep", "a"},
               "Unknown format specifier: openstep\n");
  checkFailure({"-create", "bad", "a"}, "Unknown format specifier: bad\n");
  checkFailure({"-convert", "xml1", "-header", "a"},
               "-header is only valid for objc literal conversions.\n");
  checkFailure({"-lint", ""}, ": Empty path specified\n");
  CHECK_EQ(run({"-help"}).status, 0);
  CHECK_EQ(run({"-help", "a"}).status, 0);
}

TEST("plutil: -lint") {
  const std::string good = write("g.plist", wrap(Sample));
  const std::string bad = write("b.plist", "<plist><dict/>");
  CHECK_EQ(output({"-lint", good}), good + ": OK\n");
  CHECK_EQ(output({good}), good + ": OK\n");
  CHECK_EQ(output({"-s", good}), "");
  CHECK_EQ(output({"-lint", "-"}, "word"), "<stdin>: OK\n");
  checkFailure({"-lint", "-"},
               "<stdin>: (Unable to read file from standard input)\n");
  const harness::Result result =
      run({"-lint", good, bad, path("nope"), good});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, good + ": OK\n" + good + ": OK\n");
  CHECK_EQ(result.err,
           bad + ": (Encountered unexpected EOF)\n" + path("nope") +
               ": (The file \xe2\x80\x9cnope\xe2\x80\x9d couldn\xe2\x80\x99t "
               "be opened because there is no such file.)\n");
  // JSON is no property list.
  checkFailure({"-lint", "-"},
               "<stdin>: (line 1: unexpected character '{')\n", "{\"a\":1}");
  checkFailure({"-lint", path("")},
               path("") + ": (The file \xe2\x80\x9c" +
                   folderName() +
                   "\xe2\x80\x9d couldn\xe2\x80\x99t be opened.)\n");
}

TEST("plutil: -p") {
  const std::string file = write("f.plist", wrap(Sample));
  CHECK_EQ(output({"-p", file}),
           "{\n"
           "  \"a2\" => 0.1\n"
           "  \"a10\" => -5\n"
           "  \"e\" => [\n  ]\n"
           "  \"E\" => true\n"
           "  \"list\" => [\n    0 => {\n    }\n  ]\n"
           "  \"z\" => \"a/b \"q\" \\\"\n"
           "}\n");
  CHECK_EQ(output({"-p", "-"}, wrap("<real>-0.0</real>")), "-0\n");
  CHECK_EQ(output({"-p", "-"}, wrap("<real>1e16</real>")), "1e+16\n");
  CHECK_EQ(output({"-p", "-"}, wrap("<real>-infinity</real>")), "-inf\n");
  CHECK_EQ(output({"-p", "-"}, wrap("<date>1900-01-01T00:00:00Z</date>")),
           "1900-01-01 00:00:00 +0000\n");
  CHECK_EQ(output({"-p", "-"}, wrap("<data>AAECAwQF</data>")),
           "{length = 6, bytes = 0x000102030405}\n");
  CHECK_EQ(output({"-p", "-"},
                  wrap("<data>AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGA==</data>")),
           "{length = 25, bytes = 0x000102030405060708090a0b0c0d0e0f ... "
           "1112131415161718}\n");
}

TEST("plutil: the order of keys") {
  // The order of plutil of macOS 27 for these keys.
  const std::vector<std::string> expected = {
      "", "_x", "-x", ".x", "a1", "a01", "A1", "a2", "a10", "e", "\xc3\xa9",
      "f", "\xf0\x9d\x92\xb3", "zz", "Zz"};
  std::string input = "{";

  for (size_t i = expected.size(); i > 0; --i)
    input += "\"" + expected[i - 1] + "\" = 1;";

  std::string keys;

  for (const std::string &key : expected)
    keys += key + "\n";

  CHECK_EQ(output({"-convert", "raw", "-o", "-", "-"}, input + "}"), keys);
}

TEST("plutil: -convert to json") {
  const std::string file = write("f.plist", wrap(Sample));
  CHECK_EQ(output({"-convert", "json", "-o", "-", file}),
           "{\"z\":\"a\\/b \\\"q\\\" \\\\\",\"a10\":-5,"
           "\"a2\":0.10000000000000001,\"E\":true,\"e\":[],\"list\":[{}]}");
  CHECK_EQ(output({"-convert", "json", "-r", "-o", "-", file}),
           "{\n"
           "  \"a2\" : 0.10000000000000001,\n"
           "  \"a10\" : -5,\n"
           "  \"e\" : [\n\n  ],\n"
           "  \"E\" : true,\n"
           "  \"list\" : [\n    {\n\n    }\n  ],\n"
           "  \"z\" : \"a\\/b \\\"q\\\" \\\\\"\n"
           "}");
  CHECK_EQ(output({"-convert", "json", "-o", "-", "-"}, "[\"\\u0001\"]"),
           "[\"\\u0001\"]");

  for (const char *body :
       {"<string>s</string>", "<dict><key>a</key><data></data></dict>",
        "<array><real>nan</real></array>",
        "<array><date>2000-01-01T00:00:00Z</date></array>"})
    checkFailure({"-convert", "json", "-o", "-", "-"},
                 "<stdin>: Invalid object in plist for JSON format\n",
                 wrap(body));
}

TEST("plutil: -convert to xml1 and binary1") {
  const std::string file = write("f.plist", wrap(Sample));
  const std::string binary = path("out.plist");
  CHECK_EQ(output({"-convert", "binary1", "-o", binary, file}), "");
  CHECK_EQ(read(binary).substr(0, 8), "bplist00");
  CHECK_EQ(output({"-convert", "xml1", "-o", "-", binary}),
           wrap("<dict>\n"
                "\t<key>E</key>\n\t<true/>\n"
                "\t<key>a10</key>\n\t<integer>-5</integer>\n"
                "\t<key>a2</key>\n\t<real>0.10000000000000001</real>\n"
                "\t<key>e</key>\n\t<array/>\n"
                "\t<key>list</key>\n\t<array>\n\t\t<dict/>\n\t</array>\n"
                "\t<key>z</key>\n\t<string>a/b \"q\" \\</string>\n"
                "</dict>\n"));
  checkFailure({"-convert", "xml1", "-o", "-", "-"},
               "<stdin>: Invalid object in plist for property list format\n",
               "[null]");
  checkFailure({"-convert", "xml1", "-o", "-", "-"},
               "<stdin>: Property List error: Encountered unexpected EOF / "
               "JSON error: Invalid JSON\n",
               "<plist><dict/>");
}

TEST("plutil: -convert writes in place") {
  const std::string file = write("f.plist", "{ a = 1; }");
  CHECK(!chmod(file.c_str(), 0640));
  const std::string other = path("h.plist");
  CHECK(!link(file.c_str(), other.c_str()));
  const std::string symlinked = path("l.plist");
  CHECK(!symlink("f.plist", symlinked.c_str()));
  struct stat before, after;
  CHECK(!stat(file.c_str(), &before));
  CHECK_EQ(output({"-convert", "xml1", symlinked}), "");
  CHECK(!stat(file.c_str(), &after));
  CHECK_EQ(after.st_ino, before.st_ino);
  CHECK_EQ(after.st_mode, before.st_mode);
  CHECK_EQ(read(other),
           wrap("<dict>\n\t<key>a</key>\n\t<string>1</string>\n</dict>\n"));
  CHECK(!lstat(symlinked.c_str(), &after));
  CHECK(S_ISLNK(after.st_mode));

  // A new file, and one behind a link to nothing.
  CHECK(!symlink("new.plist", path("dangling").c_str()));
  CHECK_EQ(output({"-convert", "binary1", "-o", path("dangling"), file}), "");
  CHECK_EQ(read(path("new.plist")).substr(0, 8), "bplist00");

  // -e replaces the extension.
  CHECK_EQ(output({"-convert", "json", "-e", "js", file}), "");
  CHECK_EQ(read(path("f.js")), "{\"a\":\"1\"}");

  // Several inputs to one output: the last one stays.
  const std::string second = write("s.plist", "{ b = 2; }");
  CHECK_EQ(output({"-convert", "json", "-o", path("o"), file, second}), "");
  CHECK_EQ(read(path("o")), "{\"b\":\"2\"}");
  CHECK_EQ(output({"-convert", "json", "-o", "-", file, second}),
           "{\"a\":\"1\"}{\"b\":\"2\"}");
}

TEST("plutil: messages for files that cannot be written") {
  const std::string file = write("f.plist", "{ a = 1; }");
  const std::string folder = folderName();
  checkFailure({"-convert", "xml1", "-o", path("no/o.plist"), file},
               file + ": (The file \xe2\x80\x9co.plist\xe2\x80\x9d "
                      "doesn\xe2\x80\x99t exist.)\n");
  CHECK(!mkdir(path("d").c_str(), 0755));
  checkFailure({"-convert", "xml1", "-o", path("d"), file},
               file + ": (The file \xe2\x80\x9c" "d\xe2\x80\x9d couldn\xe2\x80"
                      "\x99t be saved in the folder \xe2\x80\x9c" +
                   folder + "\xe2\x80\x9d.)\n");

  if (geteuid()) {
    CHECK(!chmod(file.c_str(), 0444));
    checkFailure({"-convert", "xml1", file},
                 file + ": (You don\xe2\x80\x99t have permission to save the "
                        "file \xe2\x80\x9c" "f.plist\xe2\x80\x9d in the folder "
                        "\xe2\x80\x9c" + folder + "\xe2\x80\x9d.)\n");
    CHECK(!chmod(file.c_str(), 0));
    checkFailure({"-lint", file},
                 file + ": (The file \xe2\x80\x9c" "f.plist\xe2\x80\x9d couldn"
                        "\xe2\x80\x99t be opened because you don\xe2\x80\x99t "
                        "have permission to view it.)\n");
    CHECK(!chmod(file.c_str(), 0600));
  }
}

TEST("plutil: -create") {
  const std::string file = write("f.plist", "junk");
  CHECK_EQ(output({"-create", "json", file, path("g")}), "");
  CHECK_EQ(read(file), "{}");
  CHECK_EQ(read(path("g")), "{}");
  CHECK_EQ(output({"-create", "xml1", "-"}), wrap("<dict/>\n"));
  CHECK_EQ(output({"-create", "raw", "-"}), "\n\n");
  // -o is ignored.
  CHECK_EQ(output({"-create", "raw", "-o", path("o"), file}), "");
  CHECK_EQ(read(file), "");
  std::string content;
  CHECK(!ut::readFile(path("o"), content));
}
