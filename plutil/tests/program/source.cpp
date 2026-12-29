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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

// -convert swift and objc. Expected values are those of plutil of macOS 27
// (measured with inputs like these), except for escapes and numbers where
// Apple's literals do not compile or lose precision.

#include <string>

#include <unistd.h>

#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::checkFailure;
using harness::output;
using harness::path;
using harness::read;
using harness::wrap;
using harness::write;

namespace {

// The literal of an XML value, without the lines around it.
std::string literal(const std::string &format, const std::string &body) {
  const std::string out = output({"-convert", format, "-o", "-", "-"},
                                 wrap(body + "\n"));
  const size_t start = out.find(" = ") + 3;
  return out.substr(start, out.size() - start -
                               (format == "objc" ? 2u : 1u));
}

bool exists(const std::string &file) {
  return access(file.c_str(), F_OK) == 0;
}

const std::string Attribute = "__attribute__((visibility(\"hidden\")))\n";

} // unnamed namespace

TEST("plutil: Swift literals") {
  CHECK_EQ(output({"-convert", "swift", "-o", "-", "-"},
                  "{\"b\":[1,[]],\"a\":{}}"),
           "/// Generated from -\n"
           "let _ : [String : Any] = [\n"
           "    \"a\" : [\n    ],\n"
           "    \"b\" : [\n        1,\n        [\n        ],\n    ],\n"
           "]\n");
  CHECK_EQ(literal("swift", "<true/>"), "true");
  CHECK_EQ(literal("swift", "<real>0.1</real>"), "0.100000");
  CHECK_EQ(literal("swift", "<real>-inf</real>"), "-inf");
  CHECK_EQ(literal("swift", "<real>-2.5e-7</real>"), "-2.5e-07");
  CHECK_EQ(literal("swift", "<integer>18446744073709551615</integer>"),
           "18446744073709551615");
  CHECK_EQ(literal("swift", "<data>AAEC</data>"),
           "Data(bytes: [0x00,0x01,0x02,])");
  CHECK_EQ(literal("swift", "<data></data>"), "Data(bytes: [])");
  CHECK_EQ(literal("swift", "<date>2001-01-02T00:00:00Z</date>"),
           "Date(timeIntervalSinceReferenceDate: 86400.0)");
  CHECK_EQ(literal("swift", "<string>a\t\"\\&#13;\n</string>"),
           "\"a\\t\\\"\\\\\\r\\n\"");
}

TEST("plutil: control characters in Swift and Objective-C strings") {
  // A tab, U+0001, U+001F and U+007F, then the C1 controls U+0080 and U+009F.
  const std::string text = "&#9;&#1;&#31;&#127;&#128;&#159;";
  const std::string string = "<string>" + text + "</string>";
  const std::string dict = "<dict><key>" + text + "</key>" + string + "</dict>";
  const std::string array = "<array>" + string + "</array>";
  const std::string swift =
      "\"\\t\\u{1}\\u{1f}\\u{7f}\xc2\x80\xc2\x9f\"";
  const std::string objc = "@\"\t\x01\x1f\x7f\xc2\x80\xc2\x9f\"";

  CHECK_EQ(literal("swift", string), swift);
  CHECK_EQ(literal("swift", dict),
           "[\n    " + swift + " : " + swift + ",\n]");
  CHECK_EQ(literal("swift", array), "[\n    " + swift + ",\n]");
  CHECK_EQ(literal("objc", string), objc);
  CHECK_EQ(literal("objc", dict), "@{\n    " + objc + " : " + objc + ",\n}");
}

TEST("plutil: the type of a Swift collection") {
  const auto type = [](const std::string &json) {
    const std::string out =
        output({"-convert", "swift", "-o", "-", "-"}, json);
    const size_t start = out.find("let _") + 5;
    return out.substr(start, out.find(" = ") - start);
  };

  CHECK_EQ(type("{\"a\":1,\"b\":2}"), "");
  CHECK_EQ(type("{\"a\":1,\"b\":2.5}"), " : [String : Any]");
  CHECK_EQ(type("[true,false]"), "");
  CHECK_EQ(type("[[],[1]]"), "");
  CHECK_EQ(type("[1,\"a\"]"), " : [Any]");
  CHECK_EQ(type("[[1,\"a\"]]"), "");
}

