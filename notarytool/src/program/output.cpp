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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "program/output.h"

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/text.h"

namespace program {

namespace {

using distribution::Finding;
using distribution::Level;
using distribution::Report;
using distribution::Rule;

// How many files are named for something that was not checked.
constexpr size_t MaxNotChecked = 3;

const char *getLevelName(Level level) {
  switch (level) {
  case distribution::LEVEL_ERROR:
    return "error";
  case distribution::LEVEL_WARNING:
    return "warning";
  case distribution::LEVEL_NOT_CHECKED:
    return "not checked";
  }

  return "";
}

std::string countOf(size_t count, const char *one, const char *several) {
  return std::to_string(count) + " " + (count == 1 ? one : several);
}

std::vector<const Finding *> findRule(const Report &report,
                                      const Rule &rule) {
  std::vector<const Finding *> findings;

  for (const Finding &finding : report.findings) {
    if (finding.rule == &rule)
      findings.push_back(&finding);
  }

  return findings;
}

void printFinding(const Finding &finding, std::ostream &out) {
  out << "  " << util::escape(finding.path);

  if (!finding.architectures.empty()) {
    const char *separator = " (";

    for (const std::string &architecture : finding.architectures) {
      out << separator << util::escape(architecture);
      separator = ", ";
    }

    out << ")";
  }

  out << "\n";

  for (const std::string &detail : finding.details)
    out << "    " << util::escape(detail) << "\n";
}

std::string getSummary(const Report &report) {
  return countOf(report.count(distribution::LEVEL_ERROR), "error", "errors") +
         ", " +
         countOf(report.count(distribution::LEVEL_WARNING), "warning",
                 "warnings") +
         ", " + std::to_string(report.count(distribution::LEVEL_NOT_CHECKED)) +
         " not checked";
}

// JSON is UTF-8, but the name of a file may be any bytes.
plist::Value makeText(const std::string &text) {
  if (util::isUTF8(text))
    return plist::makeString(text);

  static const char Digits[] = "0123456789abcdef";
  std::string escaped;

  for (const char c : text) {
    const uint8_t byte = static_cast<uint8_t>(c);

    if (byte < 0x80)
      escaped += c;
    else
      escaped += std::string("\\x") + Digits[byte >> 4] + Digits[byte & 15];
  }

  return plist::makeString(escaped);
}

plist::Value makeList(const std::vector<std::string> &texts) {
  plist::Value list = plist::makeArray();

  for (const std::string &text : texts)
    list.append(makeText(text));

  return list;
}

} // unnamed namespace

bool isAccepted(const Report &report, bool strict) {
  return report.count(distribution::LEVEL_ERROR) == 0 &&
         (!strict || report.count(distribution::LEVEL_WARNING) == 0);
}

void printText(const Report &report, bool strict, std::ostream &out) {
  for (const Rule *rule : distribution::getRules()) {
    const std::vector<const Finding *> findings = findRule(report, *rule);

    if (findings.empty())
      continue;

    out << getLevelName(rule->level) << ": " << rule->message << " ["
        << rule->id << "]\n";

    const bool cut = rule->level == distribution::LEVEL_NOT_CHECKED &&
                     findings.size() > MaxNotChecked;

    for (size_t i = 0; i < (cut ? MaxNotChecked : findings.size()); ++i)
      printFinding(*findings[i], out);

    if (cut)
      out << "  and " << findings.size() - MaxNotChecked
          << " more (--json names all)\n";

    if (*rule->advice)
      out << "  -> " << rule->advice << "\n";

    out << "\n";
  }

  out << "Checked "
      << countOf(report.codeFiles, "Mach-O file", "Mach-O files") << " and "
      << countOf(report.bundles, "bundle", "bundles") << ": "
      << getSummary(report) << ".\n";

  if (isAccepted(report, strict))
    out << "No known problem found. Only Apple's notary service can tell "
           "whether it accepts the software.\n";
}

void printJSON(const Report &report, bool strict, std::ostream &out) {
  plist::Value findings = plist::makeArray();

  for (const Finding &finding : report.findings) {
    plist::Value entry = plist::makeDict();
    entry.set("level", plist::makeString(getLevelName(finding.rule->level)));
    entry.set("id", plist::makeString(finding.rule->id));
    entry.set("message", plist::makeString(finding.rule->message));
    entry.set("advice", plist::makeString(finding.rule->advice));
    entry.set("path", makeText(finding.path));
    entry.set("architectures", makeList(finding.architectures));
    entry.set("details", makeList(finding.details));
    findings.append(entry);
  }

  const auto count = [&report](Level level) {
    return plist::makeInteger(static_cast<long long>(report.count(level)));
  };
  plist::Value root = plist::makeDict();
  root.set("knownProblems", plist::makeBoolean(!isAccepted(report, strict)));
  root.set("machOFiles",
           plist::makeInteger(static_cast<long long>(report.codeFiles)));
  root.set("bundles",
           plist::makeInteger(static_cast<long long>(report.bundles)));
  root.set("errors", count(distribution::LEVEL_ERROR));
  root.set("warnings", count(distribution::LEVEL_WARNING));
  root.set("notChecked", count(distribution::LEVEL_NOT_CHECKED));
  root.set("findings", findings);
  out << json::write(root);
}

} // namespace program
