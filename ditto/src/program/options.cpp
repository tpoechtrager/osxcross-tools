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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "program/options.h"

#include <cstdlib>

#include "common/base/util/text.h"

namespace program {

namespace {

enum Id {
  HELP,
  VERBOSE,
  VERY_VERBOSE,
  ONE_FILE_SYSTEM,
  CREATE_ARCHIVE,
  EXTRACT_ARCHIVE,
  USE_GZIP,
  USE_BZIP2,
  PKZIP,
  KEEP_PARENT,
  ARCH,
  BOM,
  RSRC,
  NORSRC,
  EXTATTR,
  NOEXTATTR,
  QTN,
  NOQTN,
  NOACL,
  SEQUESTER,
  LEVEL,
  PASSWORD,
  IGNORED,
  UNSUPPORTED
};

struct Option {
  const char *name;
  Id id;
  bool value;
};

const Option LongOptions[] = {
    {"help", HELP, false},
    {"keepParent", KEEP_PARENT, false},
    {"arch", ARCH, true},
    {"bom", BOM, true},
    {"lang", UNSUPPORTED, true},
    {"outBom", UNSUPPORTED, true},
    {"rsrc", RSRC, false},
    {"norsrc", NORSRC, false},
    {"extattr", EXTATTR, false},
    {"noextattr", NOEXTATTR, false},
    {"qtn", QTN, false},
    {"noqtn", NOQTN, false},
    {"acl", IGNORED, false},
    {"noacl", NOACL, false},
    {"sequesterRsrc", SEQUESTER, false},
    {"zlibCompressionLevel", LEVEL, true},
    {"password", PASSWORD, false},
    {"hfsCompression", IGNORED, false},
    {"nohfsCompression", IGNORED, false},
    {"preserveHFSCompression", IGNORED, false},
    {"nopreserveHFSCompression", IGNORED, false},
    {"nocache", IGNORED, false},
    {"nonAtomicCopies", UNSUPPORTED, false},
    {"segmentLargeFiles", UNSUPPORTED, false},
    {"persistRootless", IGNORED, false},
    {"nopersistRootless", IGNORED, false},
    {"keepBinaries", UNSUPPORTED, false},
    {"keepBinariesList", UNSUPPORTED, true},
    {"keepBinariesPattern", UNSUPPORTED, true},
    {"clone", IGNORED, false},
    {"noclone", IGNORED, false},
};

struct ShortOption {
  char letter;
  Id id;
};

const ShortOption ShortOptions[] = {
    {'h', HELP},           {'v', VERBOSE},         {'V', VERY_VERBOSE},
    {'X', ONE_FILE_SYSTEM}, {'c', CREATE_ARCHIVE}, {'x', EXTRACT_ARCHIVE},
    {'z', USE_GZIP},       {'j', USE_BZIP2},       {'k', PKZIP},
};

// What the command line said, before it is checked.
struct Given {
  bool create = false;
  bool extract = false;
  bool rsrc = false;
  bool norsrc = false;
  int extattr = -1; // the last one of --extattr and --noextattr
  int qtn = -1;
  bool noacl = false;
  bool password = false;
  std::string unsupported; // the first option that is not supported
  std::vector<std::string> operands;
};

// Sets what one option says; false with the message of a bad value.
bool apply(Id id, const std::string &name, const std::string &value,
           Options &options, Given &given, std::string &error) {
  switch (id) {
  case VERBOSE:
    options.verbosity = options.verbosity > 1 ? options.verbosity : 1;
    break;
  case VERY_VERBOSE:
    options.verbosity = 2;
    break;
  case ONE_FILE_SYSTEM:
    options.oneFileSystem = true;
    break;
  case CREATE_ARCHIVE:
    given.create = true;
    break;
  case EXTRACT_ARCHIVE:
    given.extract = true;
    break;
  case USE_GZIP:
    options.compression = GZIP;
    break;
  case USE_BZIP2:
    options.compression = BZIP2;
    break;
  case PKZIP:
    options.pkzip = true;
    break;
  case KEEP_PARENT:
    options.keepParent = true;
    break;
  case ARCH:
    options.archs.push_back(value);
    break;
  case BOM:
    options.bom = value;
    break;
  case RSRC:
    given.rsrc = true;
    break;
  case NORSRC:
    given.norsrc = true;
    break;
  case EXTATTR:
  case NOEXTATTR:
    given.extattr = id == EXTATTR;
    break;
  case QTN:
  case NOQTN:
    given.qtn = id == QTN;
    break;
  case NOACL:
    given.noacl = true;
    break;
  case SEQUESTER:
    options.sequester = true;
    break;
  case LEVEL: {
    char *end = nullptr;
    const long level = strtol(value.c_str(), &end, 10);

    if (value.empty() || *end != '\0') {
      error = "Invalid zlib compression level argument: " + value;
      return false;
    }

    if (level > 9) {
      error = "Invalid zlib compression level: " + value;
      return false;
    }

    // Negative values are the default, as zlib takes -1.
    options.level = level < 0 ? 6 : static_cast<int>(level);
    break;
  }
  case PASSWORD:
    given.password = true;
    break;
  case UNSUPPORTED:
    if (given.unsupported.empty())
      given.unsupported = "--" + name;

    break;
  case HELP:
  case IGNORED:
    break;
  }

  return true;
}

// The long option that 'name' is or abbreviates; null if there is none or
// more than one.
const Option *findLong(const std::string &name, bool &ambiguous) {
  const Option *found = nullptr;
  size_t count = 0;

  for (const Option &option : LongOptions) {
    if (name == option.name)
      return &option;

    if (util::startsWith(option.name, name)) {
      found = &option;
      count++;
    }
  }

  ambiguous = count > 1;
  return count == 1 ? found : nullptr;
}

copy::Policy makePolicy(const Given &given, bool noRsrc) {
  copy::Policy policy;
  const bool reduced = (given.norsrc && !given.rsrc) || noRsrc;

  if (reduced) {
    policy.reduced = true;
    policy.rsrc = given.rsrc;
    policy.extattr = policy.quarantine = policy.acl = false;
  }

  if (given.extattr >= 0)
    policy.extattr = given.extattr != 0;

  if (given.qtn >= 0)
    policy.quarantine = given.qtn != 0;

  if (given.noacl)
    policy.acl = false;

  return policy;
}

} // unnamed namespace

const char *getUsage() {
  return "Usage: ditto [ <options> ] src [ ... src ] dst\n"
         "\n"
         "    <options> are any of:\n"
         "    -h, --help                     print full usage\n"
         "    -v                             print a line for each source\n"
         "    -V                             print a line for every file\n"
         "    -X                             do not descend into directories "
         "of another\n"
         "                                   file system\n"
         "\n"
         "    -c                             create an archive at dst "
         "(default: CPIO)\n"
         "    -x                             the sources are archives\n"
         "    -z                             compress a CPIO archive with "
         "gzip\n"
         "    -j                             compress a CPIO archive with "
         "bzip2\n"
         "    -k                             the archive is a PKZip archive\n"
         "    --keepParent                   keep the name of the source "
         "directory in\n"
         "                                   the archive\n"
         "    --sequesterRsrc                put resources into __MACOSX "
         "(PKZip only)\n"
         "    --zlibCompressionLevel <num>   the compression of a PKZip "
         "archive, 0 to 9\n"
         "    --arch <arch>                  thin universal files to <arch>; "
         "may be given\n"
         "                                   more than once\n"
         "    --bom <file>                   copy only what the bill of "
         "materials lists\n"
         "\n"
         "    --rsrc, --norsrc               resource forks and Finder "
         "information\n"
         "    --extattr, --noextattr         extended attributes\n"
         "    --qtn, --noqtn                 quarantine information\n"
         "    --acl, --noacl                 access control lists\n"
         "\n"
         "Environment:\n"
         "    DITTONORSRC                    keep no metadata\n";
}

ParseResult parseOptions(const std::vector<std::string> &args, bool noRsrc,
                         Options &options, std::string &error) {
  Given given;
  bool operandsOnly = false;

  if (args.empty())
    return PRINT_USAGE;

  for (size_t i = 0; i < args.size(); i++) {
    const std::string &arg = args[i];

    if (operandsOnly || arg.size() < 2 || arg[0] != '-') {
      given.operands.push_back(arg);
      continue;
    }

    if (arg == "--") {
      operandsOnly = true;
      continue;
    }

    if (arg[1] == '-') {
      const size_t equals = arg.find('=');
      const std::string name =
          arg.substr(2, equals == std::string::npos ? equals : equals - 2);
      bool ambiguous = false;
      const Option *option = findLong(name, ambiguous);

      if (!option || (!option->value && equals != std::string::npos)) {
        if (ambiguous)
          error = "option `--" + name + "' is ambiguous";
        else if (option)
          error = "option `--" + name + "' doesn't allow an argument";
        else
          error = "unrecognized option `" + arg + "'";

        return USAGE_ERROR;
      }

      std::string value;

      if (equals != std::string::npos) {
        value = arg.substr(equals + 1);
      } else if (option->value) {
        if (i + 1 == args.size()) {
          error = std::string("option `--") + option->name +
                  "' requires an argument";
          return USAGE_ERROR;
        }

        value = args[++i];
      }

      if (option->id == HELP)
        return PRINT_USAGE;

      if (!apply(option->id, option->name, value, options, given, error))
        return VALUE_ERROR;

      continue;
    }

    for (size_t at = 1; at < arg.size(); at++) {
      const ShortOption *found = nullptr;

      for (const ShortOption &option : ShortOptions) {
        if (option.letter == arg[at])
          found = &option;
      }

      if (!found) {
        error = std::string("invalid option -- ") + arg[at];
        return USAGE_ERROR;
      }

      if (found->id == HELP)
        return PRINT_USAGE;

      apply(found->id, "", "", options, given, error);
    }
  }

  options.mode = given.extract ? EXTRACT : given.create ? CREATE : COPY;
  options.policy = makePolicy(given, noRsrc);

  if (given.operands.size() < 2) {
    error = "No destination";
    return USAGE_ERROR;
  }

  options.destination = given.operands.back();
  given.operands.pop_back();
  options.sources = given.operands;

  if (options.mode == COPY) {
    const char *letter = options.pkzip                   ? "-k"
                         : options.compression == GZIP   ? "-z"
                         : options.compression == BZIP2 ? "-j"
                                                         : nullptr;

    if (letter) {
      error = std::string(letter) + " requires -x or -c";
      return USAGE_ERROR;
    }
  }

  if (options.pkzip && options.compression != NONE) {
    error = std::string(options.compression == GZIP ? "-z" : "-j") +
            " is only for cpio archives";
    return USAGE_ERROR;
  }

  if (options.mode == CREATE && options.sources.size() > 1) {
    error = "Can't archive multiple sources";
    return USAGE_ERROR;
  }

  if (options.keepParent && options.mode != CREATE) {
    error = "--keepParent only works with -c";
    return USAGE_ERROR;
  }

  if (options.sequester && !options.pkzip) {
    error = "--sequesterRsrc is only for PKZip archives";
    return USAGE_ERROR;
  }

  if (!given.unsupported.empty()) {
    error = given.unsupported + " is not supported";
    return VALUE_ERROR;
  }

  if (given.password && options.mode != CREATE) {
    error = "--password is not supported";
    return VALUE_ERROR;
  }

  if (options.mode == EXTRACT &&
      (!options.archs.empty() || !options.bom.empty())) {
    error = std::string(options.archs.empty() ? "--bom" : "--arch") +
            " is not supported with -x";
    return VALUE_ERROR;
  }

  return PARSED;
}

} // namespace program
