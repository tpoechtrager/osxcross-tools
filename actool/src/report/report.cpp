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
#include <cstdint>

#include "common/base/plist/plist.h"
#include "common/base/util/text.h"

namespace report {
namespace {

const char *const Keys[] = {
    "com.apple.actool.errors", "com.apple.actool.notices",
    "com.apple.actool.document.errors", "com.apple.actool.document.warnings"};

// The code point at 'i' and the length of its UTF-8 sequence, or 0 for bytes
// that are no UTF-8.
size_t decode(const std::string &text, size_t i, uint32_t &code) {
  const unsigned char first = static_cast<unsigned char>(text[i]);
  const size_t length = first < 0x80   ? 1
                        : first < 0xc2 ? 0
                        : first < 0xe0 ? 2
                        : first < 0xf0 ? 3
                        : first < 0xf5 ? 4
                                       : 0;
  if (!length || length > text.size() - i ||
      !util::isUTF8(text.substr(i, length)))
    return 0;
  code = first & (length == 1 ? 0x7f : 0x3f >> (length - 1));
  for (size_t j = 1; j < length; ++j)
    code = code << 6 | (static_cast<unsigned char>(text[i + j]) & 0x3f);
  return length;
}

// Text goes into one line and into XML. Controls, also those that change the
// direction of text, and bytes that are no UTF-8 become '?'.
std::string clean(const std::string &text) {
  std::string result;
  for (size_t i = 0; i < text.size();) {
    uint32_t code = 0;
    const size_t length = decode(text, i, code);
    const bool control = code < 0x20 || (code >= 0x7f && code < 0xa0) ||
                         (code >= 0x200e && code <= 0x200f) ||
                         (code >= 0x202a && code <= 0x202e) ||
                         (code >= 0x2066 && code <= 0x2069) ||
                         code == 0xfffe || code == 0xffff;
    if (!length || control)
      result += '?';
    else
      result.append(text, i, length);
    i += length ? length : 1;
  }
  return result;
}

bool isDocument(Section section) { return section >= DOCUMENT_ERRORS; }

plist::Value toValue(const Message &message) {
  plist::Value value = plist::makeDict();
  if (isDocument(message.section)) {
    plist::Value items = plist::makeArray();
    items.append(plist::makeString(clean(message.item)));
    value.set("affected-items", items);
    value.set("catalog", plist::makeString(clean(message.catalog)));
    value.set("message", plist::makeString(clean(message.text)));
    value.set("type", plist::makeString(message.type));
  } else {
    value.set("description", plist::makeString(clean(message.text)));
    // The text of an error need not name its place.
    std::string reason = message.reason;
    if (!message.catalog.empty())
      reason += (reason.empty() ? "" : " in ") + message.catalog +
                (message.item.empty() ? "" : ":" + message.item);
    if (!reason.empty())
      value.set("failure-reason", plist::makeString(clean(reason)));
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
  return clean(line);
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
      files.append(plist::makeString(clean(path)));
      text += clean(path) + "\n";
    }
    text += "\n";
    plist::Value results = plist::makeDict();
    results.set("output-files", files);
    root.set("com.apple.actool.compilation-results", results);
  }

  return format.xml ? plist::writeXML(root) : text;
}

} // namespace report
