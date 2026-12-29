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

// -insert, -replace, -remove, -extract and -type. Expected values are those
// of plutil of macOS 27 (measured with inputs like these), except for invalid
// dates, where it crashes, and the texts of parse errors.

#include <string>
#include <vector>

#include "harness/run.h"
#include "test-framework/test.h"

using harness::checkFailure;
using harness::output;
using harness::path;
using harness::read;
using harness::run;
using harness::wrap;
using harness::write;

namespace {

const char *const Base =
    "{\"s\":\"v\",\"arr\":[0,1,2],\"d\":{\"k\":1}}";

// The JSON of Base after an edit, or the message.
std::string edit(std::vector<std::string> args,
                 const std::string &input = Base) {
  args.insert(args.end(), {"-o", "-", "-"});
  return output(args, input);
}

void checkEditFailure(std::vector<std::string> args,
                      const std::string &message,
                      const std::string &input = Base) {
  args.insert(args.end(), {"-o", "-", "-"});
  checkFailure(args, "<stdin>: " + message + "\n", input);
}

// The XML of a value added to an empty dictionary, without the key.
std::string value(const std::string &type, const std::string &text) {
  const std::string out = output({"-insert", "k", type, text, "-o", "-", "-"},
                                 wrap("<dict/>\n"));
  const size_t start = out.find("</key>\n\t") + 8;
  return out.substr(start, out.find("\n</dict>") - start);
}

} // unnamed namespace

TEST("plutil: values of -insert") {
  for (const char *text : {"YES", "yes", "true", "TRUE"})
    CHECK_EQ(value("-bool", text), "<true/>");

  for (const char *text : {"1", "NO", "false", "abc", ""})
    CHECK_EQ(value("-bool", text), "<false/>");

  const std::vector<std::pair<std::string, std::string>> integers = {
      {"-5", "-5"}, {"+5", "5"}, {" 5", "5"}, {"5abc", "5"}, {"010", "10"},
      {"1.5", "1"}, {"0x10", "0"}, {"abc", "0"}, {"", "0"},
      {"9223372036854775807", "9223372036854775807"},
      {"-9223372036854775808", "-9223372036854775808"},
      {"-9223372036854775809", "-9223372036854775808"},
      {"18446744073709551616", "9223372036854775807"}};

  for (const auto &number : integers)
    CHECK_EQ(value("-integer", number.first),
             "<integer>" + number.second + "</integer>");

  const std::vector<std::pair<std::string, std::string>> reals = {
      {"1.5", "1.5"}, {"0.1", "0.10000000000000001"}, {"1e100", "1e+100"},
      {"-0.0", "0.0"}, {"1,5", "1"}, {" 1", "1"}, {"5abc", "5"},
      {"inf", "0.0"}, {"nan", "0.0"}, {"0x1p3", "0.0"}, {"", "0.0"}};

  for (const auto &number : reals)
    CHECK_EQ(value("-float", number.first),
             "<real>" + number.second + "</real>");

  CHECK_EQ(value("-string", "<x>"), "<string>&lt;x&gt;</string>");
  CHECK_EQ(value("-string", "-x"), "<string>-x</string>");
  CHECK_EQ(value("-date", "2024-02-30T00:00:00Z"),
           "<date>2024-03-01T00:00:00Z</date>");
  CHECK_EQ(value("-data", "A A E C"), "<data>\n\tAAEC\n\t</data>");
  CHECK_EQ(value("-data", "!!!!"), "<data>\n\t</data>");
  CHECK_EQ(value("-xml", "<integer>3</integer>"), "<integer>3</integer>");
  CHECK_EQ(value("-xml", "<plist><integer>3</integer></plist>"),
           "<integer>3</integer>");
  CHECK_EQ(value("-xml", "x"), "<string>x</string>");
  CHECK_EQ(value("-json", "1.5"), "<real>1.5</real>");
  CHECK_EQ(value("-json", "18446744073709551615"),
           "<integer>18446744073709551615</integer>");
}

TEST("plutil: values of -insert that are refused") {
  const std::string file = write("f", wrap("<dict/>\n"));
  const std::string content = read(file);

  for (const char *text : {"2024-02-29", "2024-02-29T12:34:56+01:00",
                           "2024-02-29T12:34:56.5Z", "abc", ""})
    checkFailure({"-insert", "k", "-date", text, file},
                 "Invalid date argument\n");

  for (const char *text : {"AAE", "abc"})
    checkFailure({"-insert", "k", "-data", text, file},
                 "Invalid base64 data in argument\n");

  const harness::Result xml = run({"-insert", "k", "-xml", "<string>x", file});
  CHECK_EQ(xml.status, 1);
  CHECK_EQ(xml.err.find("Unable to parse xml property list: "), 0u);

  const harness::Result json = run({"-insert", "k", "-json", "{bad", file});
  CHECK_EQ(json.status, 1);
  CHECK_EQ(json.err.find("Unable to parse JSON: "), 0u);

  checkFailure({"-insert", "k", "-json", "null", file},
               file + ": Invalid object in plist for property list format\n");
  checkFailure({"-insert", "k", "-dict", file},
               "Unknown insert or replace type -dict\n");
  checkFailure({"-insert", "k", "-int", "1", file},
               "Unknown insert or replace type -int\n");
  checkFailure({"-insert", "k", "-append", "-string", "x", file},
               "Unknown insert or replace type -append\n");
  CHECK_EQ(read(file), content);
}

