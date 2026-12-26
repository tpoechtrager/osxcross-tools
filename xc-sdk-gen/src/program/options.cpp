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

#include "program/options.h"

#include <algorithm>
#include <cstdlib>

#include "common/base/platform/platform.h"
#include "sdk/platforms.h"

namespace program {

namespace {

bool parseNumber(const std::string &text, long long minimum, long long maximum,
                 long long &value) {
  if (text.empty() || text.size() > 12)
    return false;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;
  }

  value = std::strtoll(text.c_str(), nullptr, 10);
  return value >= minimum && value <= maximum;
}

std::vector<std::string> splitList(const std::string &text) {
  std::vector<std::string> parts;
  size_t start = 0;

  while (start <= text.size()) {
    size_t comma = text.find(',', start);

    if (comma == std::string::npos)
      comma = text.size();

    if (comma > start)
      parts.push_back(text.substr(start, comma - start));

    start = comma + 1;
  }

  return parts;
}

} // unnamed namespace

// The text with line breaks at spaces, so that the lines are at most 'width'
// columns wide with 'indent' spaces in front of every line but the first.
std::string wrap(const std::string &text, size_t indent, size_t width) {
  std::string out;
  size_t column = indent;
  size_t start = 0;

  while (start < text.size()) {
    size_t end = text.find(' ', start);

    if (end == std::string::npos)
      end = text.size();

    const std::string word = text.substr(start, end - start);

    if (column + word.size() > width && column > indent) {
      // A word that ends in a comma stays at the end of its line.
      if (!out.empty() && out[out.size() - 1] == ' ')
        out.erase(out.size() - 1);

      out += "\n" + std::string(indent, ' ');
      column = indent;
    }

    out += word;
    column += word.size();

    if (end < text.size()) {
      out += ' ';
      column++;
    }

    start = end + 1;
  }

  return out;
}

