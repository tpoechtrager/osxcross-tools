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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include "program/options.h"

namespace program {

const char *const Usage =
    "Usage: pkgutil [OPTIONS] [COMMANDS] ...\n"
    "\n"
    "Options:\n"
    "  --help                 Show this usage guide\n"
    "  --version              Show the commit and build date\n"
    "  --verbose, -v          Show contextual information and format for easy "
    "reading\n"
    "  --force, -f            Perform all operations without asking for "
    "confirmation\n"
    "  --volume PATH          Perform all operations on the specified volume\n"
    "  --edit-pkg PKGID       Adjust properties of package PKGID using "
    "--learn PATH\n"
    "  --only-files           List only files (not directories) in --files "
    "listing\n"
    "  --only-dirs            List only directories (not files) in --files "
    "listing\n"
    "  --regexp               Try all PKGID arguments as regular expressions\n"
    "\n"
    "Receipt Database Commands:\n"
    "  --pkgs, --packages     List all currently installed package IDs on "
    "--volume\n"
    "  --pkgs-plist           List all package IDs on --volume in plist "
    "format\n"
    "  --pkgs=REGEXP          List package IDs on --volume that match REGEXP\n"
    "  --groups               List all GROUPIDs on --volume\n"
    "  --groups-plist         List all GROUPIDs on --volume in plist format\n"
    "  --group-pkgs GROUPID   List all PKGIDs in GROUPID\n"
    "  --files PKGID          List files installed by the specified package\n"
    "  --lsbom PKGID          List files in the same format as 'lsbom -s'\n"
    "  --pkg-groups PKGID     List all GROUPIDs that PKGID is a member of\n"
    "  --export-plist PKGID   Print all info about PKGID in plist format\n"
    "  --pkg-info PKGID       Show metadata about PKGID\n"
    "  --pkg-info-plist PKGID Show metadata about PKGID in plist format\n"
    "  --file-info PATH       Show metadata known about PATH\n"
    "  --file-info-plist PATH Show metadata known about PATH in plist format\n"
    "  --forget PKGID         Discard receipt data for the specified package\n"
    "  --learn PATH           Update --edit-pkg PKGID with actual metadata "
    "from PATH\n"
    "\n"
    "File Commands:\n"
    "  --expand PKG DIR       Expand the flat package PKG to DIR\n"
    "  --expand-full PKG DIR  Expand the flat package PKG to DIR, including "
    "Payloads\n"
    "  --flatten DIR PKG      Flatten the files at DIR as PKG\n"
    "  --flatten-full DIR PKG Flatten the files at DIR as PKG, including "
    "Payloads\n"
    "  --bom PATH             Extract any Bom files from the pkg at PATH into "
    "/tmp\n"
    "  --payload-files PATH   List the paths archived within the (m)pkg at "
    "PATH\n"
    "  --check-signature PATH Validate the signature of the pkg at PATH and "
    "print certificate information\n"
    "\n";

namespace {

struct Option {
  const char *name;
  // 0: none, 1: one argument, 2: two, -1: an optional "=value"
  int arguments;
  bool command;
  bool receipt;
};

// The options and commands of the usage text. The commands of the receipt
// database are known, so that they are refused with a message instead of
// as unknown.
const Option Known[] = {
    {"help", 0, false, false},
    {"verbose", 0, false, false},
    {"force", 0, false, false},
    {"volume", 1, false, false},
    {"edit-pkg", 1, false, false},
    {"only-files", 0, false, false},
    {"only-dirs", 0, false, false},
    {"regexp", 0, false, false},
    {"pkgs", -1, true, true},
    {"packages", 0, true, true},
    {"pkgs-plist", 0, true, true},
    {"groups", 0, true, true},
    {"groups-plist", 0, true, true},
    {"group-pkgs", 1, true, true},
    {"files", 1, true, true},
    {"lsbom", 1, true, true},
    {"pkg-groups", 1, true, true},
    {"export-plist", 1, true, true},
    {"pkg-info", 1, true, true},
    {"pkg-info-plist", 1, true, true},
    {"file-info", 1, true, true},
    {"file-info-plist", 1, true, true},
    {"forget", 1, true, true},
    {"learn", 1, true, true},
    {"expand", 2, true, false},
    {"expand-full", 2, true, false},
    {"flatten", 2, true, false},
    {"flatten-full", 2, true, false},
    {"bom", 1, true, false},
    {"payload-files", 1, true, false},
    {"check-signature", 1, true, false},
};

} // unnamed namespace

bool isReceiptCommand(const std::string &command) {
  for (const Option &option : Known) {
    if (command == option.name)
      return option.receipt;
  }

  return false;
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  error.clear();

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    // Apple's pkgutil ignores arguments that no option takes.
    if (arg.size() < 2 || arg[0] != '-')
      continue;

    if (arg == "-v" || arg == "-f")
      continue;

    if (arg == "-h") {
      options.help = true;
      return true;
    }

    if (arg[1] != '-')
      return false;

    const size_t equals = arg.find('=');
    const std::string name =
        arg.substr(2, equals == std::string::npos ? equals : equals - 2);
    // Not in Known: only the complete name, so that --ver stays --verbose.
    if (name == "version") {
      if (equals != std::string::npos) {
        error = "option `--version' doesn't allow an argument";
        return false;
      }

      options.version = true;
      return true;
    }

    const Option *found = nullptr;
    size_t matches = 0;

    for (const Option &option : Known) {
      const std::string full = option.name;

      if (full == name) {
        found = &option;
        matches = 1;
        break;
      }

      if (!name.empty() && full.compare(0, name.size(), name) == 0) {
        found = &option;
        ++matches;
      }
    }

    if (matches == 0) {
      error = "unrecognized option `--" + name + "'";
      return false;
    }

    if (matches > 1) {
      error = "option `--" + name + "' is ambiguous";
      return false;
    }

    size_t needed =
        found->arguments > 0 ? static_cast<size_t>(found->arguments) : 0;
    std::vector<std::string> values;

    if (equals != std::string::npos && found->arguments > 0) {
      values.push_back(arg.substr(equals + 1));
      --needed;
    }

    if (equals != std::string::npos && found->arguments == 0) {
      error = std::string("option `--") + found->name +
              "' doesn't allow an argument";
      return false;
    }

    if (needed > args.size() - i - 1) {
      error = std::string("option `--") + found->name +
              "' requires an argument";
      return false;
    }

    while (needed > 0) {
      values.push_back(args[++i]);
      --needed;
    }

    if (std::string(found->name) == "help") {
      options.help = true;
      return true;
    }

    if (found->command) {
      Command command;
      command.name = found->name;
      command.operands = values;
      options.commands.push_back(command);
    }
  }

  return true;
}

} // namespace program
