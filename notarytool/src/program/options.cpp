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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "program/options.h"

#include <algorithm>
#include <cstdlib>
#include <functional>

#include "common/base/http/http.h"
#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "service/client.h"

namespace program {

namespace {

// Sets the option in 'options'; false with the reason in 'error', without
// the name of the option.
typedef std::function<bool(Options &options, const std::string &value,
                           std::string &error)>
    Setter;

struct Option {
  const char *name;  // "--key"
  const char *alias; // "-k", or null
  bool takesValue;
  Setter set;
};

struct Command {
  const char *name;
  const char *operand; // as in the usage
  size_t minOperands;
  size_t maxOperands;
  std::vector<const std::vector<Option> *> options;
};

Setter setFlag(bool Options::*member, bool value) {
  return [member, value](Options &options, const std::string &,
                         std::string &) {
    options.*member = value;
    return true;
  };
}

// Whether the value is the key instead of its path: the file, the file in
// base64 or only the base64 text in it.
bool isKeyItself(const std::string &value) {
  static const char Mark[] = "PRIVATE KEY";
  std::string data;
  return value.find(Mark) != std::string::npos ||
         value.find('\n') != std::string::npos ||
         (util::decodeBase64(value, data) &&
          (data.find(Mark) != std::string::npos ||
           // A SEQUENCE of DER that is long enough for the key.
           (data.size() > 64 && data[0] == 0x30)));
}

bool setKey(Options &options, const std::string &value, std::string &error) {
  // Otherwise the key would be shown as the name of a missing file.
  if (isKeyItself(value)) {
    error = "takes the path of the key file, not the key itself";
    return false;
  }

  options.key = value;
  return !value.empty();
}

bool setKeyID(Options &options, const std::string &value, std::string &error) {
  options.keyID = value;
  error = "takes the identifier of the key, letters and digits";
  return !value.empty() &&
         util::asciiLower(value).find_first_not_of(
             "abcdefghijklmnopqrstuvwxyz0123456789") == std::string::npos;
}

bool setIssuer(Options &options, const std::string &value,
               std::string &error) {
  options.issuer = value;
  error = "takes a UUID";
  return service::isUUID(value);
}

bool setFormat(Options &options, const std::string &value,
               std::string &error) {
  options.format = value == "json" ? JSON : value == "plist" ? PLIST : NORMAL;
  error = "takes normal, json or plist";
  return options.format != NORMAL || value == "normal";
}

// "<number>[s|m|h]"
bool setTimeout(Options &options, const std::string &value,
                std::string &error) {
  const size_t digits = std::min(value.find_first_not_of("0123456789"),
                                 value.size());
  const std::string unit = value.substr(digits);
  error = "takes a number above 0 and the unit s, m or h";

  if (!digits || digits > 6 ||
      (!unit.empty() && unit != "s" && unit != "m" && unit != "h"))
    return false;

  options.timeoutSeconds =
      int64_t(atoi(value.c_str())) *
      (unit == "h" ? 3600 : unit == "m" ? 60 : 1);
  return options.timeoutSeconds > 0;
}

bool setWebhook(Options &options, const std::string &value,
                std::string &error) {
  http::URL url;
  options.webhook = value;
  error = "takes an http or https address";
  return http::parseURL(value, url);
}

// The logins of Apple's tool that need a keychain or an Apple ID.
bool refuseLogin(Options &, const std::string &, std::string &error) {
  error = "is not supported. Use a key of App Store Connect with --key, "
          "--key-id and --issuer";
  return false;
}

const std::vector<Option> CheckOptions = {
    {"--json", nullptr, false, setFlag(&Options::json, true)},
    {"--strict", nullptr, false, setFlag(&Options::strict, true)},
};

// Apple's tool has these for every command.
const std::vector<Option> ServiceOptions = {
    {"--key", "-k", true, setKey},
    {"--key-id", "-d", true, setKeyID},
    {"--issuer", "-i", true, setIssuer},
    {"--apple-id", nullptr, true, refuseLogin},
    {"--password", nullptr, true, refuseLogin},
    {"--team-id", nullptr, true, refuseLogin},
    {"--keychain-profile", "-p", true, refuseLogin},
    {"--keychain", nullptr, true, refuseLogin},
    {"--verbose", "-v", false, setFlag(&Options::verbose, true)},
    {"--output-format", "-f", true, setFormat},
    {"--progress", nullptr, false, setFlag(&Options::progress, true)},
    {"--no-progress", nullptr, false, setFlag(&Options::progress, false)},
};

const std::vector<Option> WaitOptions = {
    {"--timeout", nullptr, true, setTimeout},
};

const std::vector<Option> SubmitOptions = {
    {"--wait", nullptr, false, setFlag(&Options::wait, true)},
    {"--no-wait", nullptr, false, setFlag(&Options::wait, false)},
    {"--webhook", nullptr, true, setWebhook},
    {"--s3-acceleration", nullptr, false,
     setFlag(&Options::accelerates, true)},
    {"--no-s3-acceleration", nullptr, false,
     setFlag(&Options::accelerates, false)},
    // Apple's tool has --force for its own checks before the upload.
    {"--force", nullptr, false, setFlag(&Options::checksFile, false)},
    {"--no-check", nullptr, false, setFlag(&Options::checksFile, false)},
};

const std::vector<Command> Commands = {
    {"check", "<path>", 1, static_cast<size_t>(-1), {&CheckOptions}},
    {"submit", "<file>", 1, 1, {&ServiceOptions, &WaitOptions, &SubmitOptions}},
    {"wait", "<submission-id>", 1, 1, {&ServiceOptions, &WaitOptions}},
    {"info", "<submission-id>", 1, 1, {&ServiceOptions}},
    {"log", "<submission-id>", 1, 2, {&ServiceOptions}},
    {"history", "", 0, 0, {&ServiceOptions}},
};

const Command *findCommand(const std::string &name) {
  for (const Command &command : Commands) {
    if (name == command.name)
      return &command;
  }

  return nullptr;
}

const Option *findOption(const Command &command, const std::string &name) {
  for (const std::vector<Option> *list : command.options) {
    for (const Option &option : *list) {
      if (name == option.name || (option.alias && name == option.alias))
        return &option;
    }
  }

  return nullptr;
}

bool parseCommandName(const std::string &name, Options &options,
                      std::string &error) {
  if (name == "store-credentials") {
    error = "'store-credentials' is not supported, because it needs a "
            "keychain. See the options --key, --key-id and --issuer.";
    return false;
  }

  if (!findCommand(name)) {
    error = "unknown command '" + name + "'";
    return false;
  }

  options.command = name;
  return true;
}

} // unnamed namespace

bool readLoginVariables(Options &options, std::string &error) {
  static const struct {
    const char *name;
    bool (*set)(Options &, const std::string &, std::string &);
  } Variables[] = {
      {"OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE", setKey},
      {"OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID", setKeyID},
      {"OSXCROSS_TOOLS_NOTARYTOOL_ISSUER", setIssuer},
  };

  if (!options.key.empty() || !options.keyID.empty() ||
      !options.issuer.empty())
    return true;

  for (const auto &variable : Variables) {
    std::string value, reason;

    if (platform::getEnvironment(variable.name, value) && !value.empty() &&
        !variable.set(options, value, reason)) {
      error = std::string(variable.name) + " " + reason;
      return false;
    }
  }

  return true;
}

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  if (args.empty() || args[0] == "help") {
    options.help = true;
    return args.size() < 2 || parseCommandName(args[1], options, error);
  }

