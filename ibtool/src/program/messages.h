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

#ifndef OSXCROSS_IBTOOL_PROGRAM_MESSAGES_H
#define OSXCROSS_IBTOOL_PROGRAM_MESSAGES_H

// What ibtool prints: errors of the run and errors about objects of the
// document, in the structure of Apple's tool.

#include <ostream>
#include <string>
#include <vector>

#include "document/problems.h"
#include "program/options.h"

namespace program {

class Messages {
public:
  Messages() : opened(false) {}

  // 'path' is the file that the error is about; may be empty.
  void addError(const std::string &path, const std::string &text);
  // From now on the sections of the document are printed.
  void openDocument(const std::string &path);
  void addProblems(const std::vector<document::Problem> &problems);

  bool failed() const { return !errors.empty() || !problems.empty(); }
  void print(const Options &options, std::ostream &out) const;

private:
  struct Error {
    std::string path, text;
  };

  std::vector<Error> errors;
  std::vector<document::Problem> problems;
  std::string document;
  bool opened;
};

// The answer to --version.
std::string formatVersion(Format format);

} // namespace program

#endif // OSXCROSS_IBTOOL_PROGRAM_MESSAGES_H
