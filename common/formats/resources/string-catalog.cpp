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

#include "common/formats/resources/string-catalog.h"

#include <cstddef>
#include <map>
#include <set>

#include "common/base/json/json.h"
#include "common/base/util/text.h"

namespace resources {
namespace {

// A printf format specifier at [begin, end) of a string.
struct Specifier {
  size_t begin;
  size_t end;
  size_t afterPercent; // where "n$" goes, if it is missing
  int position;        // the argument, counted from 1
  bool isPositional;
  std::string type;    // length and conversion, such as "lld"

  bool isNumber() const {
    return std::string("diouxXfFeEgGaA").find(type.back()) !=
           std::string::npos;
  }
};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

std::vector<Specifier> findSpecifiers(const std::string &text) {
  std::vector<Specifier> found;
  int next = 1;

  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '%')
      continue;

    if (i + 1 < text.size() && text[i + 1] == '%') {
      ++i;
      continue;
    }

    Specifier spec;
    spec.begin = i;
    spec.afterPercent = i + 1;
    spec.isPositional = false;
    spec.position = 0;
    size_t p = i + 1;
    size_t digits = p;

    while (digits < text.size() && isDigit(text[digits]))
      ++digits;

    if (digits > p && digits < text.size() && text[digits] == '$') {
      for (size_t k = p; k < digits && spec.position < 1000; ++k)
        spec.position = spec.position * 10 + (text[k] - '0');

      spec.isPositional = true;
      p = digits + 1;
    }

    while (p < text.size() && std::string("-+ #0'").find(text[p]) !=
                                  std::string::npos)
      ++p;

    while (p < text.size() && (isDigit(text[p]) || text[p] == '*' ||
                               text[p] == '.'))
      ++p;

    const size_t length = p;

    while (p < text.size() &&
           std::string("hlqLzjt").find(text[p]) != std::string::npos)
      ++p;

    if (p >= text.size() ||
        std::string("diouxXfFeEgGaAcsp@").find(text[p]) == std::string::npos)
      continue;

    spec.end = p + 1;
    spec.type = text.substr(length, spec.end - length);

    if (!spec.isPositional)
      spec.position = next++;

    found.push_back(spec);
    i = p;
  }

  return found;
}

// Gives every specifier without "n$" the number of its argument.
std::string makePositional(const std::string &text) {
  const std::vector<Specifier> specs = findSpecifiers(text);
  std::string out = text;

  for (size_t i = specs.size(); i-- > 0;) {
    if (!specs[i].isPositional)
      out.insert(specs[i].afterPercent,
                 std::to_string(specs[i].position) + "$");
  }

  return out;
}

// "%arg" is replaced by the specifier of a substitution; "%%" stays.
std::string replaceArg(const std::string &text, const std::string &spec) {
  std::string out;

  for (size_t i = 0; i < text.size(); ++i) {
    if (text.compare(i, 2, "%%") == 0) {
      out += "%%";
      ++i;
    } else if (text.compare(i, 4, "%arg") == 0) {
      out += spec;
      i += 3;
    } else {
      out += text[i];
    }
  }

  return out;
}

bool isCategory(const std::string &name) {
  for (const char *category : {"zero", "one", "two", "few", "many", "other"}) {
    if (name == category)
      return true;
  }

  return false;
}

// What a localization is being read for, for the messages.
struct Context {
  std::string key;
  std::string language;
  std::vector<std::string> &warnings;
  std::string &error;

  std::string where(const std::string &suffix = std::string()) const {
    return "(" + language + ": " + key + suffix + ")";
  }

  bool failMissing(const std::string &name) const {
    error = "Missing required key '" + name + "' inside 'strings' -> '" + key +
            "' -> 'localizations' -> '" + language + "'";
    return false;
  }
};

bool getValue(const json::Value &node, const Context &context,
              std::string &value) {
  const json::Value &unit = node["stringUnit"];

  if (!unit.isObject())
    return context.failMissing("stringUnit");

  if (!unit["value"].isString())
    return context.failMissing("value");

  value = unit["value"].string;
  return true;
}

plist::Value makeRule(const std::string &type) {
  plist::Value rule = plist::makeDict();
  rule.set("NSStringFormatSpecTypeKey",
           plist::makeString("NSStringPluralRuleType"));
  rule.set("NSStringFormatValueTypeKey", plist::makeString(type));
  return rule;
}

