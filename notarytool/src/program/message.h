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

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_MESSAGE_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_MESSAGE_H

// The results of the commands that contact Apple, in the formats of
// --output-format.

#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "program/options.h"
#include "service/client.h"

namespace program {

struct Message {
  std::string text;
  std::vector<std::pair<std::string, std::string>> fields;
};

// The text and an indented line for each field, or one JSON object or
// property list in which "message" is the text. A property list has U+FFFD in
// place of the characters that XML cannot have.
void printMessage(const Message &message, OutputFormat format,
                  std::ostream &out);

void printHistory(const std::vector<service::Submission> &submissions,
                  OutputFormat format, std::ostream &out);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_MESSAGE_H