std::string usage() {
  return "usage: xc-sdk-gen [options] [<input>...]\n"
         "\n"
         "Writes the SDKs of an Xcode as tarballs for OSXCross, such as\n"
         "MacOSX27.3.sdk.tar.gz. An input is an Xcode .xip, .aea or .dmg, a\n"
         "Command Line Tools .dmg, or the directory of an installed Xcode\n"
         "(Xcode.app or its Contents/Developer) or of the Command Line\n"
         "Tools. On macOS, without an input, the installed Xcode is taken:\n"
         "DEVELOPER_DIR, the Xcode of xcode-select, the newest one in\n"
         "/Applications, or else the Command Line Tools.\n"
         "\n"
         "  -o, --output-dir <dir>  where the tarballs go (default: the\n"
         "                          current directory)\n"
         "  -p, --platform <list>   " +
         wrap("comma-separated: " + sdk::optionList() +
                  ", or all (default: all)",
              26, 66) +
         "\n"
         "  -l, --list              list the SDKs in the input and write\n"
         "                          nothing\n"
         "  -j, --jobs <n>          number of threads, as given (default: the\n"
         "                          number of processors, fewer if the\n"
         "                          memory that is available is not enough)\n"
         "      --format <gz|xz>    the compression of the tarballs: gzip\n"
         "                          (default, .tar.gz) or xz (.tar.xz,\n"
         "                          smaller, slower)\n"
         "      --level <n>         compression level: 1 to 12 for gz\n"
         "                          (default: 6), 0 to 9 for xz (default: 5)\n"
         "      --reproducible      the same output for the same input on\n"
         "                          every machine: owner 0:0, modes 0755 and\n"
         "                          0644, times of SOURCE_DATE_EPOCH or\n"
         "                          2000-01-01\n"
         "      --full-scan         decode all of the Content, not only the\n"
         "                          parts with the SDKs (the result is the\n"
         "                          same)\n"
         "      --no-verify         do not check the checksum of the input\n"
         "                          (SHA-1 of an .xip, SHA-256 of each\n"
         "                          segment of an .aea); faster, but\n"
         "                          a damaged download is not noticed\n"
         "      --verify-signature  require Apple's signature on an .xip,\n"
         "                          an .aea, Xcode 6 or 7 SDKs or the\n"
         "                          packages of a Command Line Tools image\n"
         "      --full-index        for an .aea: read all segments in the\n"
         "                          first pass, not only those with the SDKs\n"
         "                          (the result is the same)\n"
         "  -f, --force             overwrite existing tarballs\n"
         "  -v, --verbose           say more about what is done; -vv says\n"
         "                          even more\n"
         "  -q, --quiet             print errors only\n"
         "  -h, --help              print this help\n"
         "      --version           print the commit and build date\n";
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error, bool searchInstalled) {
  options = Options();
  std::vector<std::string> platformOptions;
  bool jobsGiven = false;
  int level = -1;
  int verbose = 0;
  bool quiet = false;
  // The messages show where the tarballs go, so the path is absolute.
  options.run.extract.outputDir = platform::getAbsolutePath(".");
  options.run.extract.format = extract::FORMAT_GZ;

  for (size_t i = 0; i < args.size(); i++) {
    std::string arg = args[i];
    std::string value;
    bool hasValue = false;

    if (arg == "--") {
      for (size_t j = i + 1; j < args.size(); j++)
        options.inputs.push_back(args[j]);

      break;
    }

    if (arg.size() < 2 || arg[0] != '-') {
      options.inputs.push_back(arg);
      continue;
    }

    // -v, -vv and so on
    if (arg.size() > 2 && arg[1] == 'v' &&
        arg.find_first_not_of('v', 1) == std::string::npos) {
      verbose += static_cast<int>(arg.size()) - 1;
      continue;
    }

    // --name=value and -xVALUE
    if (arg[1] == '-') {
      size_t equals = arg.find('=');

      if (equals != std::string::npos) {
        value = arg.substr(equals + 1);
        arg = arg.substr(0, equals);
        hasValue = true;
      }
    } else if (arg.size() > 2 && std::string("ojp").find(arg[1]) !=
                                     std::string::npos) {
      value = arg.substr(2);
      arg = arg.substr(0, 2);
      hasValue = true;
    }

    // The options that take a value.
    const bool takesValue = arg == "-o" || arg == "--output-dir" ||
                            arg == "-p" || arg == "--platform" ||
                            arg == "-j" || arg == "--jobs" ||
                            arg == "--level" || arg == "--format";

    if (takesValue && !hasValue) {
      if (i + 1 >= args.size()) {
        error = "option " + arg + " needs a value";
        return false;
      }

      value = args[++i];
    } else if (!takesValue && hasValue) {
      error = "option " + arg + " takes no value";
      return false;
    }

    long long number = 0;

    if (arg == "-o" || arg == "--output-dir") {
      if (value.empty()) {
        error = "the output directory is empty";
        return false;
      }

      options.run.extract.outputDir =
          platform::getAbsolutePath(platform::normalizePath(value));
    } else if (arg == "-p" || arg == "--platform") {
      std::vector<std::string> names = splitList(value);

      if (names.empty()) {
        error = "no platform in '" + value + "'";
        return false;
      }

      platformOptions.insert(platformOptions.end(), names.begin(),
                             names.end());
    } else if (arg == "-j" || arg == "--jobs") {
      if (!parseNumber(value, 1, 1024, number)) {
        error = "the number of jobs must be from 1 to 1024, not '" + value +
                "'";
        return false;
      }

      options.run.extract.jobs = static_cast<unsigned>(number);
      jobsGiven = true;
    } else if (arg == "--format") {
      if (value == "xz")
        options.run.extract.format = extract::FORMAT_XZ;
      else if (value == "gz")
        options.run.extract.format = extract::FORMAT_GZ;
      else {
        error = "the format must be gz or xz, not '" + value + "'";
        return false;
      }
    } else if (arg == "--level") {
      // The range depends on the format, which may come later.
      if (!parseNumber(value, 0, 12, number)) {
        error = "the compression level must be a number, not '" + value + "'";
        return false;
      }

      level = static_cast<int>(number);
    } else if (arg == "-l" || arg == "--list") {
      options.run.list = true;
    } else if (arg == "--reproducible") {
      options.run.extract.reproducible = true;
    } else if (arg == "--full-scan") {
      options.run.extract.fullScan = true;
    } else if (arg == "--no-verify") {
      options.run.verify = false;
      options.run.extract.verifySegments = false;
    } else if (arg == "--verify-signature") {
      options.run.verifySignature = true;
    } else if (arg == "--full-index") {
      options.run.extract.fullIndex = true;
    } else if (arg == "-f" || arg == "--force") {
      options.run.force = true;
    } else if (arg == "-v" || arg == "--verbose") {
      verbose++;
    } else if (arg == "-q" || arg == "--quiet") {
      quiet = true;
    } else if (arg == "-h" || arg == "--help") {
      options.help = true;
    } else if (arg == "--version") {
      options.version = true;
    } else {
      error = "unknown option " + arg;
      return false;
    }
  }

  if (options.help || options.version)
    return true;

  if (options.run.verifySignature && !options.run.verify) {
    error = "--verify-signature and --no-verify cannot be used together";
    return false;
  }

  if (quiet && verbose > 0) {
    error = "-q and -v cannot be used together";
    return false;
  }

  options.run.verbosity = quiet ? extract::QUIET
                          : verbose >= 2 ? extract::DEBUG
                          : verbose == 1 ? extract::VERBOSE
                                         : extract::NORMAL;

  if (options.run.extract.format == extract::FORMAT_GZ) {
    if (level >= 0 && (level < 1 || level > 12)) {
      error = "the compression level of gz must be from 1 to 12, not '" +
              std::to_string(level) + "'";
      return false;
    }

    options.run.extract.level = level >= 0 ? level : 6;
  } else {
    if (level > 9) {
      error = "the compression level of xz must be from 0 to 9, not '" +
              std::to_string(level) + "'";
      return false;
    }

    options.run.extract.level = level >= 0 ? level : 5;
  }

  if (platformOptions.empty())
    platformOptions.push_back("all");

  std::string unknown;

  if (!sdk::platformDirectories(platformOptions, options.run.platforms,
                                unknown)) {
    error = "unknown platform '" + unknown + "'; the platforms are " +
            sdk::optionList() + ", all";
    return false;
  }

  std::vector<std::string> named;

  for (const std::string &name : platformOptions) {
    if (name != "all")
      named.push_back(name);
  }

  // The names are known: all of them were checked above.
  sdk::platformDirectories(named, options.run.namedPlatforms, unknown);

  if (!jobsGiven) {
    options.run.extract.jobs = platform::getCpuCount();
    options.run.jobsAuto = true;
  }

  if (options.inputs.empty() && !searchInstalled) {
    error = "no input file";
    return false;
  }

  // SOURCE_DATE_EPOCH: seconds, from the environment.
  std::string epoch;

  if (options.run.extract.reproducible &&
      platform::getEnvironment("SOURCE_DATE_EPOCH", epoch) &&
      !epoch.empty()) {
    long long number = 0;

    if (!parseNumber(epoch, 0, 2000000000, number)) {
      error = "SOURCE_DATE_EPOCH is not a number of seconds: \"" + epoch +
              "\"";
      return false;
    }

    options.run.extract.hasSourceDateEpoch = true;
    options.run.extract.sourceDateEpoch = number;
  }

  return true;
}

} // namespace program
