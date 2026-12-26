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
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#include "program/options.h"

#include "common/base/http/http.h"

namespace program {

const char *const Usage =
    "Usage: productsign [options] --sign <identity> <input-product-path> "
    "<output-product-path>\n"
    "       productsign --version\n\n";

namespace {

struct Option {
  const char *name;
  bool takesValue;
  bool valueOptional;
};

const Option Known[] = {
    {"sign", true, false},
    {"keychain", true, false},
    {"cert", true, false},
    {"timestamp", true, true},
    // Apple's other options. They are known so that the abbreviations are
    // ambiguous as with Apple's, such as --sig and --t, and refused.
    {"signature-size", true, false},
    {"tool-version", false, false},
};

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  std::vector<std::string> operands;
  bool hasIdentity = false;
  error.clear();

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg == "--") {
      operands.insert(operands.end(), args.begin() + i + 1, args.end());
      break;
    }

    if (arg.size() < 2 || arg[0] != '-') {
      operands.push_back(arg);
      continue;
    }

    if (arg[1] != '-') {
      // There are no short options.
      error.clear();
      return false;
    }

    const size_t equals = arg.find('=');
    const std::string name =
        arg.substr(2, equals == std::string::npos ? equals : equals - 2);
    // Not in Known: only the complete name, so that no abbreviation of an
    // option becomes ambiguous.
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

      if (full.compare(0, name.size(), name) == 0) {
        found = &option;
        ++matches;
      }
    }

    if (matches == 0 || name.empty()) {
      error = "unrecognized option `--" + name + "'";
      return false;
    }

    if (matches > 1) {
      error = "option `--" + name + "' is ambiguous";
      return false;
    }

    std::string value;
    bool hasValue = equals != std::string::npos;

    if (hasValue) {
      value = arg.substr(equals + 1);
    } else if (found->takesValue && !found->valueOptional) {
      if (i + 1 >= args.size()) {
        error = std::string("option `--") + found->name +
                "' requires an argument";
        return false;
      }

      value = args[++i];
      hasValue = true;
    }

    const std::string option = found->name;

    if (option == "signature-size" || option == "tool-version") {
      error = "error: --" + option + " is not supported";
      return false;
    }

    if (option == "sign") {
      options.identity = value;
      hasIdentity = true;
    } else if (option == "keychain") {
      options.keychains.push_back(value);
    } else if (option == "cert") {
      options.certificates.push_back(value);
    } else if (option == "timestamp") {
      http::URL url;
      options.timestampURL.clear();

      if (!hasValue) {
        options.timestamp = true;
      } else if (value == "none") {
        options.timestamp = false;
      } else if (http::parseURL(value, url)) {
        options.timestamp = true;
        options.timestampURL = value;
      } else {
        error = "error: unsupported --timestamp value \"" + value + "\".";
        return false;
      }
    }
  }

  if (operands.size() != 2) {
    error.clear();
    return false;
  }

  options.input = operands[0];
  options.output = operands[1];

  if (!hasIdentity) {
    error = "error: --sign is required to specify a signing identity.";
    return false;
  }

  return true;
}

} // namespace program
