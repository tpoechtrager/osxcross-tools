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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "program/options.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/formats/compress/lzfse.h"

namespace program {

namespace {

// The level of xz for ULMO images.
const int XzLevel = 6;

std::string toLower(std::string text) {
  for (char &c : text) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return text;
}

bool isOneOf(const std::string &value, const char *const *list) {
  for (; *list; ++list) {
    if (value == *list)
      return true;
  }

  return false;
}

// The digits of 'text' in 'base' as a number of at most 'limit'.
bool parseNumber(const std::string &text, unsigned base, uint64_t limit,
                 uint64_t &number) {
  number = 0;

  for (char c : text) {
    const unsigned digit = static_cast<unsigned>(c - '0');

    if (c < '0' || digit >= base || number > (limit - digit) / base)
      return false;

    number = number * base + digit;
  }

  return !text.empty();
}

class Parser {
public:
  Parser(const std::vector<std::string> &args, create::Options &options,
         std::vector<std::string> &warnings, std::string &message)
      : args(args), options(options), warnings(warnings), message(message),
        next(0), result(OPTIONS_OK) {}

  OptionResult parse() {
    while (result == OPTIONS_OK && next < args.size()) {
      const std::string &arg = args[next++];

      if (arg.size() > 1 && arg[0] == '-')
        parseOption(arg);
      else
        setImage(arg);
    }

    if (result != OPTIONS_OK)
      return result;

    if (options.image.empty()) {
      message = "image name parameter missing";
      return OPTIONS_USAGE;
    }

    if (options.sources.empty()) {
      invalid("no -srcfolder; empty images are not supported");
      return result;
    }

    const std::string extension = ".dmg";

    if (options.image.size() < extension.size() ||
        toLower(options.image.substr(options.image.size() -
                                     extension.size())) != extension)
      options.image += extension;

    // -imagekey sets the level of zlib only.
    if (options.compression == image::UDIF_LZMA)
      options.level = XzLevel;

    return result;
  }

private:
  void fail(const std::string &text) {
    message = text;
    result = OPTIONS_FAILED;
  }

  void invalid(const std::string &detail) {
    fail(platform::getErrorMessage(EINVAL) + " (" + detail + ")");
  }

  void setImage(const std::string &path) {
    if (!options.image.empty()) {
      message = "only one image can be given: \"" + options.image +
                "\" and \"" + path + "\"";
      result = OPTIONS_USAGE;
    }

    options.image = path;
  }

  bool getValue(const std::string &option, std::string &value) {
    if (next < args.size()) {
      value = args[next++];
      return true;
    }

    message = "option \"" + option + "\" needs a value";
    result = OPTIONS_USAGE;
    return false;
  }

  void parseOption(const std::string &option) {
    static const char *const Ignored[] = {"-anyowners", "-noanyowners",
                                          "-atomic",    "-noatomic",
                                          "-verbose",   nullptr};
    static const char *const Unsupported[] = {
        "-encryption",    "-srcdevice", "-attach",         "-type",
        "-stretch",       "-copyuid",   "-partitionType",  "-segmentSize",
        "-skipunreadable", "-nocrossdev", nullptr};
    std::string value;

    if (isOneOf(option, Ignored))
      return;

    if (isOneOf(option, Unsupported))
      return fail(option + " is not supported");

    if (option == "-ov")
      options.overwrite = true;
    else if (option == "-quiet")
      options.quiet = true;
    else if (option == "-plist")
      options.plist = true;
    else if (option == "-puppetstrings")
      options.puppetStrings = true;
    else if (option == "-srcfolder" || option == "-srcdir") {
      if (getValue(option, value))
        options.sources.push_back(value);
    } else if (option == "-o") {
      if (getValue(option, value))
        setImage(value);
    } else if (option == "-volname") {
      if (getValue(option, value)) {
        options.hasVolumeName = true;
        options.volumeName = value;
      }
    } else if (option == "-fsargs") {
      if (getValue(option, value))
        warnings.push_back("-fsargs is ignored");
    } else if (option == "-format") {
      if (getValue(option, value))
        setFormat(value);
    } else if (option == "-imagekey") {
      if (getValue(option, value))
        setImageKey(value);
    } else if (option == "-fs") {
      if (getValue(option, value))
        setFileSystem(value);
    } else if (option == "-layout") {
      if (getValue(option, value))
        setLayout(value);
    } else if (option == "-size" || option == "-sectors" ||
               option == "-megabytes") {
      if (getValue(option, value))
        setSize(option, value);
    } else if (option == "-uid" || option == "-gid" || option == "-mode") {
      if (getValue(option, value))
        setRootValue(option, value);
    } else {
      message = "unknown option \"" + option + "\"";
      result = OPTIONS_USAGE;
    }
  }

