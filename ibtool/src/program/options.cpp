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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "program/options.h"

#include "common/base/util/text.h"

namespace program {

namespace {

enum Option {
  VERSION,
  ERRORS,
  WARNINGS,
  NOTICES,
  COMPILE,
  COMPILATION_DIRECTORY,
  LINK,
  PARTIAL_PLIST,
  CUSTOM_FONTS,
  MODULE,
  DEPLOYMENT_TARGET,
  DEVICE,
  STRINGS,
  OUTPUT_FORMAT,
  PLATFORM,
  FLATTEN,
  IGNORED // nothing that is compiled depends on it
};

struct Definition {
  const char *name;
  Option option;
  bool value;
};

const Definition Definitions[] = {
    {"--version", VERSION, false},
    {"--errors", ERRORS, false},
    {"--warnings", WARNINGS, false},
    {"--notices", NOTICES, false},
    {"--compile", COMPILE, true},
    {"--compilation-directory", COMPILATION_DIRECTORY, true},
    {"--link", LINK, true},
    {"--output-partial-info-plist", PARTIAL_PLIST, true},
    {"--module", MODULE, true},
    {"--minimum-deployment-target", DEPLOYMENT_TARGET, true},
    {"--target-device", DEVICE, true},
    {"--companion-strings-file", STRINGS, true},
    {"--output-format", OUTPUT_FORMAT, true},
    {"--platform", PLATFORM, true},
    {"--flatten", FLATTEN, true},
    {"--auto-activate-custom-fonts", CUSTOM_FONTS, false},
};

const Definition *findDefinition(const std::string &name) {
  for (const Definition &definition : Definitions)
    if (name == definition.name)
      return &definition;
  return nullptr;
}

bool apply(Option option, const std::string &value, Options &options,
           std::string &error) {
  std::string *once = nullptr;
  switch (option) {
  case VERSION:
    options.version = true;
    break;
  case ERRORS:
    options.errors = true;
    break;
  case WARNINGS:
    options.warnings = true;
    break;
  case NOTICES:
    options.notices = true;
    break;
  case COMPILE:
    once = &options.compile;
    break;
  case COMPILATION_DIRECTORY:
    once = &options.compilationDirectory;
    break;
  case LINK:
    once = &options.link;
    break;
  case PARTIAL_PLIST:
    once = &options.partialPlist;
    break;
  case MODULE:
    once = &options.module;
    break;
  case DEPLOYMENT_TARGET:
    once = &options.deployment;
    break;
  case DEVICE:
    options.devices.push_back(value);
    break;
  case STRINGS: {
    output::StringsFile file;
    if (!output::parseStringsArgument(value, file)) {
      error = "'" + value + "' is not \"<language>:<path>\".";
      return false;
    }
    // Like Apple's tool: of two files for one language the last one counts.
    for (size_t i = 0; i < options.strings.size(); ++i)
      if (options.strings[i].language == file.language) {
        options.strings.erase(options.strings.begin() + i);
        break;
      }
    options.strings.push_back(file);
    break;
  }
  case OUTPUT_FORMAT:
    if (value == "xml1")
      options.format = XML_FORMAT;
    else if (value == "binary1")
      options.format = BINARY_FORMAT;
    else if (value == "human-readable-text")
      options.format = HUMAN_FORMAT;
    else {
      error = "Unsupported output format '" + value + "'.";
      return false;
    }
    break;
  case PLATFORM:
    if (value != "macosx") {
      error = "The platform '" + value + "' is not supported.";
      return false;
    }
    options.platform = value;
    break;
  case CUSTOM_FONTS:
    options.activateCustomFonts = true;
    return true;
  case FLATTEN:
    if (value != "YES") {
      error = "'--flatten " + value + "' is not supported.";
      return false;
    }
    break;
  case IGNORED:
    break;
  }

  if (once) {
    if (value.empty()) {
      error = "An option has an empty value.";
      return false;
    }
    *once = value;
  }
  return true;
}

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  error.clear();
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];
    std::string problem;
    const Definition *definition = findDefinition(arg);
    if (definition) {
      if (definition->value && i + 1 == args.size())
        problem = "Missing value for '" + arg + "'.";
      else
        apply(definition->option, definition->value ? args[++i] : "", options,
              problem);
    } else if (util::startsWith(arg, "-")) {
      problem = "Unknown argument '" + arg + "'.";
    } else {
      options.inputs.push_back(arg);
    }
    // The first problem is the one that is reported.
    if (error.empty())
      error = problem;
  }
  return error.empty();
}

} // namespace program
