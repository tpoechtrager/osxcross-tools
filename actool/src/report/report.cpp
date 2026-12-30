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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "report/report.h"

#include <algorithm>

#include "common/base/plist/plist.h"
#include "common/base/util/text.h"

namespace report {
namespace {

const char *const Keys[] = {
    "com.apple.actool.errors", "com.apple.actool.notices",
    "com.apple.actool.document.errors", "com.apple.actool.document.warnings"};

bool isDocument(Section section) { return section >= DOCUMENT_ERRORS; }

plist::Value toValue(const Message &message) {
  plist::Value value = plist::makeDict();
  if (isDocument(message.section)) {
    plist::Value items = plist::makeArray();
    items.append(plist::makeString(util::clean(message.item)));
    value.set("affected-items", items);
    value.set("catalog", plist::makeString(util::clean(message.catalog)));
    value.set("message", plist::makeString(util::clean(message.text)));
    value.set("type", plist::makeString(message.type));
  } else {
    value.set("description", plist::makeString(util::clean(message.text)));
    // The text of an error need not name its place.
    std::string reason = message.reason;
    if (!message.catalog.empty())
      reason += (reason.empty() ? "" : " in ") + message.catalog +
                (message.item.empty() ? "" : ":" + message.item);
    if (!reason.empty())
      value.set("failure-reason", plist::makeString(util::clean(reason)));
  }
  return value;
}

std::string toLine(const Message &message) {
  std::string line;
  if (message.catalog.empty()) {
    line = "actool";
  } else {
    line = message.catalog;
    if (!message.item.empty())
      line += ":" + message.item;
  }
  line += message.section == ERRORS || message.section == DOCUMENT_ERRORS
              ? ": error: "
              : ": warning: ";
  line += message.text;
  if (!message.reason.empty())
    line += " (" + message.reason + ")";
  return util::clean(line);
}

} // unnamed namespace

bool Report::add(const Message &message) {
  if (message.section == ERRORS)
    failure = true;
  // Such as one for each component of a color.
  std::string id(1, static_cast<char>(message.section));
  for (const std::string *part :
       {&message.catalog, &message.item, &message.text})
    id += *part + '\0';
  if (!seen.insert(id).second)
    return false;
  messages.push_back(message);
  return true;
}

void Report::error(const std::string &text) {
  add({ERRORS, "", "", text, "", ""});
}

bool Report::notice(const std::string &catalog, const std::string &text) {
  return add({NOTICES, catalog, "", text, "", ""});
}

std::string Report::format(const Format &format, bool compiled,
                           const std::vector<std::string> &outputs) const {
  plist::Value root = plist::makeDict();
  std::string text;

  for (int section = ERRORS; section <= DOCUMENT_WARNINGS; ++section) {
    if (section == DOCUMENT_WARNINGS && !format.warnings)
      continue;

    plist::Value list = plist::makeArray();
    std::string lines;

    for (const Message &message : messages) {
      if (message.section != section)
        continue;
      list.append(toValue(message));
      lines += toLine(message) + "\n";
    }

    if (!list.size())
      continue;
    root.set(Keys[section], list);
    text += std::string("/* ") + Keys[section] + " */\n" + lines;
  }

  if (compiled) {
    plist::Value files = plist::makeArray();
    text += "/* com.apple.actool.compilation-results */\n";
    for (const std::string &path : outputs) {
      files.append(plist::makeString(util::clean(path)));
      text += util::clean(path) + "\n";
    }
    text += "\n";
    plist::Value results = plist::makeDict();
    results.set("output-files", files);
    root.set("com.apple.actool.compilation-results", results);
  }

  return format.xml ? plist::writeXML(root) : text;
}

} // namespace report