// The categories of a plural variation and their texts.
bool readPlural(const json::Value &plural, const Context &context,
                std::vector<std::pair<std::string, std::string>> &out) {
  if (!plural.isObject())
    return context.failMissing("plural");

  for (size_t i = 0; i < plural.size(); ++i) {
    if (!isCategory(plural.keys[i])) {
      context.warnings.push_back("plural category '" + plural.keys[i] +
                                 "' is unknown and left out " +
                                 context.where());
      continue;
    }

    std::string value;

    if (!getValue(plural.values[i], context, value))
      return false;

    out.emplace_back(plural.keys[i], value);
  }

  return true;
}

// The rule of a plural variation without substitutions. The argument that
// counts and its type are those of the numeric specifier in the texts.
bool buildPlural(const json::Value &plural, const Context &context,
                 plist::Value &entry) {
  std::vector<std::pair<std::string, std::string>> texts;

  if (!readPlural(plural, context, texts))
    return false;

  std::string type;
  std::set<int> positions;

  for (const auto &text : texts) {
    for (const Specifier &spec : findSpecifiers(text.second)) {
      if (!spec.isNumber())
        continue;

      if (!type.empty() && spec.type != type) {
        context.error = "Cannot infer format specifier for string group "
                        "because more than one numerical specifier was found " +
                        context.where();
        return false;
      }

      type = spec.type;
      positions.insert(spec.position);
    }
  }

  if (type.empty()) {
    context.error = "Plural variation requires referencing the number in the "
                    "string. To maintain grammatical correctness for strings "
                    "that do not reference the number of items, use separate "
                    "top-level strings for one and greater than one. " +
                    context.where();
    return false;
  }

  // The argument of the number is only used if it is the same in all texts.
  int position = 1;

  if (positions.size() == 1)
    position = *positions.begin();
  else
    context.warnings.push_back(
        "Cannot reliably infer argument number for plural variation because %" +
        type + " is used in multiple positions. Use an explicit substitution "
        "instead. " + context.where());

  plist::Value rule = makeRule(type);

  for (const auto &text : texts)
    rule.set(text.first, plist::makeString(position > 1
                                               ? makePositional(text.second)
                                               : text.second));

  entry = plist::makeDict();
  entry.set("NSStringLocalizedFormatKey",
            plist::makeString(
                position > 1 ? "%" + std::to_string(position) + "$#@value@"
                             : "%#@value@"));
  entry.set("value", rule);
  return true;
}

// A stringUnit with substitutions ("%#@name@" in its text).
bool buildSubstitutions(const json::Value &substitutions, std::string format,
                        const Context &context, plist::Value &entry) {
  entry = plist::makeDict();
  std::vector<std::pair<std::string, plist::Value>> rules;

  for (size_t i = 0; i < substitutions.size(); ++i) {
    const std::string &name = substitutions.keys[i];
    const json::Value &substitution = substitutions.values[i];
    const json::Value &specifier = substitution["formatSpecifier"];

    if (!specifier.isString())
      return context.failMissing("formatSpecifier");

    const json::Value &number = substitution["argNum"];
    std::string prefix;

    if (number.type == json::Value::NUMBER)
      prefix = number.string + "$";

    std::vector<std::pair<std::string, std::string>> texts;

    if (!readPlural(substitution["variations"]["plural"], context, texts))
      return false;

    plist::Value rule = makeRule(specifier.string);

    for (const auto &text : texts)
      rule.set(text.first, plist::makeString(replaceArg(
                               text.second, "%" + prefix + specifier.string)));

    const std::string reference = "%#@" + name + "@";

    if (!prefix.empty()) {
      for (size_t at = format.find(reference); at != std::string::npos;
           at = format.find(reference, at + reference.size())) {
        format.insert(at + 1, prefix);
        at += prefix.size();
      }
    }

    rules.emplace_back(name, rule);
  }

  entry.set("NSStringLocalizedFormatKey", plist::makeString(format));

  for (const auto &rule : rules)
    entry.set(rule.first, rule.second);

  return true;
}

bool buildDevice(const json::Value &device, const Context &context,
                 LanguageTables &table) {
  plist::Value rule = plist::makeDict();

  for (size_t i = 0; i < device.size(); ++i) {
    const std::string &name = device.keys[i];
    const json::Value &variant = device.values[i];
    const json::Value &plural = variant["variations"]["plural"];

    if (name == "other") {
      std::string value;

      if (plural.type != json::Value::NONE) {
        context.error = "Fallback value cannot be further varied " +
                        context.where("|==|device.other");
        return false;
      }

      if (!getValue(variant, context, value))
        return false;

      table.strings.set(context.key, plist::makeString(value));
      continue;
    }

    if (plural.type != json::Value::NONE) {
      plist::Value entry;

      if (!buildPlural(plural, context, entry))
        return false;

      rule.set(name, entry);
    } else {
      std::string value;

      if (!getValue(variant, context, value))
        return false;

      rule.set(name, plist::makeString(value));
    }
  }

  plist::Value entry = plist::makeDict();
  entry.set("NSStringDeviceSpecificRuleType", rule);
  table.stringsDict.set(context.key, entry);
  return true;
}

