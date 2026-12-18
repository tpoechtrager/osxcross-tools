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

#include "extract/report.h"

#include <atomic>
#include <chrono>
#include <sstream>
#include <vector>

#include "common/platform/platform.h"
#include "test-framework/test.h"

TEST("the reporter shows the lines of the level that was chosen") {
  const extract::Verbosity levels[] = {extract::QUIET, extract::NORMAL,
                                       extract::VERBOSE, extract::DEBUG};
  const char *const expected[] = {"", "a\n", "a\nb\n", "a\nb\nc\n"};

  for (int i = 0; i < 4; i++) {
    std::ostringstream out;
    extract::Reporter report(out, levels[i], false);
    report.line(extract::NORMAL, "a");
    report.line(extract::VERBOSE, "b");
    report.line(extract::DEBUG, "c");
    CHECK_EQ(out.str(), expected[i]);
  }
}

TEST("the progress line needs a terminal, and is cleared by the next line") {
  std::ostringstream plain;
  extract::Reporter none(plain, extract::NORMAL, false);
  none.progress("50%");
  none.endProgress();
  CHECK_EQ(plain.str(), "");

  std::ostringstream quiet;
  extract::Reporter silent(quiet, extract::QUIET, true);
  silent.progress("50%");
  CHECK_EQ(quiet.str(), "");

  std::ostringstream out;
  extract::Reporter report(out, extract::NORMAL, true);
  CHECK(report.hasProgressLine());
  report.progress("long line");
  // A shorter line is padded, so that no rest of the longer one stays.
  report.progress("short");
  report.line(extract::NORMAL, "text");
  CHECK_EQ(out.str(),
           "\rlong line"
           "\rshort    \rshort"
           "\r     \r"
           "text\n");

  // Nothing to clear after the line was cleared.
  std::ostringstream again;
  extract::Reporter second(again, extract::NORMAL, true);
  second.endProgress();
  CHECK_EQ(again.str(), "");
}

TEST("sizes and times are written in plain units") {
  CHECK_EQ(extract::formatBytes(0), "0 bytes");
  CHECK_EQ(extract::formatBytes(999), "999 bytes");
  CHECK_EQ(extract::formatBytes(1000), "1.00 kB");
  CHECK_EQ(extract::formatBytes(812000), "812 kB");
  CHECK_EQ(extract::formatBytes(74600000), "74.6 MB");
  CHECK_EQ(extract::formatBytes(2072504600ull), "2.07 GB");
  CHECK_EQ(extract::formatBytes(999999), "1.00 MB");
  CHECK_EQ(extract::formatBytes(12345678901234ull), "12.3 TB");

  CHECK_EQ(extract::formatSeconds(0.04), "0.0 s");
  CHECK_EQ(extract::formatSeconds(21.34), "21.3 s");
  CHECK_EQ(extract::formatSeconds(59.9), "59.9 s");
  CHECK_EQ(extract::formatSeconds(185.2), "3 min 5 s");

  CHECK_EQ(extract::formatBinary(24u << 20), "24 MiB");
  CHECK_EQ(extract::formatBinary(1u << 20), "1 MiB");
  CHECK_EQ(extract::formatBinary(1572864), "1.5 MiB");
  CHECK_EQ(extract::formatBinary(786432), "768 KiB");
  CHECK_EQ(extract::formatBinary(1024), "1 KiB");
  CHECK_EQ(extract::formatBinary(1000), "1000 bytes");
  CHECK_EQ(extract::formatBinary(0), "0 bytes");

  CHECK_EQ(extract::displayBaseName("a/b/Xcode.xip"), "Xcode.xip");
  CHECK_EQ(extract::displayBaseName("C:\\dir\\Xcode.xip"), "Xcode.xip");
  CHECK_EQ(extract::displayBaseName("Xcode.xip"), "Xcode.xip");
}

TEST("a table is printed once without escape sequences") {
  std::ostringstream out;
  extract::Reporter report(out, extract::NORMAL, true, false);
  const std::vector<std::string> labels = {"A.sdk", "LongName.sdk"};
  const std::vector<std::string> states = {"write", "skip"};
  report.beginTable("Found 2 SDKs:", labels, states);
  CHECK(!report.liveTable());
  report.setRow(0, "writing");
  report.progress("x");
  CHECK_EQ(out.str(),
           "Found 2 SDKs:\n"
           "  A.sdk          write\n"
           "  LongName.sdk   skip\n"
           "\rx");
}

TEST("a table with escape sequences is rewritten in place") {
  std::ostringstream out;
  extract::Reporter report(out, extract::NORMAL, true, true);
  const std::vector<std::string> labels = {"A.sdk", "B.sdk"};
  const std::vector<std::string> states = {"write", "skip"};
  report.beginTable("Found:", labels, states);
  CHECK(report.liveTable());
  CHECK_EQ(report.rowOf("B.sdk"), 1);
  CHECK_EQ(report.rowOf("C.sdk"), -1);
  const std::string first = out.str();
  CHECK_EQ(first, "Found:\n  A.sdk   write\n  B.sdk   skip\n");

  report.setRow(0, "writing");
  report.progress("50%");
  CHECK_EQ(out.str().substr(first.size()),
           "\r\x1b[2A"
           "\x1b[2K  A.sdk   writing\n"
           "\x1b[2K  B.sdk   skip\n"
           "\x1b[2K50%");

  // The next line ends the table: the last state stays, the line of the
  // progress is cleared and gets the text.
  const size_t before = out.str().size();
  report.line(extract::NORMAL, "Done");
  CHECK_EQ(out.str().substr(before),
           "\r\x1b[2A"
           "\x1b[2K  A.sdk   writing\n"
           "\x1b[2K  B.sdk   skip\n"
           "\x1b[2K"
           "Done\n");
  CHECK(!report.liveTable());

  // After that there is no table: a progress line is a plain line again.
  const size_t again = out.str().size();
  report.progress("1%");
  CHECK_EQ(out.str().substr(again), "\r1%");
}

