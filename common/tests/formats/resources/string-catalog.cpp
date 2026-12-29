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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// String catalogs (formats/resources/string-catalog.h). The expected tables
// are the files that "xcrun xcstringstool compile" of Xcode 27.3 wrote for
// these catalogs, and its messages.

#include <algorithm>
#include <string>
#include <vector>

#include "common/formats/resources/string-catalog.h"
#include "test-framework/test.h"

namespace {

// {a: x, b: {c: y}} with the keys sorted.
std::string dump(const plist::Value &value) {
  if (!value.isDict())
    return value.string;

  std::vector<std::string> keys = value.keys;
  std::sort(keys.begin(), keys.end());
  std::string out = "{";

  for (const std::string &key : keys) {
    if (out.size() > 1)
      out += ", ";

    out += key + ": " + dump(value[key.c_str()]);
  }

  return out + "}";
}

// The tables of the catalog with these strings, one line for each file.
std::string compile(const std::string &strings) {
  std::vector<resources::LanguageTables> tables;
  std::vector<std::string> warnings;
  std::string error;

  if (!resources::compileStringCatalog(
          "{\"sourceLanguage\": \"en\", \"version\": \"1.0\", \"strings\": " +
              strings + "}",
          tables, warnings, error))
    return "error: " + error;

  std::string out;

  for (const std::string &warning : warnings)
    out += "warning: " + warning + "\n";

  for (const resources::LanguageTables &table : tables) {
    if (table.strings.size())
      out += table.folder + " strings " + dump(table.strings) + "\n";

    if (table.stringsDict.size())
      out += table.folder + " stringsdict " + dump(table.stringsDict) + "\n";
  }

  return out;
}

std::string unit(const std::string &value,
                 const std::string &state = "translated") {
  return "{\"stringUnit\": {\"state\": \"" + state + "\", \"value\": \"" +
         value + "\"}}";
}

std::string plural(const std::string &one, const std::string &other) {
  return "{\"variations\": {\"plural\": {\"one\": " + unit(one) +
         ", \"other\": " + unit(other) + "}}}";
}

std::string german(const std::string &localization) {
  return "{\"k\": {\"localizations\": {\"de\": " + localization + "}}}";
}

std::string rule(const std::string &type, const std::string &categories) {
  return "{NSStringFormatSpecTypeKey: NSStringPluralRuleType, "
         "NSStringFormatValueTypeKey: " + type + ", " + categories + "}";
}

} // unnamed namespace

TEST("languages and states") {
  CHECK_EQ(compile("{\"Hello\": {\"localizations\": {"
                   "\"de\": " + unit("Hallo") + ", "
                   "\"fr\": " + unit("Salut", "needs_review") + ", "
                   "\"it\": " + unit("Ciao", "new") + ", "
                   "\"Base\": " + unit("B") + ", "
                   "\"pt-BR\": " + unit("") + "}}}"),
           "base.lproj strings {Hello: B}\n"
           "de.lproj strings {Hello: Hallo}\n"
           "fr.lproj strings {Hello: Salut}\n"
           "it.lproj strings {Hello: Ciao}\n"
           "pt-BR.lproj strings {Hello: }\n");

  CHECK_EQ(compile("{}"), "");
  CHECK_EQ(compile("{\"a\": {}, \"b\": {\"comment\": \"c\"}, "
                   "\"c\": {\"shouldTranslate\": false}}"),
           "");
}

TEST("the source language") {
  // A new string is left out, unless it was added by hand. Without a
  // localization, a string added by hand is its own text.
  std::string strings = "{";
  const struct {
    const char *key;
    const char *state;
    const char *value;
  } rows[] = {{"a", "", "new"},
              {"b", "manual", "new"},
              {"c", "migrated", "new"},
              {"d", "extracted_with_value", "new"},
              {"e", "stale", "stale"}};

  for (const auto &row : rows)
    strings += std::string("\"") + row.key +
               "\": {\"extractionState\": \"" + row.state +
               "\", \"localizations\": {\"en\": " +
               unit(row.key, row.value) + "}}, ";

  strings += "\"m\": {\"extractionState\": \"manual\"}, "
             "\"s\": {\"extractionState\": \"stale\"}, "
             "\"t\": {\"extractionState\": \"manual\", "
             "\"shouldTranslate\": false}}";
  CHECK_EQ(compile(strings),
           "en.lproj strings {b: b, c: c, e: e, m: m, t: t}\n");
}

