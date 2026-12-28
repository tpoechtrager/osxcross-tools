/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "program/options.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "policy/names.h"
#include "common/codesign/signature/code-directory.h"

namespace program {

Options::Options()
    : action(NO_ACTION), verbosity(0), external(nullptr), force(false),
      hasFlags(false), flags(0), hasRequirements(false), hasPageSize(false),
      pageSize(0),
      hasPreserve(false), hasPreserveList(false), hasRuntimeVersion(false),
      runtimeVersion(0),
      dryRun(false), deep(false), hasTimestamp(false),
      hasTimestampURL(false), enforceConstraints(false),
      hasEntitlements(false),
      forceLibraryEntitlements(false), xml(false),
      der(false), allArchitectures(false), hasExtractCertificates(false),
      hasTestRequirement(false), continueOnError(false), ignoreResources(false),
      strictSideband(false), noStrict(false), stripXattrs(false),
      strictSymlinks(false), strictNone(false), checkProfiles(false) {}

void printUsage() {
  std::cerr << "Usage: codesign -s identity [-fv*] [-o flags] [-r reqs] "
               "[-i ident] path ... # sign\n"
               "       codesign -v [-v*] [-R=<req string>|-R <req file "
               "path>] path ... # verify\n"
               "       codesign -v --check-profiles path ... # also check "
               "the provisioning profiles\n"
               "       codesign -d [options] path ... # display contents\n"
               "       codesign --validate-constraint path ... # check the "
               "supplied constraint plist\n"
               "       codesign --version # show the commit and build date\n";
}

namespace {

enum ArgumentKind { NO_ARGUMENT, REQUIRED_ARGUMENT, OPTIONAL_ARGUMENT };

// What codesign does with an option: Apple's options that only make sense
// on macOS are named and rejected; options without an effect here are
// accepted.
enum Support { SUPPORTED, IGNORED, UNSUPPORTED };

struct OptionInfo {
  const char *name;
  char shortName; // 0 if there is none
  ArgumentKind argument;
  Support support;
};

const OptionInfo OptionTable[] = {
    {"all-architectures", 0, NO_ARGUMENT, SUPPORTED},
    {"architecture", 'a', REQUIRED_ARGUMENT, SUPPORTED},
    {"bundle-version", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"check-notarization", 0, NO_ARGUMENT, UNSUPPORTED},
    {"continue", 0, NO_ARGUMENT, SUPPORTED},
    {"deep", 0, NO_ARGUMENT, SUPPORTED},
    {"der", 0, NO_ARGUMENT, SUPPORTED},
    {"detached", 'D', REQUIRED_ARGUMENT, SUPPORTED},
    {"detached-database", 0, NO_ARGUMENT, UNSUPPORTED},
    {"digest-algorithm", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"display", 'd', NO_ARGUMENT, SUPPORTED},
    {"dryrun", 0, NO_ARGUMENT, SUPPORTED},
    {"enforce-constraint-validity", 0, NO_ARGUMENT, SUPPORTED},
    {"entitlements", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"extract-certificates", 0, OPTIONAL_ARGUMENT, SUPPORTED},
    {"file-list", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"force", 'f', NO_ARGUMENT, SUPPORTED},
    {"force-library-entitlements", 0, NO_ARGUMENT, SUPPORTED},
    {"generate-entitlement-der", 0, NO_ARGUMENT, IGNORED},
    {"hosting", 'h', NO_ARGUMENT, UNSUPPORTED},
    {"identifier", 'i', REQUIRED_ARGUMENT, SUPPORTED},
    {"ignore-resources", 0, NO_ARGUMENT, SUPPORTED},
    {"keychain", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"launch-constraint-parent", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"launch-constraint-responsible", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"launch-constraint-self", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"library-constraint", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"no-strict", 0, NO_ARGUMENT, SUPPORTED},
    {"options", 'o', REQUIRED_ARGUMENT, SUPPORTED},
    {"pagesize", 'P', REQUIRED_ARGUMENT, SUPPORTED},
    {"prefix", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"preserve-metadata", 0, OPTIONAL_ARGUMENT, SUPPORTED},
    {"remove-signature", 0, NO_ARGUMENT, SUPPORTED},
    {"requirements", 'r', REQUIRED_ARGUMENT, SUPPORTED},
    {"runtime-version", 0, REQUIRED_ARGUMENT, SUPPORTED},
    {"sign", 's', REQUIRED_ARGUMENT, SUPPORTED},
    {"single-threaded-signing", 0, NO_ARGUMENT, IGNORED},
    {"strict", 0, OPTIONAL_ARGUMENT, SUPPORTED},
    {"strip-disallowed-xattrs", 0, NO_ARGUMENT, SUPPORTED},
    {"test-requirement", 'R', REQUIRED_ARGUMENT, SUPPORTED},
    {"timestamp", 0, OPTIONAL_ARGUMENT, SUPPORTED},
    {"validate-constraint", 0, NO_ARGUMENT, SUPPORTED},
    {"verbose", 'v', OPTIONAL_ARGUMENT, SUPPORTED},
    {"verify", 0, NO_ARGUMENT, SUPPORTED},
    {"xml", 0, NO_ARGUMENT, SUPPORTED},
};

int usageError(const std::string &message) {
  std::cerr << "codesign: " << message << "\n";
  printUsage();
  return 2;
}

// The check of --strict that 'text' abbreviates. Apple's codesign takes the
// first name in this order, so "s" is "symlinks". A list is refused.
std::string getStrictCheck(const std::string &text) {
  for (const char *name : {"all", "symlinks", "sideband", "none"}) {
    if (!strncmp(name, text.c_str(), text.size()))
      return name;
  }

  return std::string();
}

// "26.2.0" or "26.2" as xxxx.yy.zz.
bool parseVersion(const std::string &text, uint32_t &version) {
  unsigned parts[3] = {0, 0, 0};
  size_t start = 0;

  for (int count = 0;; ++count) {
    if (count == 3)
      return false;

    size_t end = text.find('.', start);

    if (end == std::string::npos)
      end = text.size();

    if (end == start || end - start > 5)
      return false;

    for (size_t i = start; i < end; ++i) {
      if (text[i] < '0' || text[i] > '9')
        return false;
    }

    parts[count] = static_cast<unsigned>(
        strtoul(text.substr(start, end - start).c_str(), nullptr, 10));

    if (end == text.size())
      break;

    start = end + 1;
  }

  if (parts[0] > 0xffff || parts[1] > 0xff || parts[2] > 0xff)
    return false;

  version = parts[0] << 16 | parts[1] << 8 | parts[2];
  return true;
}

class Parser {
public:
  explicit Parser(Options &options)
      : options(options), vCount(0), explicitAction(false) {}

