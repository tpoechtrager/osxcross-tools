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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include "program/options.h"

#include "common/base/util/long-options.h"

namespace program {

const char *const Usage =
    "Usage: pkgbuild [options] --root <root-path> <package-output-path>\n"
    "       pkgbuild [options] --component <bundle-path> "
    "<package-output-path>\n"
    "       pkgbuild [options] --nopayload <package-output-path>\n"
    "       pkgbuild --analyze --root <root-path> <plist-output-path>\n"
    "       pkgbuild --version\n\n"
    "Options: --identifier <id>, --version <version>, --install-location "
    "<path>,\n"
    "         --scripts <directory>, --ownership "
    "recommended|preserve|preserve-other,\n"
    "         --component-plist <path>, --filter <regex>, --prior <package>,\n"
    "         --compression legacy|latest, --min-os-version <version>, "
    "--quiet,\n"
    "         --sign <identity>, --keychain <path>, --cert <name>, "
    "--timestamp[=none|<url>]\n\n";

namespace {

const util::LongOption Known[] = {
    {"root", util::NEEDS_VALUE},
    {"nopayload", util::NO_VALUE},
    {"identifier", util::NEEDS_VALUE},
    {"version", util::NEEDS_VALUE},
    {"install-location", util::NEEDS_VALUE},
    {"scripts", util::NEEDS_VALUE},
    {"ownership", util::NEEDS_VALUE},
    {"filter", util::NEEDS_VALUE},
    {"quiet", util::NO_VALUE},
    {"component", util::NEEDS_VALUE},
    {"component-plist", util::NEEDS_VALUE},
    {"analyze", util::NO_VALUE},
    {"prior", util::NEEDS_VALUE},
    {"compression", util::NEEDS_VALUE},
    {"min-os-version", util::NEEDS_VALUE},
    // Apple's last option. It is known so that the abbreviations are
    // ambiguous as with Apple's, and refused.
    {"large-payload", util::NO_VALUE},
    {"sign", util::NEEDS_VALUE},
    {"timestamp", util::OPTIONAL_VALUE},
    {"keychain", util::NEEDS_VALUE},
    {"cert", util::NEEDS_VALUE},
};

bool parseOwnership(const std::string &value, package::Ownership &ownership) {
  if (value == "recommended")
    ownership = package::OWNERSHIP_RECOMMENDED;
  else if (value == "preserve")
    ownership = package::OWNERSHIP_PRESERVE;
  else if (value == "preserve-other")
    ownership = package::OWNERSHIP_PRESERVE_OTHER;
  else
    return false;

  return true;
}

bool apply(const std::string &name, const std::string &value, bool hasValue,
           Options &options, std::string &error) {
  // An empty one, from an unset variable of a script, is not "not given".
  if (value.empty() &&
      (name == "root" || name == "component" || name == "component-plist" ||
       name == "prior" || name == "scripts" || name == "keychain")) {
    error = "error: --" + name + " needs a path.";
    return false;
  }

  if (name == "root") {
    options.root = value;
  } else if (name == "component") {
    options.components.push_back(value);
  } else if (name == "component-plist") {
    options.componentPropertyList = value;
  } else if (name == "analyze") {
    options.analyze = true;
  } else if (name == "prior") {
    options.prior = value;
  } else if (name == "compression") {
    options.hasCompression = true;
    options.compression = value;
  } else if (name == "min-os-version") {
    options.hasMinimumVersion = true;
    options.minimumVersion = value;
  } else if (name == "sign") {
    options.sign = true;
    options.signing.identity.name = value;
  } else if (name == "keychain") {
    options.signing.identity.keychains.push_back(value);
  } else if (name == "cert") {
    options.signing.identity.certificates.push_back(value);
  } else if (name == "timestamp") {
    package::applyTimestampOption(value, hasValue, options.signing);
  } else if (name == "nopayload") {
    options.noPayload = true;
  } else if (name == "identifier") {
    options.hasIdentifier = true;
    options.identifier = value;
  } else if (name == "version") {
    options.hasPackageVersion = true;
    options.packageVersion = value;
  } else if (name == "install-location") {
    options.hasInstallLocation = true;
    options.installLocation = value;
  } else if (name == "scripts") {
    options.scripts = value;
  } else if (name == "ownership") {
    if (!parseOwnership(value, options.ownership)) {
      error = "error: value \"" + value +
              "\" invalid for --ownership (use recommended, preserve or "
              "preserve-other).";
      return false;
    }
  } else if (name == "filter") {
    options.filters.push_back(value);
  } else if (name == "quiet") {
    options.quiet = true;
  } else {
    error = "error: --" + name + " is not supported yet.";
    return false;
  }

  return true;
}

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error, bool &usage) {
  error.clear();
  usage = false;

  if (args.size() == 1 && args[0] == "--version") {
    options.version = true;
    return true;
  }

  util::LongOptionReader reader(args, Known);
  std::vector<std::string> operands;
  std::string name, value;

  while (true) {
    const util::LongOptionReader::Kind kind = reader.read(name, value);

    if (kind == util::LongOptionReader::END)
      break;

    if (kind == util::LongOptionReader::ERROR) {
      error = value;
      usage = true;
      return false;
    }

    if (kind == util::LongOptionReader::OPERAND)
      operands.push_back(value);
    else if (!apply(name, value, reader.hasValue(), options, error))
      return false;
  }

  if (operands.size() != 1) {
    usage = true;
    return false;
  }

  options.output = operands[0];
  return true;
}

} // namespace program
