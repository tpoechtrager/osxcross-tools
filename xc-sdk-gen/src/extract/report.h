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
// progress line that is rewritten in place when the stream is a terminal. If
// the terminal also understands ANSI escape sequences, the list of the SDKs
// becomes a table whose rows are rewritten in place as well, with the
// progress line below it. On a file or a pipe there is no progress line, no
// carriage return and no escape sequence, so logs stay readable.

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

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
  // with a carriage return. 'ansi': it also understands escape sequences, so
  // that lines above may be rewritten (see beginTable()).
  Reporter(std::ostream &stream, Verbosity level, bool progressLine,
           bool ansi = false);

  Verbosity level() const { return verbosity; }
  bool shows(Verbosity wanted) const { return verbosity >= wanted; }

  // A line of text at the given level; nothing if the level is higher than
  // the one that was chosen. A progress line that is shown is ended first.
  void line(Verbosity wanted, const std::string &text);

  // The progress line, rewritten in place; nothing if there is no terminal or
  // if the level is QUIET.
  void progress(const std::string &text);

  // Removes the progress line (and ends a table that is redrawn).
  void endProgress();

  bool hasProgressLine() const { return progressLine; }

  // A header and a row for each label with its state after it, aligned. On a
  // terminal with escape sequences the rows are rewritten in place by
  // setRow() and the progress line stays below them; the next line() or
  // endProgress() ends the table. Elsewhere the lines are printed once, as
  // line(NORMAL, ...) does, and setRow() does nothing.
  // 'columns', if not empty, is the text of a header row above the rows, after
  // the column of the labels (which is called SDK); it is printed once.
  void beginTable(const std::string &header,
                  const std::vector<std::string> &labels,
                  const std::vector<std::string> &states,
                  const std::string &columns = std::string());

  // True while a table is redrawn in place.
  bool liveTable() const { return rows != 0; }

  // The row of a label, or -1.
  int rowOf(const std::string &label) const;

  // Sets the state text of a row; shown by the next progress().
  void setRow(size_t row, const std::string &state);

private:
  void redraw();
  std::string rowText(size_t row) const;

  std::ostream &stream;
  Verbosity verbosity;
  bool progressLine;
  bool ansi;
  size_t shown; // the width of the progress line that is on the screen
  // The table that is redrawn: the rows are on the lines above the progress
  // line.
  size_t rows;
  size_t labelWidth;
  std::vector<std::string> labelList;
  std::vector<std::string> stateList;
  std::string progressText;
};

// Waits until done() is true, polling. If it takes longer than a second, the
// reader is told what the program waits for: with a terminal the progress
// line shows "<what>: 83%" (from fraction(), 0 to 1), else one line
// "<what> ..." is printed. Nothing is said with -q or if there is no wait.
// With 'tick', that function is called instead of showing the percentage,
// about ten times a second after the first second, and says what it wants
// (the progress line, or a line now and then); 'fraction' is not used then.
void waitWithNotice(Reporter &report, const std::string &what,
                    const std::function<bool()> &done,
                    const std::function<double()> &fraction,
                    const std::function<void()> &tick = nullptr);

// "2.07 GB", "74.6 MB", "812 kB", "12 bytes": units of 1000, three digits.
std::string formatBytes(uint64_t bytes);

// Says what the program does while a phase has no output of its own (reading
// the tables and the index of an input), from a thread of its own: after a
// second, a terminal gets the progress line "<what>: 1.2 GB of 2.17 GB read,
// 12.3 s" about ten times a second, and a log gets a line every 30 seconds.
// Nothing is said with -q or if the phase is short. The phase must not use the
// Reporter itself while this exists; end() (or the destructor) stops it and
// removes the line.
class PhaseNotice {
public:
  // 'bytesRead' gives what the phase has read of its input so far, 'total'
  // is the size of the input (0: not shown).
  PhaseNotice(Reporter &report, const std::string &what,
              const std::function<uint64_t()> &bytesRead, uint64_t total);
  ~PhaseNotice();

  PhaseNotice(const PhaseNotice &) = delete;
  PhaseNotice &operator=(const PhaseNotice &) = delete;

  void end();

  // The text of the line for the given figures (a pure function, for tests).
  static std::string text(const std::string &what, uint64_t bytesRead,
                          uint64_t total, double seconds);

private:
  struct State;
  std::unique_ptr<State> state;
};

// "24 MiB", "1.5 MiB", "768 KiB", "100 bytes": units of 1024, for the sizes of
// buffers and blocks.
std::string formatBinary(uint64_t bytes);

// "0.4 s", "21.3 s", "3 min 5 s".
std::string formatSeconds(double seconds);

// The last part of a path for the messages. '/' and '\\' both separate
// parts on every system, so that a path given on another system reads the
// same.
std::string displayBaseName(const std::string &path);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_REPORT_H
