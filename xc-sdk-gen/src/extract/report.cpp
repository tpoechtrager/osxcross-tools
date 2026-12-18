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

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ostream>

#include "common/platform/platform.h"

namespace extract {

Reporter::Reporter(std::ostream &stream, Verbosity level, bool progressLine,
                   bool ansi)
    : stream(stream), verbosity(level), progressLine(progressLine),
      ansi(ansi && progressLine), shown(0), rows(0), labelWidth(0) {}

void Reporter::line(Verbosity wanted, const std::string &text) {
  if (!shows(wanted))
    return;

  endProgress();
  stream << text << "\n" << std::flush;
}

std::string Reporter::rowText(size_t row) const {
  return "  " + labelList[row] +
         std::string(labelWidth + 3 - labelList[row].size(), ' ') +
         stateList[row];
}

void Reporter::beginTable(const std::string &header,
                          const std::vector<std::string> &labels,
                          const std::vector<std::string> &states,
                          const std::string &columns) {
  if (!shows(NORMAL))
    return;

  endProgress();
  labelList = labels;
  stateList = states;
  labelWidth = 0;

  for (const std::string &label : labels)
    labelWidth = std::max(labelWidth, label.size());

  stream << header << "\n";

  if (!columns.empty()) {
    labelWidth = std::max<size_t>(labelWidth, 3);
    stream << "  SDK" << std::string(labelWidth + 3 - 3, ' ') << columns
           << "\n";
  }

  for (size_t i = 0; i < labels.size(); i++)
    stream << rowText(i) << "\n";

  stream << std::flush;

  // The cursor is below the rows, on the line of the progress.
  rows = ansi && !labels.empty() ? labels.size() : 0;
}

int Reporter::rowOf(const std::string &label) const {
  for (size_t i = 0; i < labelList.size(); i++) {
    if (labelList[i] == label)
      return static_cast<int>(i);
  }

  return -1;
}

void Reporter::setRow(size_t row, const std::string &state) {
  if (rows != 0 && row < stateList.size())
    stateList[row] = state;
}

// Rewrites the rows and the progress line: up to the first row, then each
// line is erased and written again.
void Reporter::redraw() {
  stream << "\r\x1b[" << rows << "A";

  for (size_t i = 0; i < rows; i++)
    stream << "\x1b[2K" << rowText(i) << "\n";

  stream << "\x1b[2K" << progressText << std::flush;
  shown = progressText.size();
}

void Reporter::progress(const std::string &text) {
  if (!progressLine || verbosity == QUIET)
    return;

  if (rows != 0) {
    progressText = text;
    redraw();
    return;
  }

  stream << "\r" << text;

  // A shorter line leaves the end of the longer one on the screen.
  if (text.size() < shown)
    stream << std::string(shown - text.size(), ' ') << "\r" << text;

  stream << std::flush;
  shown = text.size();
}

void Reporter::endProgress() {
  if (rows != 0) {
    // The last state of the table stays on the screen, and the line of the
    // progress is free for the next text.
    progressText.clear();
    redraw();
    rows = 0;
    shown = 0;
    return;
  }

  if (shown == 0)
    return;

  stream << "\r" << std::string(shown, ' ') << "\r" << std::flush;
  shown = 0;
}

void waitWithNotice(Reporter &report, const std::string &what,
                    const std::function<bool()> &done,
                    const std::function<double()> &fraction,
                    const std::function<void()> &tick) {
  const std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();
  bool told = false;

  while (!done()) {
    const double waited = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - begin).count();

    if (waited > 1.0) {
      if (tick) {
        if (!report.hasProgressLine() && !told)
          report.line(NORMAL, what + " ...");

        tick();
      } else if (report.hasProgressLine()) {
        char percent[32];
        snprintf(percent, sizeof(percent), ": %u%%",
                 static_cast<unsigned>(std::min(1.0, fraction()) * 100));
        report.progress("  " + what + percent);
      } else if (!told) {
        report.line(NORMAL, what + " ...");
      }

      told = true;
    }

    platform::sleepMilliseconds(100);
  }
}

