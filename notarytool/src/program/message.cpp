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

#include "program/message.h"

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/text.h"

namespace program {

namespace {

const char *const HistoryText = "Successfully received submission history.";

typedef std::vector<std::pair<std::string, std::string>> Fields;

Fields getFields(const service::Submission &submission) {
  return {{"createdDate", submission.createdDate},
          {"id", submission.id},
          {"name", submission.name},
          {"status", submission.status}};
}

void printFields(const Fields &fields, const std::string &indent,
                 std::ostream &out) {
  for (const auto &field : fields)
    out << indent << field.first << ": " << util::escape(field.second) << "\n";
}

// XML 1.0 has no form for most control characters, U+FFFE and U+FFFF. They
// become U+FFFD, the replacement character.
std::string makeXMLText(const std::string &text) {
  const std::string replacement = "\xef\xbf\xbd";
  std::string result;

  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];

    if (static_cast<unsigned char>(c) < 0x20 && c != '\t' && c != '\n' &&
        c != '\r') {
      result += replacement;
    } else if (text.compare(i, 3, "\xef\xbf\xbe") == 0 ||
               text.compare(i, 3, "\xef\xbf\xbf") == 0) {
      result += replacement;
      i += 2;
    } else {
      result += c;
    }
  }

  return result;
}

plist::Value makeDict(const Fields &fields, OutputFormat format) {
  plist::Value dict = plist::makeDict();

  for (const auto &field : fields)
    dict.set(field.first,
             plist::makeString(format == PLIST ? makeXMLText(field.second)
                                               : field.second));

  return dict;
}

void printValue(const plist::Value &value, OutputFormat format,
                std::ostream &out) {
  if (format == JSON)
    out << json::writeCompact(value) << "\n";
  else
    out << plist::writeXML(value);
}

} // unnamed namespace

void printMessage(const Message &message, OutputFormat format,
                  std::ostream &out) {
  if (format == NORMAL) {
    out << message.text << "\n";
    printFields(message.fields, "  ", out);
    return;
  }

  plist::Value value = makeDict(message.fields, format);
  value.set("message", plist::makeString(message.text));
  printValue(value, format, out);
}

void printHistory(const std::vector<service::Submission> &submissions,
                  OutputFormat format, std::ostream &out) {
  if (format == NORMAL) {
    const std::string line = "    " + std::string(50, '-') + "\n";
    out << HistoryText << "\n  history\n";

    for (const service::Submission &submission : submissions) {
      out << line;
      printFields(getFields(submission), "    ", out);
    }

    return;
  }

  plist::Value list = plist::makeArray();

  for (const service::Submission &submission : submissions)
    list.append(makeDict(getFields(submission), format));

  plist::Value value = plist::makeDict();
  value.set("history", list);
  value.set("message", plist::makeString(HistoryText));
  printValue(value, format, out);
}

} // namespace program
