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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_REPORT_H
#define XC_SDK_GEN_EXTRACT_REPORT_H

// What the tool says about its work, on one stream (the standard error):
// lines for each stage, more of them with -v and -vv, none with -q, and a
// progress line that is rewritten in place when the stream is a terminal. On a
// file or a pipe there is no progress line and no carriage return, so logs
// stay readable.

#include <cstdint>
#include <iosfwd>
#include <string>

namespace extract {

enum Verbosity {
  QUIET,   // errors only (the caller prints them)
  NORMAL,  // one line for each stage and for each tarball
  VERBOSE, // the numbers behind them (-v)
  DEBUG    // more (-vv)
};

class Reporter {
public:
  // 'progressLine': the stream is a terminal, so that a line may be rewritten
  // with a carriage return.
  Reporter(std::ostream &stream, Verbosity level, bool progressLine);

  Verbosity level() const { return verbosity; }
  bool shows(Verbosity wanted) const { return verbosity >= wanted; }

  // A line of text at the given level; nothing if the level is higher than
  // the one that was chosen. A progress line that is shown is ended first.
  void line(Verbosity wanted, const std::string &text);

  // The progress line, rewritten in place; nothing if there is no terminal or
  // if the level is QUIET.
  void progress(const std::string &text);

  // Removes the progress line.
  void endProgress();

  bool hasProgressLine() const { return progressLine; }

private:
  std::ostream &stream;
  Verbosity verbosity;
  bool progressLine;
  size_t shown; // the width of the progress line that is on the screen
};

// "2.07 GB", "74.6 MB", "812 kB", "12 bytes": units of 1000, three digits.
std::string formatBytes(uint64_t bytes);

// "0.4 s", "21.3 s", "3 min 5 s".
std::string formatSeconds(double seconds);

// The last part of a path, for the messages.
std::string baseName(const std::string &path);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_REPORT_H
