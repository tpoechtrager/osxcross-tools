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

#include "extract/plan-run.h"

#include <algorithm>
#include <iostream>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/xz.h"
#include "extract/threads.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

uint64_t sizeOf(const std::string &path) {
  platform::FileReader reader;
  return reader.open(path) ? reader.getSize() : 0;
}

// All SDKs of the application: the plan for every platform.
bool planEverything(const Index &index, const std::string &extension,
                    Plan &everything) {
  std::vector<std::string> platforms;
  std::string ignored;

  for (const sdk::PlatformName &name : sdk::platformNames())
    platforms.push_back(name.directory);

  return makePlan(index, platforms, {}, everything, ignored, extension);
}

// Where the SDKs are, for the messages: the application, or the image if it
// has none.
std::string appLabel(const Plan &plan) {
  if (!plan.label.empty())
    return plan.label;

  return plan.app.empty() ? std::string("the disk image") : plan.app;
}

std::string capital(std::string text) {
  if (!text.empty() && text[0] >= 'a' && text[0] <= 'z')
    text[0] = static_cast<char>(text[0] - 'a' + 'A');

  return text;
}

std::string displayName(const OutputPlan &output) {
  return output.package ? output.fileName : output.name;
}

// The names of the SDKs, one for each line, with a second column.
std::string columns(const Plan &everything,
                    const std::vector<std::string> &second) {
  size_t width = 0;

  for (const OutputPlan &output : everything.outputs)
    width = std::max(width, displayName(output).size());

  std::string text;

  for (size_t i = 0; i < everything.outputs.size(); i++) {
    const std::string name = displayName(everything.outputs[i]);
    text += "\n  " + name + std::string(width + 3 - name.size(), ' ') +
            second[i];
  }

  return text;
}

// The header of the columns after the names: the state, the tar data that
// was read from the input so far, the size of the output so far, and the
// speed of the tar data. The widths are those of the rows (see
// rowState() in tarballs.cpp).
std::string tableColumns() {
  return "State           " "Tar data" "    " "  Output" "  Rate";
}

// A table of the SDKs of a plan, for -v: name, platform, size, where the
// libc++ headers come from, and whether the manual pages of the toolchain
// are added. The size is right-aligned. The lines end with "\n".
std::string detailTable(const Plan &plan) {
  std::vector<std::vector<std::string> > rows;
  rows.push_back({"SDK", "platform", "size", "libc++", "man pages"});

  for (const OutputPlan &output : plan.outputs) {
    if (output.package) {
      rows.push_back(
          {output.fileName, "-", util::formatBytes(output.bytes), "-", "-"});
      continue;
    }

    rows.push_back(
        {output.name, output.platform, util::formatBytes(output.bytes),
         output.libcxx && output.toolchainLibcxx
             ? "toolchain"
             : output.ownLibcxx ? "SDK" : "-",
         output.man && output.toolchainMan ? "yes" : "no"});
  }

  std::vector<size_t> width(5, 0);

  for (const std::vector<std::string> &row : rows) {
    for (size_t i = 0; i < row.size(); i++)
      width[i] = std::max(width[i], row[i].size());
  }

  std::string text;

  for (const std::vector<std::string> &row : rows) {
    std::string line = "  ";

    for (size_t i = 0; i < row.size(); i++) {
      const std::string pad(width[i] - row[i].size(), ' ');
      // Only the size is right-aligned.
      line += i == 2 ? pad + row[i] : row[i] + pad;
      line += i + 1 < row.size() ? "  " : "";
    }

    while (!line.empty() && line[line.size() - 1] == ' ')
      line.erase(line.size() - 1);

    text += line + "\n";
  }

  return text;
}

} // unnamed namespace

double secondsSince(std::chrono::steady_clock::time_point since) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       since).count();
}