bool addLocalization(const json::Value &localization,
                     const std::string &extractionState, bool isSource,
                     const Context &context, LanguageTables &table) {
  const json::Value &variations = localization["variations"];
  const json::Value &substitutions = localization["substitutions"];

  if (variations.type != json::Value::NONE) {
    if (variations["device"].isObject())
      return buildDevice(variations["device"], context, table);

    if (variations["plural"].type != json::Value::NONE) {
      plist::Value entry;

      if (!buildPlural(variations["plural"], context, entry))
        return false;

      table.stringsDict.set(context.key, entry);
      return true;
    }

    const json::Value &width = variations["width"];

    if (width.isObject()) {
      plist::Value rule = plist::makeDict();

      for (size_t i = 0; i < width.size(); ++i) {
        std::string value;

        if (!getValue(width.values[i], context, value))
          return false;

        rule.set(width.keys[i], plist::makeString(value));
      }

      plist::Value entry = plist::makeDict();
      entry.set("NSStringVariableWidthRuleType", rule);
      table.stringsDict.set(context.key, entry);
      return true;
    }

    context.warnings.push_back("this kind of variation is not supported, the "
                               "string is left out " + context.where());
    return true;
  }

  std::string value;

  if (!getValue(localization, context, value))
    return false;

  if (substitutions.isObject() && substitutions.size() > 0) {
    plist::Value entry;

    if (!buildSubstitutions(substitutions, value, context, entry))
      return false;

    table.stringsDict.set(context.key, entry);
    return true;
  }

  // Xcode leaves out a new string of the source language, unless the string
  // was added by hand.
  if (isSource && localization["stringUnit"]["state"].string == "new" &&
      extractionState != "manual" && extractionState != "migrated")
    return true;

  table.strings.set(context.key, plist::makeString(value));
  return true;
}

// The languages become folder names.
bool isLanguageName(const std::string &name) {
  if (name.empty())
    return false;

  for (char c : name) {
    if (!(isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          c == '-' || c == '_'))
      return false;
  }

  return true;
}

} // unnamed namespace

bool compileStringCatalog(const std::string &text,
                          std::vector<LanguageTables> &tables,
                          std::vector<std::string> &warnings,
                          std::string &error) {
  tables.clear();
  json::Value root;
  const std::string body =
      util::startsWith(text, "\xEF\xBB\xBF") ? text.substr(3) : text;

  if (!json::parse(body, root) || !root.isObject()) {
    error = "The data couldn\xE2\x80\x99t be read because it isn\xE2\x80\x99t "
            "in the correct format.";
    return false;
  }

  for (const char *required : {"sourceLanguage", "strings", "version"}) {
    if (root[required].type == json::Value::NONE) {
      error = "Missing required key '" + std::string(required) + "'";
      return false;
    }
  }

  const std::string source = root["sourceLanguage"].string;
  const json::Value &strings = root["strings"];

  // The loops below take the key of each member.
  if (!strings.isObject()) {
    error = "The data couldn\xE2\x80\x99t be read because it isn\xE2\x80\x99t "
            "in the correct format.";
    return false;
  }

  std::set<std::string> languages = {source};

  for (size_t i = 0; i < strings.size(); ++i) {
    const json::Value &localizations = strings.values[i]["localizations"];

    for (const std::string &language : localizations.keys)
      languages.insert(language);
  }

  for (const std::string &language : languages) {
    if (!isLanguageName(language)) {
      error = "invalid language '" + language + "'";
      return false;
    }

    LanguageTables table;
    table.folder = (language == "Base" ? "base" : language) + ".lproj";
    table.strings = plist::makeDict();
    table.stringsDict = plist::makeDict();

    for (size_t i = 0; i < strings.size(); ++i) {
      const std::string &key = strings.keys[i];
      const json::Value &entry = strings.values[i];
      const std::string state = entry["extractionState"].string;
      const json::Value &localization =
          entry["localizations"][language.c_str()];
      const bool isSource = language == source;

      if (localization.type == json::Value::NONE) {
        if (isSource && (state == "manual" || state == "migrated"))
          table.strings.set(key, plist::makeString(key));

        continue;
      }

      const Context context = {key, language, warnings, error};

      if (!addLocalization(localization, state, isSource, context, table))
        return false;
    }

    if (table.strings.size() || table.stringsDict.size())
      tables.push_back(table);
  }

  return true;
}

} // namespace resources
