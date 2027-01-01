/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Prints what the model of an iOS storyboard says about its compiled form,
// also for a storyboard that cannot be compiled.
//
// usage: storyboard-model <document>
//
// The lines of harness/model-lines.h, then the connections of each NIB
// ("connection <nib> <kind> <name>"). storyboard-model.py compares the former
// with the products of Apple's ibtool.

#include <iostream>
#include <string>

#include "common/base/util/file.h"
#include "document/document.h"
#include "harness/model-lines.h"
#include "uikit/storyboard.h"

namespace {

const char *getKind(uikit::Connection::Kind kind) {
  switch (kind) {
  case uikit::Connection::OUTLET:
    return "outlet";
  case uikit::Connection::COLLECTION:
    return "collection";
  case uikit::Connection::ACTION:
    return "action";
  case uikit::Connection::SEGUE:
    break;
  }
  return "segue";
}

} // unnamed namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "usage: storyboard-model <document>\n";
    return 2;
  }
  util::Bytes data;
  if (!util::readFile(argv[1], data)) {
    std::cerr << "storyboard-model: cannot read " << argv[1] << "\n";
    return 2;
  }
  document::Document document;
  document::Problems problems;
  uikit::Storyboard storyboard;
  const bool read = document.parse(data, problems) &&
                    uikit::readStoryboard(document, problems, storyboard);
  for (const document::Problem &problem : problems.get())
    std::cerr << problem.message << "\n";
  if (!read)
    return 1;

  for (const std::string &line : harness::describeModel(storyboard))
    std::cout << line << "\n";
  for (const uikit::Archive &archive : storyboard.archives)
    for (const uikit::Connection &connection : archive.connections) {
      const std::string *name = document::findValue(
          *connection.node, connection.kind == uikit::Connection::ACTION
                                ? "selector"
                                : "property");
      std::cout << "connection " << archive.name << " "
                << getKind(connection.kind) << " " << (name ? *name : "-")
                << "\n";
    }
  return 0;
}
