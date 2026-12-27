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

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_LOG_H
#define OSXCROSS_NOTARYTOOL_SERVICE_LOG_H

#include <ostream>
#include <string>
#include <vector>

namespace service {

// The lines of --verbose, and the secrets that no output may have.
class Log {
public:
  // 'out' may be null: then there are no lines.
  explicit Log(std::ostream *out) : out(out) {}

  // Registers a secret for clean().
  void protect(const std::string &secret);

  bool hasSecret(const std::string &text) const;

  // A text of a server for one line of a message: without the secrets, which
  // it may repeat, without control characters, and not too long.
  std::string clean(const std::string &text) const;

  // Writes a line. It must not have secrets, but is cleaned in any case.
  void write(const std::string &line) const;

private:
  std::ostream *out;
  std::vector<std::string> secrets;
};

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_LOG_H