TEST("plutil: -insert") {
  CHECK_EQ(edit({"-insert", "new", "-string", "N"}),
           "{\"s\":\"v\",\"arr\":[0,1,2],\"d\":{\"k\":1},\"new\":\"N\"}");
  CHECK_EQ(edit({"-insert", "arr.1", "-string", "N"}, "{\"arr\":[0,1]}"),
           "{\"arr\":[0,\"N\",1]}");
  CHECK_EQ(edit({"-insert", "arr.2", "-bool", "YES"}, "{\"arr\":[0,1]}"),
           "{\"arr\":[0,1,true]}");
  CHECK_EQ(edit({"-insert", "d.", "-integer", "2"}, "{\"d\":{}}"),
           "{\"d\":{\"\":2}}");
  CHECK_EQ(edit({"-insert", "a\\.b", "-array"}, "{\"z\":0}"),
           "{\"z\":0,\"a.b\":[]}");
  CHECK_EQ(edit({"-insert", "arr", "-dictionary", "-append"}, "{\"arr\":[0]}"),
           "{\"arr\":[0,{}]}");
  CHECK_EQ(edit({"-insert", "new", "-string", "N", "-append"},
                "{\"z\":0}"),
           "{\"z\":0,\"new\":\"N\"}");
  CHECK_EQ(edit({"-insert", "0", "-string", "x"}, "[true]"), "[\"x\",true]");

  checkEditFailure({"-insert", "s", "-string", "N"},
                   "Value already exists at key path s");
  checkEditFailure({"-insert", "d.k", "-string", "N"},
                   "Value already exists at key path d.k");
  checkEditFailure({"-insert", "arr.4", "-string", "N"},
                   "Index 4 out of bounds in array at key path arr.4");
  checkEditFailure({"-insert", "arr.-1", "-string", "N"},
                   "Index -1 out of bounds in array at key path arr.-1");
  checkEditFailure({"-insert", "arr.x", "-string", "N"},
                   "Unable to insert value at key path arr.x");
  checkEditFailure({"-insert", "s.y", "-string", "N"},
                   "Unable to insert value at key path s.y");
  checkEditFailure({"-insert", "x.y.z", "-string", "N"},
                   "Key path not found x.y.z");
  checkEditFailure({"-insert", ".new", "-string", "N"},
                   "Key path not found .new");
  checkEditFailure({"-insert", "d", "-string", "N", "-append"},
                   "Appending to a non-array at key path d");
  checkEditFailure({"-insert", "", "-string", "N", "-append"},
                   "Unable to insert value at key path ", "[true]");
}

TEST("plutil: -replace and -remove") {
  CHECK_EQ(edit({"-replace", "s", "-integer", "9"}, "{\"s\":\"v\"}"),
           "{\"s\":9}");
  CHECK_EQ(edit({"-replace", "new", "-string", "N"}, "{\"z\":0}"),
           "{\"z\":0,\"new\":\"N\"}");
  // An array member is inserted, not replaced.
  CHECK_EQ(edit({"-replace", "arr.0", "-string", "N"}, "{\"arr\":[0]}"),
           "{\"arr\":[\"N\",0]}");
  CHECK_EQ(edit({"-replace", "arr", "-string", "N", "-append"},
                "{\"arr\":[0]}"),
           "{\"arr\":\"N\"}");
  checkEditFailure({"-replace", "arr.4", "-string", "N"},
                   "Index 4 out of bounds in array at key path arr.4");

  CHECK_EQ(edit({"-remove", "arr.1"}),
           "{\"s\":\"v\",\"arr\":[0,2],\"d\":{\"k\":1}}");
  CHECK_EQ(edit({"-remove", "d.k"}),
           "{\"s\":\"v\",\"arr\":[0,1,2],\"d\":{}}");

  for (const char *key : {"zz", "arr.3", "x.y", "s.y", ""})
    checkEditFailure({"-remove", key},
                     std::string("No value to remove at key path ") + key);
}