  // --check-profiles, which is not an option of Apple's codesign.
  void setCheckProfiles() { options.checkProfiles = true; }

  // Returns -1 to go on, or the exit status.
  int apply(const OptionInfo &info, const char *value, bool fromShort) {
    if (info.support == UNSUPPORTED) {
      std::cerr << "codesign: " << (fromShort ? "-" : "--")
                << (fromShort ? std::string(1, info.shortName) : info.name)
                << " is not supported by this codesign\n";
      return 2;
    }

    const std::string name = info.name;
    const std::string text = value ? value : "";

    if (name == "sign") {
      options.identity = text;
      return setAction(SIGN);
    }

    if (name == "display")
      return setAction(DISPLAY);

    if (name == "verify")
      return setAction(VERIFY);

    if (name == "remove-signature")
      return setAction(REMOVE);

    if (name == "validate-constraint")
      return setAction(VALIDATE);

    if (name == "verbose") {
      // --verbose=N is N times -v.
      if (fromShort || !value)
        ++vCount;
      else if (atoi(value) > 0)
        vCount += atoi(value);

      return -1;
    }

    if (name == "detached") {
      if (text.empty())
        return usageError("missing detached signature path");

      options.detachedPath = text;
      return -1;
    }

    if (name == "force")
      options.force = true;
    else if (name == "identifier")
      options.identifier = text;
    else if (name == "prefix")
      options.prefix = text;
    else if (name == "options") {
      std::string error;

      if (!policy::parseFlags(text, options.flags, error))
        return usageError(error);

      options.hasFlags = true;
    } else if (name == "requirements") {
      options.hasRequirements = true;
      options.requirements = text;
    } else if (name == "pagesize") {
      char *end = nullptr;
      const unsigned long size = strtoul(text.c_str(), &end, 0);

      if (*end || size > 0x80000000u || (size & (size - 1))) {
        std::cerr << "codesign: page size must be a power of two\n";
        return 2;
      }

      options.hasPageSize = true;
      options.pageSize = static_cast<uint32_t>(size);
    } else if (name == "digest-algorithm") {
      options.digestAlgorithms = text;
    } else if (name == "preserve-metadata") {
      options.hasPreserve = true;
      options.hasPreserveList = value != nullptr;
      options.preserve = text;
    } else if (name == "timestamp") {
      options.hasTimestamp = true;
      options.hasTimestampURL = value != nullptr;
      options.timestampURL = text;
    } else if (name == "runtime-version") {
      if (!parseVersion(text, options.runtimeVersion)) {
        std::cerr << "codesign: invalid runtime version \"" << text
                  << "\"\n";
        return 2;
      }

      options.hasRuntimeVersion = true;
    } else if (name == "dryrun") {
      options.dryRun = true;
    } else if (name == "deep") {
      options.deep = true;
    } else if (name == "keychain") {
      options.keychains.push_back(platform::normalizePath(text));
    } else if (name == "file-list") {
      options.fileList = platform::normalizePath(text);
    } else if (name == "bundle-version") {
      options.bundleVersion = text;
    } else if (name == "launch-constraint-self") {
      return setConstraint(0, text);
    } else if (name == "launch-constraint-parent") {
      return setConstraint(1, text);
    } else if (name == "launch-constraint-responsible") {
      return setConstraint(2, text);
    } else if (name == "library-constraint") {
      return setConstraint(3, text);
    } else if (name == "enforce-constraint-validity") {
      options.enforceConstraints = true;
    } else if (name == "entitlements") {
      options.hasEntitlements = true;
      options.entitlements = platform::normalizePath(text);
    } else if (name == "force-library-entitlements") {
      options.forceLibraryEntitlements = true;
    } else if (name == "xml") {
      options.xml = true;
    } else if (name == "der") {
      options.der = true;
    } else if (name == "architecture") {
      options.architecture = text;
    } else if (name == "all-architectures") {
      options.allArchitectures = true;
    } else if (name == "extract-certificates") {
      options.hasExtractCertificates = true;
      options.extractCertificates =
          value ? platform::normalizePath(text) : "codesign";
    } else if (name == "test-requirement") {
      options.hasTestRequirement = true;
      options.testRequirement = text;
    } else if (name == "continue") {
      options.continueOnError = true;
    } else if (name == "ignore-resources") {
      options.ignoreResources = true;
    } else if (name == "strip-disallowed-xattrs") {
      options.stripXattrs = true;
    } else if (name == "no-strict") {
      options.noStrict = true;
      options.strictSideband = options.strictSymlinks = false;
    } else if (name == "strict") {
      options.noStrict = options.strictNone = false;
      const std::string check = getStrictCheck(text);

      if (check == "all") {
        options.strictSideband = options.strictSymlinks = true;
      } else if (check == "none") {
        options.strictSideband = options.strictSymlinks = false;
        options.strictNone = true;
      } else if (check == "symlinks") {
        options.strictSymlinks = true;
      } else if (check == "sideband") {
        options.strictSideband = true;
      } else {
        std::cerr << "invalid strict option - " << text << "\n";
        return 1;
      }
    }

    return -1;
  }