TEST("plural variations") {
  CHECK_EQ(compile(german(plural("%lld file", "%lld files"))),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: %#@value@, "
           "value: " +
               rule("lld", "one: %lld file, other: %lld files") + "}}\n");
  // The number is the second argument: every specifier gets its number.
  CHECK_EQ(compile(german(plural("%@ has %lld", "%@ has %lld things"))),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: "
           "%2$#@value@, value: " +
               rule("lld", "one: %1$@ has %2$lld, "
                           "other: %1$@ has %2$lld things") +
               "}}\n");
  CHECK_EQ(compile(german(plural("%2$d x %1$@", "%2$d y %1$@"))),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: "
           "%2$#@value@, value: " +
               rule("d", "one: %2$d x %1$@, other: %2$d y %1$@") + "}}\n");
  // Flags, width and precision are not part of the type; %% is text.
  CHECK_EQ(compile(german(plural("100%% %5.2f", "b"))),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: %#@value@, "
           "value: " +
               rule("f", "one: 100%% %5.2f, other: b") + "}}\n");

  // A number at two places: the texts are kept, with a warning.
  CHECK_EQ(compile(german(plural("%lld of %lld", "%lld"))),
           "warning: Cannot reliably infer argument number for plural "
           "variation because %lld is used in multiple positions. Use an "
           "explicit substitution instead. (de: k)\n"
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: %#@value@, "
           "value: " +
               rule("lld", "one: %lld of %lld, other: %lld") + "}}\n");

  CHECK_CONTAINS(compile(german(plural("one", "%@ many"))),
                 "error: Plural variation requires referencing the number in "
                 "the string.");
  CHECK_CONTAINS(compile(german(plural("%d", "%lld"))),
                 "error: Cannot infer format specifier for string group "
                 "because more than one numerical specifier was found (de: k)");
}

TEST("substitutions") {
  const std::string plurals = "\"variations\": {\"plural\": {\"other\": " +
                              unit("%arg files %%arg") + "}}";
  CHECK_EQ(compile(german(
               "{\"stringUnit\": {\"value\": \"%#@b@ and %@\"}, "
               "\"substitutions\": {\"b\": {\"argNum\": 2, "
               "\"formatSpecifier\": \"lld\", " +
               plurals + "}}}")),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: "
           "%2$#@b@ and %@, b: " +
               rule("lld", "other: %2$lld files %%arg") + "}}\n");
  CHECK_EQ(compile(german("{\"stringUnit\": {\"value\": \"%#@b@\"}, "
                          "\"substitutions\": {\"b\": {"
                          "\"formatSpecifier\": \"d\", " +
                          plurals + "}}}")),
           "de.lproj stringsdict {k: {NSStringLocalizedFormatKey: %#@b@, b: " +
               rule("d", "other: %d files %%arg") + "}}\n");
}

TEST("device variations") {
  CHECK_EQ(compile(german("{\"variations\": {\"device\": {"
                          "\"iphone\": " + unit("Tap") + ", "
                          "\"mac\": " + plural("%d a", "%d b") + ", "
                          "\"other\": " + unit("Press") + "}}}")),
           "de.lproj strings {k: Press}\n"
           "de.lproj stringsdict {k: {NSStringDeviceSpecificRuleType: "
           "{iphone: Tap, mac: {NSStringLocalizedFormatKey: %#@value@, "
           "value: " +
               rule("d", "one: %d a, other: %d b") + "}}}}\n");
  CHECK_EQ(compile(german("{\"variations\": {\"device\": {\"other\": " +
                          unit("o") + "}}}")),
           "de.lproj strings {k: o}\n"
           "de.lproj stringsdict {k: {NSStringDeviceSpecificRuleType: {}}}\n");
  CHECK_EQ(compile(german("{\"variations\": {\"device\": {\"other\": " +
                          plural("%d a", "%d b") + "}}}")),
           "error: Fallback value cannot be further varied (de: "
           "k|==|device.other)");
}

TEST("width variations, and others") {
  CHECK_EQ(compile(german("{\"variations\": {\"width\": {\"1\": " +
                          unit("v") + "}}}")),
           "de.lproj stringsdict {k: {NSStringVariableWidthRuleType: "
           "{1: v}}}\n");
  CHECK_EQ(compile(german("{\"variations\": {\"gender\": {}}}")),
           "warning: this kind of variation is not supported, the string is "
           "left out (de: k)\n");
}

TEST("catalogs that are rejected") {
  CHECK_EQ(compile(german("{}")),
           "error: Missing required key 'stringUnit' inside 'strings' -> 'k' "
           "-> 'localizations' -> 'de'");

  std::vector<resources::LanguageTables> tables;
  std::vector<std::string> warnings;
  std::string error;
  CHECK(!resources::compileStringCatalog("{", tables, warnings, error));
  CHECK_CONTAINS(error, "in the correct format");
  CHECK(!resources::compileStringCatalog("{\"strings\": {}}", tables, warnings,
                                         error));
  CHECK_EQ(error, "Missing required key 'sourceLanguage'");
  CHECK(!resources::compileStringCatalog("{\"sourceLanguage\": \"en\", "
                                         "\"strings\": {}}",
                                         tables, warnings, error));
  CHECK_EQ(error, "Missing required key 'version'");
  // "strings" without keys.
  CHECK(!resources::compileStringCatalog(
      "{\"sourceLanguage\": \"en\", \"strings\": [5], \"version\": 1}", tables,
      warnings, error));
  CHECK_CONTAINS(error, "in the correct format");
  // The language names folders.
  CHECK_CONTAINS(compile("{\"k\": {\"localizations\": {\"../x\": " +
                         unit("v") + "}}}"),
                 "error: invalid language");
}