TEST("plutil: edits keep the format of the file") {
  const std::string xml = write("x", wrap("<dict/>\n"));
  CHECK_EQ(output({"-insert", "k", "-integer", "1", xml}), "");
  CHECK_EQ(read(xml),
           wrap("<dict>\n\t<key>k</key>\n\t<integer>1</integer>\n</dict>\n"));

  const std::string json = write("j", "{\n  \"a\" : 1\n}\n");
  CHECK_EQ(output({"-replace", "b", "-bool", "NO", json}), "");
  CHECK_EQ(read(json), "{\"a\":1,\"b\":false}");

  const std::string binary = path("b");
  CHECK_EQ(output({"-convert", "binary1", "-o", binary, xml}), "");
  CHECK_EQ(output({"-remove", "k", binary}), "");
  CHECK_EQ(read(binary).compare(0, 8, "bplist00"), 0);
  CHECK_EQ(output({"-extract", "k", "raw", "-o", "-", xml}), "1\n");

  const std::string openStep = write("o", "{a=b;}");
  checkFailure({"-insert", "k", "-integer", "1", openStep},
               openStep + ": Conversion to OpenStep format is not supported\n");
  CHECK_EQ(read(openStep), "{a=b;}");

  checkFailure({"-insert", "k", "-date", "2000-01-01T00:00:00Z", json},
               json + ": Invalid object in plist for JSON format\n");
}

// "{}" is also an OpenStep property list, which cannot be written.
TEST("plutil: edits of JSON that is OpenStep too") {
  checkEditFailure({"-insert", "k", "-integer", "1"},
                   "Conversion to OpenStep format is not supported", "{}");
}

TEST("plutil: edits of several files and with -e") {
  const std::string a = write("a", "{\"z\":0}");
  const std::string b = write("b", "[]");
  checkFailure({"-insert", "k", "-integer", "1", b, a},
               b + ": Unable to insert value at key path k\n");
  CHECK_EQ(read(a), "{\"z\":0,\"k\":1}");

  CHECK_EQ(output({"-remove", "k", "-e", "new", a}), "");
  CHECK_EQ(read(path("a.new")), "{\"z\":0}");
  CHECK_EQ(read(a), "{\"z\":0,\"k\":1}");
}

TEST("plutil: -extract and -type") {
  const std::string file =
      write("f", "{\"s\":\"x\",\"d\":{\"b\":1,\"a\":[1.5,true]},\"a.b\":2}");
  const auto extract = [&file](const std::string &key,
                               const std::string &format) {
    return output({"-extract", key, format, "-o", "-", file});
  };

  CHECK_EQ(extract("s", "raw"), "x\n");
  CHECK_EQ(extract("d", "raw"), "a\nb\n");
  CHECK_EQ(extract("d.a", "raw"), "2\n");
  CHECK_EQ(extract("d.a.00", "raw"), "1.500000\n");
  CHECK_EQ(extract("d.a.+1", "raw"), "true\n");
  CHECK_EQ(extract("a\\.b", "raw"), "2\n");
  CHECK_EQ(extract("d.a", "json"), "[1.5,true]");
  CHECK_EQ(extract("s", "xml1"), wrap("<string>x</string>\n"));
  CHECK_EQ(output({"-extract", "s", "raw", "-n", file}), "x");
  CHECK_EQ(output({"-type", "d", file}), "dictionary\n");
  CHECK_EQ(output({"-type", "d.a.0", "-n", file}), "float");
  CHECK_EQ(output({"-type", "d.a.1", "-expect", "bool", file}), "bool\n");

  CHECK_EQ(output({"-extract", "s", "raw", "-o", path("o"), file}), "");
  CHECK_EQ(read(path("o")), "x");

  const std::string missing = file + ": Could not extract value, error: No "
                                     "value at that key path or invalid key "
                                     "path: ";

  for (const char *key : {"nokey", "", "d.", ".d", "d..a", "d.a.2", "d.a.-1",
                          "d.a. 0", "s.x", "a.b", "d.a.@count"}) {
    checkFailure({"-extract", key, "raw", file}, missing + key + "\n");
    checkFailure({"-type", key, "-s", file}, missing + key + "\n");
  }

  checkFailure({"-extract", "s", "raw", "-expect", "integer", file},
               file + ": Value at [s] expected to be integer but is string\n");
  checkFailure({"-type", "s", "-expect", "bool", file},
               file + ": Value at [s] expected to be boolean but is string\n");
  checkFailure({"-type", "s", "-expect", "real", file},
               "-expect type [real] not valid.\n");
  checkFailure({"-extract", "s", "xml2", file},
               "Unknown format specifier: xml2\n");
  checkFailure({"-extract", "s", "json", file},
               file + ": Invalid object in plist for JSON format\n");
}

TEST("plutil: -extract writes the input") {
  const std::string file = write("f", "{\"d\":{\"a\":1}}");
  CHECK_EQ(output({"-extract", "d", "json", file}), "");
  CHECK_EQ(read(file), "{\"a\":1}");
  CHECK_EQ(output({"-extract", "a", "raw", file}), "1\n");
  CHECK_EQ(read(file), "{\"a\":1}");
}

TEST("plutil: raw files have no line break, new ones have") {
  const std::string file = write("f", "<string>x</string>");
  CHECK_EQ(output({"-convert", "raw", file}), "");
  CHECK_EQ(read(file), "x");
  CHECK_EQ(output({"-create", "raw", file}), "");
  CHECK_EQ(read(file), "\n");
}