  int finish() {
    // -v selects verification unless another operation is given; the
    // other -v raise the verbosity.
    if (!explicitAction && vCount) {
      options.action = VERIFY;
      --vCount;
    }

    options.verbosity = vCount;

    if (options.checkProfiles) {
      if (options.action != VERIFY)
        return usageError("--check-profiles needs --verify");

      if (!options.detachedPath.empty() || options.ignoreResources)
        return usageError(std::string("--check-profiles cannot be used with ") +
                          (options.ignoreResources ? "--ignore-resources"
                                                   : "--detached"));
    }

    if (options.action == NO_ACTION || options.paths.empty()) {
      printUsage();
      return 2;
    }

    return -1;
  }

private:
  int setConstraint(size_t index, const std::string &path) {
    if (path.empty()) {
      std::cerr << "Error reading constraint from \n";
      return 1;
    }

    options.constraints[index] = path;
    return -1;
  }

  int setAction(Action action) {
    if (explicitAction && options.action != action)
      return usageError("only one of -s, -v, -d and --remove-signature is "
                        "possible");

    options.action = action;
    explicitAction = true;
    return -1;
  }

  Options &options;
  int vCount;
  bool explicitAction;
};

const OptionInfo *findLong(const std::string &name, bool &ambiguous) {
  const OptionInfo *found = nullptr;
  ambiguous = false;

  for (const OptionInfo &info : OptionTable) {
    if (name == info.name)
      return &info;

    if (!strncmp(info.name, name.c_str(), name.size())) {
      ambiguous = found != nullptr;
      found = &info;
    }
  }

  return ambiguous ? nullptr : found;
}

const OptionInfo *findShort(char c) {
  for (const OptionInfo &info : OptionTable) {
    if (info.shortName == c)
      return &info;
  }

  return nullptr;
}

} // unnamed namespace

int parseOptions(int argc, char **argv, Options &options) {
  Parser parser(options);
  bool optionsEnded = false;

  for (int i = 1; i < argc; ++i) {
    const char *arg = argv[i];

    if (optionsEnded || arg[0] != '-' || !arg[1]) {
      options.paths.push_back(platform::normalizePath(arg));
      continue;
    }

    if (!strcmp(arg, "--")) {
      optionsEnded = true;
      continue;
    }

    if (arg[1] == '-') {
      std::string name = arg + 2;
      const char *value = nullptr;
      const size_t equals = name.find('=');

      if (equals != std::string::npos) {
        value = arg + 2 + equals + 1;
        name.erase(equals);
      }

      // Not in OptionTable: only the complete name, so that the
      // abbreviations keep their meaning.
      if (name == "version") {
        if (value)
          return usageError("option `--version' doesn't allow an argument");

        std::cout << util::formatBuildInfo("codesign");
        return 0;
      }

      // Not in OptionTable either, for the same reason.
      if (name == "check-profiles") {
        if (value)
          return usageError("option `--check-profiles' doesn't allow an "
                            "argument");

        parser.setCheckProfiles();
        continue;
      }

      bool ambiguous = false;
      const OptionInfo *info = findLong(name, ambiguous);

      if (!info)
        return usageError(std::string(ambiguous ? "option `--"
                                                : "unrecognized option `--") +
                          name + (ambiguous ? "' is ambiguous" : "'"));

      if (value && info->argument == NO_ARGUMENT)
        return usageError(std::string("option `--") + info->name +
                          "' doesn't allow an argument");

      if (!value && info->argument == REQUIRED_ARGUMENT) {
        if (i + 1 >= argc)
          return usageError(std::string("option `--") + info->name +
                            "' requires an argument");

        value = argv[++i];
      }

      const int status = parser.apply(*info, value, /*fromShort=*/false);

      if (status >= 0)
        return status;

      continue;
    }

    for (const char *p = arg + 1; *p; ++p) {
      const OptionInfo *info = findShort(*p);

      if (!info)
        return usageError(std::string("invalid option -- ") + *p);

      const char *value = nullptr;

      if (info->argument == REQUIRED_ARGUMENT) {
        if (p[1]) {
          value = p + 1;
        } else if (i + 1 < argc) {
          value = argv[++i];
        } else {
          return usageError(std::string("option requires an argument -- ") +
                            *p);
        }
      }

      const int status = parser.apply(*info, value, /*fromShort=*/true);

      if (status >= 0)
        return status;

      if (value)
        break;
    }
  }

  return parser.finish();
}

} // namespace program