  void setFormat(const std::string &value) {
    static const char *const Unsupported[] = {"udrw", "udco", "udsp", "udsb",
                                              "udto", nullptr};
    const std::string format = toLower(value);

    if (format == "udzo")
      options.compression = image::UDIF_ZLIB;
    else if (format == "udro")
      options.compression = image::UDIF_RAW;
    else if (format == "udbz")
      options.compression = image::UDIF_BZIP2;
    else if (format == "ulmo")
      options.compression = image::UDIF_LZMA;
    else if (format == "ulfo" && !compress::lzfseAvailable())
      fail("-format " + value + ": " + compress::lzfseUnavailableReason());
    else if (format == "ulfo")
      options.compression = image::UDIF_LZFSE;
    else if (isOneOf(format, Unsupported))
      fail("-format " + value + " is not supported");
    else
      fail(platform::getErrorMessage(ENOSYS) + " (-format " + value + ")");
  }

  void setImageKey(const std::string &value) {
    const std::string key = "zlib-level=";

    if (value.compare(0, key.size(), key) != 0) {
      warnings.push_back("-imagekey " + value + " is ignored");
      return;
    }

    uint64_t level = 0;

    // hdiutil of macOS 27 takes a level above 9 as the default.
    options.level =
        parseNumber(value.substr(key.size()), 10, 9, level)
            ? static_cast<int>(level)
            : 1;
  }

  void setFileSystem(const std::string &value) {
    const std::string name = toLower(value);

    options.fileSystem = create::HFS_PLUS;

    if (name == "hfs+")
      return;

    if (name == "hfs+j" || name == "jhfs+" || name == "journaled hfs+")
      warnings.push_back("-fs " + value +
                         ": the volume is written without a journal");
    else if (name == "apfs")
      options.fileSystem = create::APFS;
    else if (name == "case-sensitive apfs")
      options.fileSystem = create::APFS_CASE_SENSITIVE;
    else if (name == "hfsx" || name == "exfat" || name == "ms-dos" ||
             name == "udf")
      fail("-fs " + value + " is not supported; only HFS+ and APFS are");
    else
      invalid("-fs " + value);
  }

  void setLayout(const std::string &value) {
    if (value == "GPTSPUD")
      options.layout = image::LAYOUT_GPT;
    else if (value == "NONE")
      options.layout = image::LAYOUT_NONE;
    else
      invalid("-layout " + value);
  }

  // -size <n>[b|k|m|g|t] (b: sectors), -sectors <n> or -megabytes <n>.
  void setSize(const std::string &option, const std::string &value) {
    std::string digits = value;
    uint64_t unit = option == "-megabytes" ? 2048 : 1;

    if (option == "-size" && !digits.empty()) {
      const std::string suffixes = "bkmgt";
      const size_t at = suffixes.find(
          toLower(digits.substr(digits.size() - 1)));

      if (at != std::string::npos) {
        const uint64_t units[] = {1, 2, 2048, 2048 * 1024,
                                  uint64_t(2048) * 1024 * 1024};
        unit = units[at];
        digits.erase(digits.size() - 1);
      }
    }

    // Above 2^32 blocks of 4096 bytes there is no HFS+ volume. The writer of
    // APFS has a lower limit of its own.
    const uint64_t limit = uint64_t(1) << 35;
    uint64_t number = 0;

    if (!parseNumber(digits, 10, limit / unit, number) || number == 0)
      return invalid(option + " " + value);

    options.sectors = number * unit;
  }

  void setRootValue(const std::string &option, const std::string &value) {
    const bool isMode = option == "-mode";
    uint64_t number = 0;

    if (!parseNumber(value, isMode ? 8 : 10, isMode ? 07777 : UINT32_MAX,
                     number))
      return invalid(option + " " + value);

    if (isMode) {
      options.hasMode = true;
      options.mode = static_cast<unsigned>(number);
    } else if (option == "-uid") {
      options.hasUid = true;
      options.uid = static_cast<uint32_t>(number);
    } else {
      options.hasGid = true;
      options.gid = static_cast<uint32_t>(number);
    }
  }

  const std::vector<std::string> &args;
  create::Options &options;
  std::vector<std::string> &warnings;
  std::string &message;
  size_t next;
  OptionResult result;
};

} // unnamed namespace

OptionResult parseCreateOptions(const std::vector<std::string> &args,
                                create::Options &options,
                                std::vector<std::string> &warnings,
                                std::string &message) {
  options = create::Options();
  return Parser(args, options, warnings, message).parse();
}

} // namespace program