struct PhaseNotice::State {
  State(Reporter &report, const std::string &what,
        const std::function<uint64_t()> &bytesRead, uint64_t total)
      : report(report), what(what), bytesRead(bytesRead), total(total),
        stop(false), shown(false) {}

  void run() {
    const std::chrono::steady_clock::time_point begin =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point last = begin;
    bool first = true;

    for (;;) {
      platform::sleepMilliseconds(100);

      if (stop.load())
        return;

      const std::chrono::steady_clock::time_point now =
          std::chrono::steady_clock::now();
      const double seconds =
          std::chrono::duration<double>(now - begin).count();

      if (seconds < 1.0)
        continue;

      const std::string line = PhaseNotice::text(what, bytesRead(), total,
                                                 seconds);

      if (report.hasProgressLine()) {
        report.progress("  " + line);
        shown = true;
      } else if (first || std::chrono::duration<double>(now - last).count() >=
                              30.0) {
        report.line(NORMAL, "  " + line);
        last = now;
        first = false;
      }
    }
  }

  Reporter &report;
  std::string what;
  std::function<uint64_t()> bytesRead;
  uint64_t total;
  std::atomic<bool> stop;
  bool shown;
  platform::Thread thread;
};

PhaseNotice::PhaseNotice(Reporter &report, const std::string &what,
                         const std::function<uint64_t()> &bytesRead,
                         uint64_t total)
    : state(new State(report, what, bytesRead, total)) {
  if (report.level() == QUIET)
    return;

  State *s = state.get();
  s->thread.start([s]() { s->run(); });
}

PhaseNotice::~PhaseNotice() { end(); }

void PhaseNotice::end() {
  if (!state)
    return;

  state->stop.store(true);
  state->thread.join();

  if (state->shown)
    state->report.endProgress();

  state.reset();
}

std::string PhaseNotice::text(const std::string &what, uint64_t bytesRead,
                              uint64_t total, double seconds) {
  return what + ": " + formatBytes(bytesRead) +
         (total != 0 ? " of " + formatBytes(total) : std::string()) +
         " read, " + formatSeconds(seconds);
}

std::string formatBytes(uint64_t bytes) {
  static const char *const Units[] = {"bytes", "kB", "MB", "GB", "TB"};
  char text[64];

  if (bytes < 1000) {
    snprintf(text, sizeof(text), "%llu bytes",
             static_cast<unsigned long long>(bytes));
    return text;
  }

  double value = static_cast<double>(bytes);
  int unit = 0;

  while (value >= 999.5 && unit < 4) {
    value /= 1000;
    unit++;
  }

  // Three digits: 2.07, 74.6, 812.
  snprintf(text, sizeof(text), value >= 99.95 ? "%.0f %s"
                               : value >= 9.995 ? "%.1f %s" : "%.2f %s",
           value, Units[unit]);
  return text;
}

std::string formatBinary(uint64_t bytes) {
  char text[64];

  if (bytes >= (1u << 20)) {
    if (bytes % (1u << 20) == 0)
      snprintf(text, sizeof(text), "%llu MiB",
               static_cast<unsigned long long>(bytes >> 20));
    else
      snprintf(text, sizeof(text), "%.1f MiB", bytes / 1048576.0);
  } else if (bytes >= 1024) {
    snprintf(text, sizeof(text), "%llu KiB",
             static_cast<unsigned long long>((bytes + 512) >> 10));
  } else {
    snprintf(text, sizeof(text), "%llu bytes",
             static_cast<unsigned long long>(bytes));
  }

  return text;
}

std::string formatSeconds(double seconds) {
  char text[64];

  if (seconds < 60) {
    snprintf(text, sizeof(text), "%.1f s", seconds);
    return text;
  }

  const unsigned long total = static_cast<unsigned long>(seconds + 0.5);
  snprintf(text, sizeof(text), "%lu min %lu s", total / 60, total % 60);
  return text;
}

std::string displayBaseName(const std::string &path) {
  const size_t at = path.find_last_of("/\\");
  return at == std::string::npos ? path : path.substr(at + 1);
}

} // namespace extract