bool runPlan(const std::string &path, const Index &index,
             const RunOptions &options, std::ostream &out, Reporter &report,
             std::chrono::steady_clock::time_point started,
             SdkWriter &writer, std::string &error) {
  Plan plan;
  std::vector<std::string> platforms = options.platforms;

  if (options.list) {
    platforms.clear();

    for (const sdk::PlatformName &name : sdk::platformNames())
      platforms.push_back(name.directory);
  }

  const std::string extension =
      options.extract.format == FORMAT_GZ ? ".tar.gz" : ".tar.xz";

  std::vector<std::string> required;

  if (!options.list) {
    required = options.namedPlatforms;

    // As gen_sdk_package.sh, macOS is needed also with "all".
    if (std::find(platforms.begin(), platforms.end(), "MacOSX") !=
        platforms.end())
      required.push_back("MacOSX");
  }

  if (!makePlan(index, platforms, required, plan, error, extension)) {
    error = path + ": " + error;
    return false;
  }

  if (options.list) {
    // The listing is the output of the program.
    std::vector<std::string> option;

    for (const OutputPlan &output : plan.outputs)
      option.push_back("-p " + sdk::optionOf(output.platform));

    out << capital(appLabel(plan)) << " has "
        << util::plural(plan.outputs.size(), "SDK", "SDKs") << ":"
        << columns(plan, option) << "\n";

    // With -v the details of each SDK follow, as a table.
    if (report.shows(VERBOSE))
      out << "\n" << detailTable(plan);

    if (!out.flush()) {
      error = "cannot write the listing";
      return false;
    }

    return true;
  }

  // All SDKs of the application, and which of them are written.
  Plan everything;

  if (!planEverything(index, extension, everything))
    everything = plan;

  ExtractOptions extractOptions = options.extract;
  extractOptions.reporter = &report;
  size_t tarballs = 0;

  for (const OutputPlan &output : plan.outputs)
    tarballs += output.package ? 0 : 1;

  const uint64_t available = platform::getAvailableMemory();
  const uint64_t processLimit = platform::getProcessMemoryLimit();

  // Without -j the number of processors, if the memory is enough.
  if (options.jobsAuto) {
    const ThreadChoice choice =
        chooseThreads(options.extract.jobs, available, tarballs,
                      options.extract.level, options.extract.format,
                      processLimit);
    extractOptions.jobs = choice.threads;

    if (available == 0 && processLimit == 0) {
      report.line(VERBOSE,
                  "  The available memory is not known: using " +
                      util::plural(choice.threads, "thread", "threads"));
    } else {
      report.line(VERBOSE,
                  "  Memory: " +
                      (available != 0
                           ? util::formatBytes(available) + " available, "
                           : std::string()) +
                      (choice.processLimited
                           ? util::formatBytes(processLimit) +
                                 " addressable by this process, "
                           : std::string()) +
                      util::formatBytes(choice.limit) + " may be used; " +
                      util::plural(choice.threads, "thread", "threads") +
                      " need about " + util::formatBytes(choice.estimate));
    }

    if (choice.reduced)
      report.line(NORMAL, "Using " + std::to_string(choice.threads) +
                              " threads instead of " +
                              std::to_string(options.extract.jobs) +
                              ": about " +
                              util::formatBytes(
                                  usableMemory(available, processLimit)) +
                              (choice.processLimited
                                   ? " of memory can be addressed"
                                   : " of memory is available"));
  } else {
    const uint64_t usable = usableMemory(available, processLimit);
    const uint64_t needed =
        estimateMemory(options.extract.jobs, tarballs, options.extract.level,
                       options.extract.format);

    if (tarballs != 0 && usable != 0 &&
        needed > usable / 100 * UsableMemoryPercent)
      report.line(NORMAL,
                  "Warning: " +
                      util::plural(options.extract.jobs, "thread", "threads") +
                      " need about " + util::formatBytes(needed) +
                      " of memory, but only " +
                      util::formatBytes(usable / 100 * UsableMemoryPercent) +
                      " may be used (" +
                      util::formatBytes(usable) +
                      (processLimit != 0 && processLimit == usable
                           ? " addressable by this process"
                           : " available") +
                      "); the run may fail");
  }

  // The threads and the memory are said before the table: a line after it
  // would end the table that is rewritten in place.
  if (tarballs != 0) {
    const uint64_t blockSize =
        extractOptions.format == FORMAT_GZ
            ? compress::GzipBlockSize
            : compress::xzBlockSize(extractOptions.level);
    report.line(NORMAL,
                "Threads: " + std::to_string(extractOptions.jobs) + ", " +
                    (extractOptions.format == FORMAT_GZ ? "gzip" : "xz") +
                    " blocks of " + util::formatBinaryBytes(blockSize) +
                    ", memory: up to " +
                    util::formatBytes(estimateMemory(
                        extractOptions.jobs, tarballs, extractOptions.level,
                        extractOptions.format)));
  }

  std::vector<std::string> action;
  size_t written = 0;

  for (const OutputPlan &output : everything.outputs) {
    bool chosen = false;

    for (const OutputPlan &selected : plan.outputs)
      chosen = chosen || (selected.name == output.name &&
                          selected.fileName == output.fileName);

    action.push_back(chosen ? "write" : "skip");
    written += chosen ? 1 : 0;
  }

  std::vector<std::string> labels;

  for (const OutputPlan &output : everything.outputs)
    labels.push_back(displayName(output));

  report.beginTable(
      "Found " +
          (everything.outputs.empty()
               ? std::string("no SDKs")
               : util::plural(everything.outputs.size(), "SDK", "SDKs")) +
          " in " + appLabel(plan) + ", writing " +
          (written == everything.outputs.size() && written != 0
               ? std::string("all")
               : std::to_string(written)) +
          " to " + options.extract.outputDir +
          (everything.outputs.empty() ? "" : ":"),
      labels, action, tableColumns());

  if (!options.force) {
    for (const OutputPlan &output : plan.outputs) {
      const std::string target =
          util::joinPath(options.extract.outputDir, output.fileName);

      if (util::pathExists(target)) {
        error = target + " exists (use -f to overwrite it)";
        return false;
      }
    }
  }

  if (report.shows(VERBOSE)) {
    const std::string table = detailTable(plan);
    size_t start = 0;

    while (start < table.size()) {
      const size_t end = table.find('\n', start);
      report.line(VERBOSE, table.substr(start, end - start));
      start = end + 1;
    }
  }

  // A failure deletes the temporary files when 'outputs' goes away.
  PendingFiles outputs(options.extract.outputDir, options.force);

  if (!writer.write(plan, extractOptions, outputs, error)) {
    error = path + ": " + error;
    return false;
  }

  writer.report(report);

  if (!outputs.publish(&report, error)) {
    error = path + ": " + error;
    return false;
  }

  const std::vector<std::string> created = outputs.paths();
  uint64_t totalSize = 0;

  for (const std::string &name : created)
    totalSize += sizeOf(name);

  bool packages = false;

  for (const OutputPlan &output : plan.outputs)
    packages = packages || output.package;

  report.line(NORMAL,
              "Done: " +
                  (packages
                       ? util::plural(created.size(), "file", "files")
                       : util::plural(created.size(), "tarball", "tarballs")) +
                  ", " + util::formatBytes(totalSize) + ", in " +
                  util::formatSeconds(secondsSince(started)) + " (" +
                  util::plural(extractOptions.jobs, "thread", "threads") + ")");
  return true;
}

} // namespace extract
