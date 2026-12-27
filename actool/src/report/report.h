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

#ifndef OSXCROSS_ACTOOL_REPORT_REPORT_H
#define OSXCROSS_ACTOOL_REPORT_REPORT_H

// The messages of actool and the two forms that they are printed in: a
// property list (xml1) and text.

#include <set>
#include <string>
#include <vector>

namespace report {

enum Section {
  ERRORS,          // of the command line and the files; the run fails
  NOTICES,         // of the run, printed as warnings
  DOCUMENT_ERRORS, // of a set; the run does not fail by these alone
  DOCUMENT_WARNINGS
};

struct Message {
  Section section;
  std::string catalog; // the path of the catalog; empty for none
  std::string item;    // in the catalog, such as "./A.imageset"; may be empty
  std::string text;
  std::string type;   // of a message of a set: "Missing Content", ...
  std::string reason; // "failure-reason" of an error
};

struct Format {
  bool xml;
  bool warnings; // document warnings are only printed with --warnings
};

class Report {
public:
  // Returns whether the message is new.
  bool add(const Message &message);

  // An error of the run, without a place.
  void error(const std::string &text);
  bool notice(const std::string &catalog, const std::string &text);

  // Makes the run fail; add() does this for ERRORS.
  void fail() { failure = true; }
  bool failed() const { return failure; }

  // Also the paths of the files that were written, which --compile lists even
  // if there are none.
  std::string format(const Format &format, bool compiled,
                     const std::vector<std::string> &outputs) const;

private:
  std::vector<Message> messages;
  std::set<std::string> seen;
  bool failure = false;
};

} // namespace report

#endif // OSXCROSS_ACTOOL_REPORT_REPORT_H
