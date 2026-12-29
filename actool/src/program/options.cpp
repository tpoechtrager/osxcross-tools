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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "program/options.h"

#include <algorithm>

namespace program {
namespace {

enum Option {
  VERSION,
  COMPILE,
  PLATFORM,
  DEVICE,
  TARGET,
  APP_ICON,
  ALTERNATE_APP_ICON,
  ALL_APP_ICONS,
  ACCENT_COLOR,
  PARTIAL_PLIST,
  DEPENDENCY_INFO,
  OUTPUT_FORMAT,
  WARNINGS,
  UI_FRAMEWORK,
  SKIP_UNSUPPORTED,
  PLIST_LOCALIZATIONS,
  IGNORED,       // without a value
  IGNORED_VALUE, // with one
  BUNDLE_IDENTIFIER,
  STICKERS_ROLE,
  PRODUCT_TYPE,
  SWIFT_SYMBOLS,
  OBJC_SYMBOLS,
  SYMBOL_INDEX,
  SYMBOL_EXTENSIONS,
  SYMBOL_FRAMEWORK,
  STANDALONE_ICONS
};

struct Definition {
  const char *name;
  Option option;
  bool value;
};

const Definition Definitions[] = {
    {"--version", VERSION, false},
    {"--compile", COMPILE, true},
    {"--platform", PLATFORM, true},
    {"--target-device", DEVICE, true},
    {"--minimum-deployment-target", TARGET, true},
    {"--app-icon", APP_ICON, true},
    {"--alternate-app-icon", ALTERNATE_APP_ICON, true},
    {"--include-all-app-icons", ALL_APP_ICONS, false},
    {"--standalone-icon-behavior", STANDALONE_ICONS, true},
    {"--accent-color", ACCENT_COLOR, true},
    {"--output-partial-info-plist", PARTIAL_PLIST, true},
    {"--export-dependency-info", DEPENDENCY_INFO, true},
    {"--output-format", OUTPUT_FORMAT, true},
    {"--warnings", WARNINGS, false},
    {"--errors", IGNORED, false},
    {"--notices", IGNORED, false},
    {"--ui-framework-family", UI_FRAMEWORK, true},
    {"--skip-unsupported", SKIP_UNSUPPORTED, false},
    {"--include-partial-info-plist-localizations", PLIST_LOCALIZATIONS, true},
    {"--compress-pngs", IGNORED, false},
    // Stickers are not compiled: a catalog with them has an unsupported type.
    // Of the icons of iMessage apps the option changes nothing.
    {"--include-sticker-content", IGNORED, false},
    {"--stickers-icon-role", STICKERS_ROLE, true},
    {"--development-region", IGNORED_VALUE, true},
    {"--enable-on-demand-resources", IGNORED_VALUE, true},
    {"--bundle-identifier", BUNDLE_IDENTIFIER, true},
    // Xcode passes it in every call.
    {"--product-type", PRODUCT_TYPE, true},
    {"--generate-swift-asset-symbols", SWIFT_SYMBOLS, true},
    {"--generate-objc-asset-symbols", OBJC_SYMBOLS, true},
    {"--generate-asset-symbol-index", SYMBOL_INDEX, true},
    {"--generate-swift-asset-symbol-extensions", SYMBOL_EXTENSIONS, true},
    {"--generate-asset-symbol-framework-support", SYMBOL_FRAMEWORK, true}};

// "11", "10.9" or "10.9.5".
bool parseVersion(const std::string &text, unsigned &major, unsigned &minor) {
  unsigned numbers[3] = {0, 0, 0};
  size_t count = 0, digits = 0;

  for (char c : text) {
    if (c >= '0' && c <= '9' && ++digits <= 4) {
      numbers[count] = numbers[count] * 10 + static_cast<unsigned>(c - '0');
    } else if (c == '.' && digits && count < 2) {
      ++count;
      digits = 0;
    } else {
      return false;
    }
  }

  major = numbers[0];
  minor = numbers[1];
  return digits != 0;
}

void apply(Option option, const std::string &name, const std::string &value,
           Options &options, report::Report &report) {
  const auto invalid = [&] {
    report.error("Invalid value '" + value + "' of the argument '" + name +
                 "'.");
  };

  switch (option) {
  case VERSION:
    options.version = true;
    break;
  case COMPILE:
    options.compileDirectory = value;
    break;
  case PLATFORM:
    options.platform = value;
    if (value != "macosx" && value != "iphoneos" && value != "iphonesimulator")
      report.error("The platform '" + value +
                   "' is not supported; macosx, iphoneos and iphonesimulator "
                   "are.");
    break;
  case DEVICE:
    if (value == "mac" || value == "iphone" || value == "ipad" ||
        value == "car")
      options.devices.push_back(value);
    else
      report.error("The target device '" + value +
                   "' is not supported; mac, iphone, ipad and car "
                   "are.");
    break;
  case TARGET:
    options.deploymentTarget = value;
    if (!parseVersion(value, options.targetMajor, options.targetMinor))
      invalid();
    break;
  case APP_ICON:
    options.appIcon = value;
    break;
  case ALTERNATE_APP_ICON:
    options.alternateAppIcons.push_back(value);
    break;
  case ALL_APP_ICONS:
    options.includeAllAppIcons = true;
    break;
  case STANDALONE_ICONS:
    if (value != "default" && value != "all" && value != "none")
      invalid();
    options.standaloneIcons = value != "none";
    break;
  case ACCENT_COLOR:
    options.accentColor = value;
    break;
  case PARTIAL_PLIST:
    options.partialPlist = value;
    break;
  case DEPENDENCY_INFO:
    options.dependencyInfo = value;
    break;
  case OUTPUT_FORMAT:
    if (value == "xml1" || value == "human-readable-text")
      options.xml = value == "xml1";
    else
      invalid();
    break;
  case WARNINGS:
    options.warnings = true;
    break;
  case UI_FRAMEWORK:
    options.uikit = value == "uikit";
    if (!options.uikit)
      invalid();
    break;
  case SKIP_UNSUPPORTED:
    options.skipUnsupported = true;
    break;
  case PLIST_LOCALIZATIONS:
    options.plistLocalizations = value != "NO";
    break;
  case BUNDLE_IDENTIFIER:
    options.bundleIdentifier = value;
    break;
  case SWIFT_SYMBOLS:
    options.swiftSymbols = value;
    break;
  case OBJC_SYMBOLS:
    options.objcSymbols = value;
    break;
  case SYMBOL_INDEX:
    options.symbolIndex = value;
    break;
  case SYMBOL_EXTENSIONS:
    options.symbolExtensions = value != "NO";
    break;
  case SYMBOL_FRAMEWORK:
    if (value == "AppKit" || value == "UIKit" || value == "SwiftUI")
      options.symbolFrameworks.push_back(value);
    break;
  case STICKERS_ROLE:
    options.stickersRole = value;
    if (value != "extension" && value != "host-app")
      invalid();
    break;
  case PRODUCT_TYPE:
    options.productType = value;
    break;
  case IGNORED:
  case IGNORED_VALUE:
    break;
  }
}

} // unnamed namespace

void parseOptions(const std::vector<std::string> &args, Options &options,
                  report::Report &report) {
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg.empty() || arg[0] != '-') {
      options.catalogs.push_back(arg);
      continue;
    }

    const Definition *found = nullptr;
    for (const Definition &definition : Definitions)
      if (arg == definition.name)
        found = &definition;

    if (!found) {
      report.error("Unknown argument '" + arg + "'.");
    } else if (!found->value) {
      apply(found->option, arg, std::string(), options, report);
    } else if (i + 1 == args.size()) {
      report.error("The argument '" + arg + "' needs a value.");
    } else {
      apply(found->option, arg, args[++i], options, report);
    }
  }
}

} // namespace program
