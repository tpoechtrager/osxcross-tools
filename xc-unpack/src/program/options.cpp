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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "program/options.h"

#include <cstdlib>

#include "common/formats/extract/names.h"

namespace program {

namespace {

bool parseNumber(const std::string &text, unsigned long &value) {
  if (text.empty() || text.size() > 9)
    return false;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;
  }

  value = strtoul(text.c_str(), nullptr, 10);
  return true;
}

// A decimal number of bytes that fits in 63 bits.
bool parseSize(const std::string &text, uint64_t &value) {
  if (text.empty() || text.size() > 19)
    return false;

  uint64_t result = 0;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;

    result = result * 10 + static_cast<uint64_t>(c - '0');
  }

  if (result > static_cast<uint64_t>(INT64_MAX))
    return false;

  value = result;
  return true;
}

} // unnamed namespace

std::string usage() {
  return "usage: xc-unpack [options] <command> <file> [arguments]\n"
         "\n"
         "commands:\n"
         "  info <file>              the format and its structure\n"
         "  ls <file> [-s]           the entries (-s: SHA-1 of the content)\n"
         "  x <file> [-C <dir>] [-f] [--] [<path>...]\n"
         "                           extract into a directory (default: the "
         "current one)\n"
         "  cat <file> [<path>]      one entry, or the decoded stream, to "
         "the standard output\n"
         "  dump <image> <n>         partition n (from 0) of a disk image\n"
         "  bench <file> <threads>   decode the whole disk image, .xip or AEA "
         "file with\n"
         "                           that many threads\n"
         "  rsrc <image> <path>      the resource fork of a file of the "
         "HFS+ or APFS volume\n"
         "\n"
         "options:\n"
         "  --format <name>   do not detect the format (" +
         detect::formatNames() +
         ")\n"
         "  --no-verify       skip the optional checks of the data (AEA "
         "segments, XAR members,\n"
         "                    data of sealed APFS volumes)\n"
         "  --volume <v>      ls, cat, x, rsrc: the APFS volume, by name or "
         "number\n"
         "  --verify-signature\n"
         "                    require Apple's signature on an .aea, .xip "
         "or .pkg file\n"
         "  --raw             ls: write paths and link targets as they are\n"
         "  -C <dir>          x: the target directory (default: .); it is "
         "created if it\n"
         "                    does not exist, and may have content\n"
         "  -f                x: replace existing files and symbolic links "
         "(directories\n"
         "                    are never replaced; without -f an existing "
         "name is an error)\n"
         "  --max-size <n>    x: stop after n bytes of file data (default "
         "68719476736)\n"
         "  -j, --jobs <n>    x, ls, cat: the threads that decode AEA segments "
         "and pbzx\n"
         "                    chunks; x of a disk image: the threads that read "
         "ahead\n"
         "                    (default: the processors, at most 8)\n"
         "  -v, --verbose     tell what was checked and what was not; x: list "
         "the entries\n"
         "  -h, --help        this text\n"
         "  --version         the commit and build date of this xc-unpack\n";
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  std::vector<std::string> positional;
  bool hash = false;
  bool hasDirectory = false, hasMaxSize = false, hasJobs = false;
  bool hasReplace = false;

  for (size_t i = 0; i < args.size(); i++) {
    const std::string &arg = args[i];

    if (arg == "--") {
      positional.insert(positional.end(), args.begin() + i + 1, args.end());
      break;
    }

    if (arg == "-h" || arg == "--help") {
      options.help = true;
      return true;
    }

    if (arg == "--version") {
      options.version = true;
      return true;
    }

    if (arg == "-v" || arg == "--verbose") {
      options.verbose = true;
    } else if (arg == "-s") {
      hash = true;
    } else if (arg == "--raw") {
      options.request.raw = true;
    } else if (arg == "--volume" || arg.compare(0, 9, "--volume=") == 0) {
      if (arg == "--volume") {
        if (i + 1 >= args.size()) {
          error = "--volume needs a name or number";
          return false;
        }

        options.request.volume = args[++i];
      } else {
        options.request.volume = arg.substr(9);
      }

      options.request.hasVolume = true;
    } else if (arg == "--no-verify") {
      options.request.verify = false;
    } else if (arg == "--verify-signature") {
      options.request.verifySignature = true;
    } else if (arg == "-f") {
      options.request.replace = true;
      hasReplace = true;
    } else if (arg == "-C") {
      if (i + 1 >= args.size() || args[i + 1].empty()) {
        error = "-C needs a directory";
        return false;
      }

      options.request.directory = args[++i];
      hasDirectory = true;
    } else if (arg == "-j" || arg == "--jobs" ||
               (arg.size() > 2 && arg.compare(0, 2, "-j") == 0)) {
      std::string text;

      if (arg.size() > 2 && arg[1] == 'j')
        text = arg.substr(2);
      else if (i + 1 < args.size())
        text = args[++i];

      unsigned long jobs = 0;

      if (!parseNumber(text, jobs) || jobs == 0 || jobs > 1024) {
        error = "-j needs a number of threads from 1 to 1024";
        return false;
      }

      options.request.jobs = static_cast<unsigned>(jobs);
      hasJobs = true;
    } else if (arg == "--max-size") {
      if (i + 1 >= args.size() ||
          !parseSize(args[i + 1], options.request.maxSize)) {
        error = "--max-size needs a number of bytes";
        return false;
      }

      i++;
      hasMaxSize = true;
    } else if (arg == "--format" || arg.compare(0, 9, "--format=") == 0) {
      std::string name;

      if (arg == "--format") {
        if (i + 1 >= args.size()) {
          error = "--format needs a name";
          return false;
        }

        name = args[++i];
      } else {
        name = arg.substr(9);
      }

      if (!detect::parseFormatName(name, options.format)) {
        error = "unknown format name '" + name + "' (" +
                detect::formatNames() + ")";
        return false;
      }

      options.forced = true;
    } else if (arg.size() > 1 && arg[0] == '-') {
      error = "unknown option '" + arg + "'";
      return false;
    } else {
      positional.push_back(arg);
    }
  }

  if (positional.empty()) {
    error = "no command";
    return false;
  }

  options.command = positional[0];
  const std::string &command = options.command;
  size_t least = 1, most = 1;

  if (command == "info") {
    least = most = 1;
  } else if (command == "ls") {
    least = most = 1;
  } else if (command == "cat") {
    least = 1;
    most = 2;
  } else if (command == "dump" || command == "bench" || command == "rsrc") {
    least = most = 2;
  } else if (command == "x") {
    least = 1;
    most = positional.size();
  } else {
    error = "unknown command '" + command + "'";
    return false;
  }

  if (options.request.verifySignature && !options.request.verify) {
    error = "--verify-signature and --no-verify exclude each other";
    return false;
  }

  if (options.request.verifySignature && command != "info" &&
      command != "ls" && command != "cat" && command != "x") {
    error = "--verify-signature is only for info, ls, cat and x";
    return false;
  }

  if (options.request.hasVolume && command != "ls" && command != "cat" &&
      command != "x" && command != "rsrc") {
    error = "--volume is only for ls, cat, x and rsrc";
    return false;
  }

  if (hash && command != "ls") {
    error = "-s is only for ls";
    return false;
  }

  if (options.request.raw && command != "ls") {
    error = "--raw is only for ls";
    return false;
  }

  if (hasJobs && command != "x" && command != "ls" && command != "cat") {
    error = "-j is only for x, ls and cat";
    return false;
  }

  if (command != "x" && (hasDirectory || hasMaxSize || hasReplace)) {
    error = std::string(hasDirectory ? "-C"
                                     : hasReplace ? "-f" : "--max-size") +
            " is only for x";
    return false;
  }

  if (command == "x" && !hasDirectory)
    options.request.directory = ".";

  if (positional.size() < least + 1 || positional.size() > most + 1) {
    error = "'" + command + "' takes " +
            (command == "info" || command == "ls"
                 ? "a file"
                 : command == "x" ? "a file and optional paths"
                 : command == "cat" ? "a file and an optional path"
                                    : "a file and one more argument");
    return false;
  }

  options.file = positional[1];
  options.request.hash = hash;
  unsigned long number = 0;

  if (command == "cat" || command == "rsrc") {
    if (positional.size() > 2) {
      options.request.hasPath = true;
      options.request.path = positional[2];
    }
  } else if (command == "x") {
    for (size_t i = 2; i < positional.size(); i++) {
      std::vector<std::string> components;
      std::string reason;

      if (!unpack::splitName(positional[i], components, reason)) {
        error = "'" + positional[i] + "': " + reason;
        return false;
      }

      options.request.selection.push_back(
          unpack::joinName(components, components.size()));
    }
  } else if (command == "dump") {
    if (!parseNumber(positional[2], number)) {
      error = "the partition must be a number";
      return false;
    }

    options.request.partition = number;
  } else if (command == "bench") {
    if (!parseNumber(positional[2], number) || number == 0 || number > 1024) {
      error = "the number of threads must be from 1 to 1024";
      return false;
    }

    options.request.threads = static_cast<unsigned>(number);
  }

  return true;
}

} // namespace program
