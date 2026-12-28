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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#include "program/options.h"

#include "common/base/util/long-options.h"

namespace program {

const char *const Usage =
    "Usage: productbuild [options] --package <package-path> [<install-path>] "
    "...\n"
    "                    <product-output-path>\n"
    "       productbuild [options] --component <bundle-path> [<install-path>] "
    "...\n"
    "                    <product-output-path>\n"
    "       productbuild [options] --root <root-path> [<install-path>] ...\n"
    "                    <product-output-path>\n"
    "       productbuild [options] --content <content-path> ... "
    "<product-output-path>\n"
    "       productbuild [options] --distribution <distribution-path> "
    "<product-output-path>\n"
    "       productbuild --synthesize [options] --package <package-path> ...\n"
    "                    <distribution-output-path>\n"
    "       productbuild --version\n\n"
    "Options: --product <requirements-plist>, --identifier <id>, --version "
    "<version>,\n"
    "         --ui <name>, --quiet, --sign <identity>, --keychain <path>, "
    "--cert <name>,\n"
    "         --package-path <path>, --resources <path>, --scripts <path>,\n"
    "         --timestamp[=none|<url>], --component-compression "
    "default|legacy|auto,\n"
    "         --large-payload\n\n";

namespace {

const util::LongOption Known[] = {
    {"synthesize", util::NO_VALUE},
    {"package", util::NEEDS_VALUE},
    {"component", util::NEEDS_VALUE},
    {"root", util::NEEDS_VALUE},
    {"component-compression", util::NEEDS_VALUE},
    {"distribution", util::NEEDS_VALUE},
    {"package-path", util::NEEDS_VALUE},
    {"resources", util::NEEDS_VALUE},
    {"scripts", util::NEEDS_VALUE},
    {"product", util::NEEDS_VALUE},
    {"identifier", util::NEEDS_VALUE},
    {"version", util::NEEDS_VALUE},
    {"ui", util::NEEDS_VALUE},
    {"quiet", util::NO_VALUE},
    {"sign", util::NEEDS_VALUE},
    {"timestamp", util::OPTIONAL_VALUE},
    {"keychain", util::NEEDS_VALUE},
    {"cert", util::NEEDS_VALUE},
    {"content", util::NEEDS_VALUE},
    {"large-payload", util::NO_VALUE},
    // Apple's other option. It is known so that the abbreviations are
    // ambiguous as with Apple's, and refused.
    {"plugins", util::NEEDS_VALUE},
};

bool isInput(const std::string &name) {
  return name == "package" || name == "component" || name == "content" ||
         name == "root";
}

bool apply(const std::string &name, const std::string &value, bool hasValue,
           util::LongOptionReader &reader, Options &options,
           std::string &error) {
  // An empty one, from an unset variable of a script, is not "not given".
  if (value.empty() &&
      (isInput(name) || name == "distribution" || name == "package-path" ||
       name == "resources" || name == "scripts" || name == "product" ||
       name == "keychain")) {
    error = "error: --" + name + " needs a path.";
    return false;
  }

  if (name == "synthesize") {
    options.synthesize = true;
  } else if (isInput(name)) {
    Input input;
    input.kind = name == "package"   ? Input::PACKAGE
                 : name == "root"    ? Input::ROOT
                 : name == "content" ? Input::CONTENT
                                     : Input::COMPONENT;
    input.path = value;

    // In-app content has no place to install.
    if (input.kind != Input::CONTENT)
      reader.takeOperand(input.location);
    options.inputs.push_back(input);
  } else if (name == "distribution") {
    options.distribution = value;
  } else if (name == "package-path") {
    options.packagePaths.push_back(value);
  } else if (name == "resources") {
    options.resources = value;
  } else if (name == "scripts") {
    options.scripts = value;
  } else if (name == "component-compression") {
    options.componentCompression = value;
  } else if (name == "product") {
    options.requirements = value;
  } else if (name == "identifier") {
    options.identifier = value;
  } else if (name == "version") {
    options.productVersion = value;
  } else if (name == "ui") {
    options.ui = value;
  } else if (name == "large-payload") {
    options.largePayload = true;
  } else if (name == "quiet") {
    options.quiet = true;
  } else if (name == "sign") {
    options.sign = true;
    options.signing.identity.name = value;
  } else if (name == "keychain") {
    options.signing.identity.keychains.push_back(value);
  } else if (name == "cert") {
    options.signing.identity.certificates.push_back(value);
  } else if (name == "timestamp") {
    package::applyTimestampOption(value, hasValue, options.signing);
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
  // The input whose location was read last.
  size_t located = 0;
  bool hasLocated = false;

  while (true) {
    const util::LongOptionReader::Kind kind = reader.read(name, value);

    if (kind == util::LongOptionReader::END)
      break;

    if (kind == util::LongOptionReader::ERROR) {
      error = value;
      usage = true;
      return false;
    }

    if (kind == util::LongOptionReader::OPERAND) {
      operands.push_back(value);
      continue;
    }

    if (!apply(name, value, reader.hasValue(), reader, options, error))
      return false;

    if (isInput(name) && !options.inputs.back().location.empty()) {
      located = options.inputs.size() - 1;
      hasLocated = true;
    }
  }

  // The operand behind an input is its location only if another one is left
  // for the output.
  if (operands.empty() && hasLocated) {
    operands.push_back(options.inputs[located].location);
    options.inputs[located].location.clear();
  }

  if (operands.size() != 1) {
    usage = true;
    return false;
  }

  options.output = operands[0];
  return true;
}

} // namespace program