  const Command *command = nullptr;
  bool operandsOnly = false; // after "--"

  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (operandsOnly || arg.empty() || arg[0] != '-') {
      if (command) {
        options.operands.push_back(arg);
        continue;
      }

      if (!parseCommandName(arg, options, error))
        return false;

      command = findCommand(options.command);
      continue;
    }

    if (arg == "--") {
      operandsOnly = true;
      continue;
    }

    if (arg == "--help" || arg == "-h") {
      options.help = true;
      return true;
    }

    if (arg == "--version") {
      options.version = true;
      return true;
    }

    // Only the name is shown in errors.
    const size_t equal = arg.compare(0, 2, "--") == 0 ? arg.find('=')
                                                      : std::string::npos;
    const std::string name = arg.substr(0, equal);
    const Option *const option = command ? findOption(*command, name)
                                         : nullptr;

    if (!option) {
      error = "unknown option '" + name + "'";
      return false;
    }

    std::string value;

    if (equal != std::string::npos)
      value = arg.substr(equal + 1);
    else if (option->takesValue && i + 1 < args.size())
      value = args[++i];
    else if (option->takesValue)
      error = "needs a value";

    if (!option->takesValue && equal != std::string::npos)
      error = "takes no value";

    if (!error.empty() || !option->set(options, value, error)) {
      error = "option '" + name + "' " +
              (error.empty() ? "needs a value" : error);
      return false;
    }

    error.clear();
  }

  if (!command) {
    error = "missing command";
    return false;
  }

  if (options.operands.size() < command->minOperands) {
    error = "missing argument " + std::string(command->operand);
    return false;
  }

  if (options.operands.size() > command->maxOperands) {
    error = "unexpected argument '" + options.operands[command->maxOperands] +
            "'";
    return false;
  }

  return true;
}

} // namespace program