TEST("a table can have a row of column names, printed once") {
  std::ostringstream out;
  extract::Reporter report(out, extract::NORMAL, true, true);
  report.beginTable("Found 2 SDKs:", {"A.sdk", "LongName.sdk"},
                    {"write", "skip"}, "State  Size");
  report.setRow(0, "done  1 MB");
  report.progress("x");
  CHECK_CONTAINS(out.str(), "Found 2 SDKs:\n  SDK            State  Size\n"
                            "  A.sdk          write\n");
  size_t count = 0;

  for (size_t at = out.str().find("State  Size"); at != std::string::npos;
       at = out.str().find("State  Size", at + 1))
    count++;

  CHECK_EQ(count, 1u);
}

TEST("-q has no table and no lines") {
  std::ostringstream out;
  extract::Reporter report(out, extract::QUIET, true, true);
  report.beginTable("Found:", {"A.sdk"}, {"write"});
  report.progress("x");
  CHECK_EQ(out.str(), "");
}

TEST("a phase without output of its own is shown after a second") {
  CHECK_EQ(extract::PhaseNotice::text("Reading the index", 1200000000,
                                      2170000000, 12.34),
           "Reading the index: 1.20 GB of 2.17 GB read, 12.3 s");
  CHECK_EQ(extract::PhaseNotice::text("Reading", 5, 0, 1.0),
           "Reading: 5 bytes read, 1.0 s");

  std::atomic<uint64_t> read(0);
  const auto bytes = [&read]() { return read.load(); };

  // Short: nothing is said.
  std::ostringstream quick;
  extract::Reporter fast(quick, extract::NORMAL, true);
  {
    extract::PhaseNotice notice(fast, "Reading the index", bytes, 100);
    platform::sleepMilliseconds(300);
  }
  CHECK_EQ(quick.str(), "");

  // Long, with a terminal: the progress line with the bytes, and the line is
  // removed at the end.
  std::ostringstream terminal;
  extract::Reporter live(terminal, extract::NORMAL, true);
  {
    extract::PhaseNotice notice(live, "Reading the index", bytes, 100);
    read = 42;
    platform::sleepMilliseconds(1500);
    notice.end();
  }
  CHECK_CONTAINS(terminal.str(),
                 "\r  Reading the index: 42 bytes of 100 bytes read, 1.");
  CHECK(terminal.str().find('\n') == std::string::npos);

  // Long, without a terminal: one line, no carriage return.
  std::ostringstream piped;
  extract::Reporter plain(piped, extract::NORMAL, false);
  {
    extract::PhaseNotice notice(plain, "Reading the index", bytes, 100);
    platform::sleepMilliseconds(1500);
  }
  CHECK_CONTAINS(piped.str(),
                 "  Reading the index: 42 bytes of 100 bytes read");
  CHECK(piped.str().find('\r') == std::string::npos);

  // Not with -q.
  std::ostringstream silent;
  extract::Reporter none(silent, extract::QUIET, true);
  {
    extract::PhaseNotice notice(none, "Reading the index", bytes, 100);
    platform::sleepMilliseconds(1300);
  }
  CHECK_EQ(silent.str(), "");
}

TEST("a wait that takes long says what it waits for") {
  // Short: nothing is said.
  std::ostringstream quick;
  extract::Reporter fast(quick, extract::NORMAL, false);
  extract::waitWithNotice(fast, "Waiting", []() { return true; },
                          []() { return 1.0; });
  CHECK_EQ(quick.str(), "");

  // Long, without a terminal: one line.
  std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();
  const auto late = [&begin]() {
    return std::chrono::steady_clock::now() - begin >
           std::chrono::milliseconds(1500);
  };
  const auto half = []() { return 0.5; };
  std::ostringstream piped;
  extract::Reporter plain(piped, extract::NORMAL, false);
  extract::waitWithNotice(plain, "Waiting", late, half);
  CHECK_EQ(piped.str(), "Waiting ...\n");

  // With a terminal: the progress line with the percent.
  begin = std::chrono::steady_clock::now();
  std::ostringstream terminal;
  extract::Reporter live(terminal, extract::NORMAL, true);
  extract::waitWithNotice(live, "Waiting", late, half);
  CHECK_CONTAINS(terminal.str(), "\r  Waiting: 50%");

  // With a tick function the caller says what to show: the line "Waiting ..."
  // comes once on a pipe, the tick is called more than once.
  begin = std::chrono::steady_clock::now();
  int ticks = 0;
  std::ostringstream ticked;
  extract::Reporter pipe(ticked, extract::NORMAL, false);
  extract::waitWithNotice(pipe, "Waiting", late, half,
                          [&ticks]() { ticks++; });
  CHECK_EQ(ticked.str(), "Waiting ...\n");
  CHECK(ticks >= 2);

  // On a terminal the tick replaces the percent.
  begin = std::chrono::steady_clock::now();
  std::ostringstream tickTerminal;
  extract::Reporter tickLive(tickTerminal, extract::NORMAL, true);
  extract::waitWithNotice(tickLive, "Waiting", late, half,
                          [&tickLive]() { tickLive.progress("  custom"); });
  CHECK_CONTAINS(tickTerminal.str(), "custom");
  CHECK(tickTerminal.str().find("50%") == std::string::npos);

  // And not with -q.
  begin = std::chrono::steady_clock::now();
  std::ostringstream silent;
  extract::Reporter none(silent, extract::QUIET, true);
  extract::waitWithNotice(none, "Waiting", late, half);
  CHECK_EQ(silent.str(), "");
}
