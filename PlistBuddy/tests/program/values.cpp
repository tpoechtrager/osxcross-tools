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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

// The values of Add and Set and the dates of Print. Expected values are those
// of PlistBuddy of macOS 27 (measured with inputs like these).

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <time.h>

#include "harness/run.h"
#include "test-framework/test.h"

using harness::Run;
using harness::runCommands;
using harness::wrap;

namespace {

typedef std::vector<std::pair<std::string, std::string>> Values;

// The element that Add stores, or the output.
std::string add(const std::string &type, const std::string &text) {
  const Run run = runCommands({"Add :k " + type + " " + text},
                              wrap("<dict/>\n"));
  const size_t start = run.file.find("</key>\n\t");

  if (start == std::string::npos)
    return run.out;

  return run.file.substr(start + 8,
                         run.file.find("\n</dict>") - start - 8);
}

void checkValues(const std::string &type, const std::string &element,
                 const Values &values) {
  for (const auto &value : values)
    CHECK_EQ(add(type, value.first),
             "<" + element + ">" + value.second + "</" + element + ">");
}

} // unnamed namespace

TEST("PlistBuddy: integers and reals") {
  checkValues("integer", "integer",
              {{"-5", "-5"}, {"+5", "5"}, {"5abc", "5"}, {"010", "10"},
               {"1.5", "1"}, {"0x10", "0"}, {"", "0"}, {"5 6", "5"},
               {"\"7\"", "7"}, {"9223372036854775808", "9223372036854775807"},
               {"-9223372036854775809", "-9223372036854775808"}});
  CHECK_EQ(add("integer", "abc"), "Unrecognized Integer Format\n");
  CHECK_EQ(runCommands({"Add :n integer abc"}, wrap("<dict/>\n")).status, 0);

  // A real is kept with the precision of a float.
  checkValues("REAL", "real",
              {{"1.5", "1.5"}, {"0.1", "0.10000000149011612"},
               {"1e100", "+infinity"}, {"nan", "nan"}, {"0x1p3", "8"},
               {"1,5", "1"}, {"-0.0", "0.0"}, {"", "0.0"}});
  CHECK_EQ(add("real", "abc"), "Unrecognized Real Format\n");
}

TEST("PlistBuddy: booleans and data") {
  for (const char *text : {"true", "TRUE", "yes", "1"})
    CHECK_EQ(add("bool", text), "<true/>");

  for (const char *text : {"false", "0", "y", "2", "true x", ""})
    CHECK_EQ(add("bool", text), "<false/>");

  CHECK_EQ(add("data", "a\\nb"), "<data>\n\tYQpi\n\t</data>");
  CHECK_EQ(add("data", "\"x y\""), "<data>\n\teCB5\n\t</data>");
  CHECK_EQ(add("dict", "x"), "<dict/>");
}

TEST("PlistBuddy: dates") {
  setenv("TZ", "UTC", 1);
  tzset();

  const Values dates = {
      {"Thu Feb 29 12:34:56 UTC 2024", "2024-02-29T12:34:56Z"},
      {"Mon Feb 29 12:34:56 GMT 2024", "2024-02-29T12:34:56Z"},
      {"Thu Feb 30 00:00:00 UTC 2024", "2024-03-01T00:00:00Z"},
      {"Thu Jan 1 00:00:00 UTC 1900", "1900-01-01T00:00:00Z"},
      {"Sat Jan 1 00:00:00 UTC 10000", "1000-01-01T00:00:00Z"},
      {"02/29/2024 12:34:56", "2020-02-29T00:00:00Z"}};
  checkValues("date", "date", dates);

  for (const char *text :
       {"Thu Feb 29 12:34:56 CET 2024", "Thu Feb 29 12:34:56 +0100 2024",
        "2024-02-29T12:34:56Z", "Feb 29 2024", "now", ""})
    CHECK_EQ(add("date", text), "Unrecognized Date Format\n");

  // Set only reports the wrong form.
  const std::string file =
      wrap("<dict>\n\t<key>k</key>\n\t<date>2000-01-01T00:00:00Z</date>\n"
           "</dict>\n");
  const Run run = runCommands({"Set :k now", "Print :k"}, file);
  CHECK_EQ(run.status, 0);
  CHECK_EQ(run.out,
           "Unrecognized Date Format\nSat Jan 01 00:00:00 UTC 2000\n");

  // Without UTC or GMT, the time is local.
  setenv("TZ", "Europe/Vienna", 1);
  tzset();
  CHECK_EQ(add("date", "Thu Feb 29 12:34:56 2024"),
           "<date>2024-02-29T11:34:56Z</date>");
  CHECK_EQ(runCommands({"Print :k"}, file).out,
           "Sat Jan 01 01:00:00 CET 2000\n");
  setenv("TZ", "UTC", 1);
  tzset();
}

TEST("PlistBuddy: printed values") {
  const std::string file = wrap(
      "<dict><key>i</key><integer>18446744073709551615</integer>"
      "<key>r</key><real>0.1</real><key>b</key><false/>"
      "<key>x</key><data>aGk=</data></dict>\n");
  CHECK_EQ(runCommands({"Print"}, file).out,
           "Dict {\n    i = -1\n    r = 0.100000\n    b = false\n"
           "    x = hi\n}\n");
}
