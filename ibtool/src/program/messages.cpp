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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "program/messages.h"

#include "common/base/plist/plist.h"
#include "common/base/util/build-info.h"
#include "common/base/util/text.h"

namespace program {

namespace {

// The version of Apple's ibtool whose behavior is followed.
const char *const BundleVersion = "25509";
const char *const ShortVersion = "27.3";

const char *const ErrorsSection = "com.apple.ibtool.errors";
const char *const DocumentErrors = "com.apple.ibtool.document.errors";

std::string writePlist(Format format, const plist::Value &value) {
  return format == BINARY_FORMAT ? plist::writeBinary(value)
                                 : plist::writeXML(value);
}

// A dictionary from object id to the messages about it.
plist::Value
makeDocumentErrors(const std::vector<document::Problem> &problems) {
  plist::Value objects = plist::makeDict();
  for (const document::Problem &problem : problems) {
    const std::string id = util::clean(problem.id);
    plist::Value message = plist::makeDict();
    message.set("affected-objects", plist::makeString(id));
    message.set("message", plist::makeString(util::clean(problem.message)));
    message.set("type",
                plist::makeString("IBIssueTypeForbiddenConfiguration"));
    message.set("type-value", plist::makeInteger(12));

    plist::Value list = objects[id.c_str()].isArray() ? objects[id.c_str()]
                                                      : plist::makeArray();
    list.append(message);
    objects.set(id, list);
  }
  return objects;
}

} // unnamed namespace

void Messages::addError(const std::string &path, const std::string &text) {
  errors.push_back(Error{path, text});
}

void Messages::openDocument(const std::string &path) {
  document = path;
  opened = true;
}

void Messages::addProblems(const std::vector<document::Problem> &more) {
  problems.insert(problems.end(), more.begin(), more.end());
}

void Messages::print(const Options &options, std::ostream &out) const {
  if (options.format == HUMAN_FORMAT) {
    if (!errors.empty()) {
      out << "/* " << ErrorsSection << " */\n";
      for (const Error &error : errors)
        out << (error.path.empty() ? std::string()
                                   : util::clean(error.path) + ": ")
            << "error: " << util::clean(error.text) << "\n";
    }
    if (!problems.empty()) {
      out << "/* " << DocumentErrors << " */\n";
      for (const document::Problem &problem : problems)
        out << util::clean(document) << ":" << util::clean(problem.id)
            << ": error: " << util::clean(problem.message) << " [12]\n";
    }
    return;
  }

  plist::Value root = plist::makeDict();
  if (opened) {
    if (options.errors || !problems.empty())
      root.set(DocumentErrors, makeDocumentErrors(problems));
    if (options.notices)
      root.set("com.apple.ibtool.document.notices", plist::makeDict());
    if (options.warnings)
      root.set("com.apple.ibtool.document.warnings", plist::makeDict());
  }
  if (!errors.empty()) {
    plist::Value list = plist::makeArray();
    for (const Error &error : errors) {
      plist::Value entry = plist::makeDict();
      entry.set("description",
                plist::makeString(util::clean(error.text)));
      list.append(entry);
    }
    root.set(ErrorsSection, list);
  }
  out << writePlist(options.format, root);
}

std::string formatVersion(Format format) {
  if (format == HUMAN_FORMAT)
    return "/* com.apple.ibtool.version */\n"
           "ibtool does not support human readable output for this option.\n";
  plist::Value version = plist::makeDict();
  version.set("bundle-version", plist::makeString(BundleVersion));
  version.set("osxcross-version",
              plist::makeString(util::getShortCommit()));
  version.set("short-bundle-version", plist::makeString(ShortVersion));
  plist::Value root = plist::makeDict();
  root.set("com.apple.ibtool.version", version);
  return writePlist(format, root);
}

} // namespace program
