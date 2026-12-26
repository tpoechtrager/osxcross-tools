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

plist::Value makeDict(const Fields &fields) {
  plist::Value dict = plist::makeDict();

  for (const auto &field : fields)
    dict.set(field.first, plist::makeString(field.second));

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

  plist::Value value = makeDict(message.fields);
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
    list.append(makeDict(getFields(submission)));

  plist::Value value = plist::makeDict();
  value.set("history", list);
  value.set("message", plist::makeString(HistoryText));
  printValue(value, format, out);
}

} // namespace program