TEST("plutil: Objective-C literals") {
  CHECK_EQ(output({"-convert", "objc", "-o", "-", "-"},
                  "{\"b\":[1,true],\"a\\\"\":\"x\\ny\"}"),
           "/// Generated from -\n" + Attribute +
               "NSDictionary * const _ = @{\n"
               "    @\"a\\\"\" : @\"x\\ny\",\n"
               "    @\"b\" : @[\n        @1,\n        @YES,\n    ],\n"
               "};\n");
  CHECK_EQ(literal("objc", "<real>2</real>"), "@2.000000");

  for (const char *body :
       {"<data></data>", "<date>2001-01-02T00:00:00Z</date>",
        "<array><data></data></array>"})
    checkFailure({"-convert", "objc", "-o", "-", "-"},
                 "<stdin>: Input contains an object that cannot be "
                 "represented in Obj-C literal syntax\n",
                 wrap(body));
}

TEST("plutil: the variable of the file name") {
  const auto name = [](const std::string &file) {
    const std::string input = write(file, "<true/>");
    const std::string out = output({"-convert", "swift", "-o", "-", input});
    const size_t start = out.find("let ") + 4;
    CHECK_EQ(out.find("/// Generated from " + file + "\n"), 0u);
    return out.substr(start, out.find(" = ") - start);
  };

  CHECK_EQ(name("my file-1.plist"), "my_file_1");
  CHECK_EQ(name("a.b.plist"), "a.b");
  CHECK_EQ(name(".hidden"), ".hidden");
  CHECK_EQ(name("x+y=z!$.plist"), "xyz!");
  CHECK_EQ(name("9\xc3\xbc\xf0\x9f\x98\x80\xc2\xa7.plist"),
           "9\xc3\xbc\xc2\xa7");
}

TEST("plutil: the files of Swift and Objective-C") {
  const std::string input = write("a.plist", "<string>x</string>");
  CHECK_EQ(output({"-convert", "swift", "-e", "ext", input}), "");
  CHECK_EQ(read(path("a.swift")),
           "/// Generated from a.plist\nlet a = \"x\"\n");

  CHECK_EQ(output({"-convert", "objc", input}), "");
  CHECK_EQ(read(path("a.m")),
           "#import \"a.h\"\n\n/// Generated from a.plist\n" + Attribute +
               "NSString * const a = @\"x\";\n");
  CHECK(!exists(path("a.h")));

  CHECK_EQ(output({"-convert", "objc", "-header", "-o", path("b.m"), input}),
           "");
  CHECK_EQ(read(path("b.h")), "#import <Foundation/Foundation.h>\n\n"
                              "/// Generated from a.plist\n" +
                                  Attribute + "extern NSString * const a;\n");
  CHECK_EQ(read(path("b.m")).find("#import \"b.h\"\n"), 0u);
}

TEST("plutil: a header that would overwrite the source") {
  const std::string input = write("noext", "<true/>");

  for (const std::string &destination : {input, path("x.h"), path("y")}) {
    checkFailure({"-convert", "objc", "-header", "-o", destination, input},
                 input + ": -header needs an output name with an extension "
                         "other than .h\n");
  }

  CHECK_EQ(read(input), "<true/>");
  CHECK(!exists(path("y")));
  checkFailure({"-convert", "swift", "-header", input},
               "-header is only valid for objc literal conversions.\n");
}

TEST("plutil: -create swift and objc") {
  CHECK_EQ(output({"-create", "swift", "-"}),
           "/// Generated from -\nlet - = [\n    ]");
  CHECK_EQ(output({"-create", "objc", "-"}),
           "/// Generated from -\n" + Attribute +
               "NSDictionary * const _ = @{\n};");
}
