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

} // unnamed namespace

std::string usage() {
  return "usage: xc-unpack [options] <command> <file> [arguments]\n"
         "\n"
         "commands:\n"
         "  info <file>              the format and its structure\n"
         "  ls <file> [-s]           the entries (-s: SHA-1 of the content)\n"
         "  cat <file> [<path>]      one entry, or the decoded stream, to "
         "the standard output\n"
         "  dump <image> <n>         partition n (from 0) of a disk image\n"
         "  bench <image> <threads>  read the whole disk with that many "
         "threads\n"
         "  rsrc <image> <path>      the resource fork of a file of the "
         "HFS+ volume\n"
         "\n"
         "options:\n"
         "  --format <name>   do not detect the format (" +
         detect::formatNames() +
         ")\n"
         "  --no-verify       skip the optional checks of the data (AEA "
         "segments, XAR members)\n"
         "  --raw             ls: write paths and link targets as they are\n"
         "  -v, --verbose     tell what was checked and what was not\n"
         "  -h, --help        this text\n";
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  std::vector<std::string> positional;
  bool hash = false;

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

    if (arg == "-v" || arg == "--verbose") {
      options.verbose = true;
    } else if (arg == "-s") {
      hash = true;
    } else if (arg == "--raw") {
      options.request.raw = true;
    } else if (arg == "--no-verify") {
      options.request.verify = false;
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
  } else {
    error = "unknown command '" + command + "'";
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

  if (positional.size() < least + 1 || positional.size() > most + 1) {
    error = "'" + command + "' takes " +
            (command == "info" || command == "ls"
                 ? "a file"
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
