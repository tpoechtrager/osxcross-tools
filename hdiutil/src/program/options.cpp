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

#include "common/base/util/text.h"
#include "common/base/platform/platform.h"
#include "common/formats/compress/lzfse.h"
#include "output/report.h"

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

// What the parsers of create and convert share.
class Parser {
protected:
  Parser(const std::vector<std::string> &args,
         std::vector<std::string> &warnings, std::string &message)
      : args(args), warnings(warnings), message(message), next(0),
        result(OPTIONS_OK) {}

  void fail(const std::string &text) {
    message = text;
    result = OPTIONS_FAILED;
  }

  void invalid(const std::string &detail) {
    fail(platform::getErrorMessage(EINVAL) + " (" + detail + ")");
  }

  void usage(const std::string &text) {
    message = text;
    result = OPTIONS_USAGE;
  }

  bool getValue(const std::string &option, std::string &value) {
    if (next < args.size()) {
      value = args[next++];
      return true;
    }

    usage("option \"" + option + "\" needs a value");
    return false;
  }

  // Sets the one name of the image.
  void setImage(std::string &image, const std::string &path) {
    // An empty one would also count as not given.
    if (path.empty())
      return usage("the image name is empty");

    if (!image.empty()) {
      message = "only one image can be given: \"" + image +
                "\" and \"" + path + "\"";
      result = OPTIONS_USAGE;
    }

    image = path;
  }

  // 'raw' for UDRW, the sectors without a container; otherwise the block
  // type of a disk image.
  void parseFormat(const std::string &value, uint32_t &compression,
                   bool &raw) {
    static const char *const Unsupported[] = {"udco", "udsp", "udsb", "udto",
                                              "ufbi", "ipod", nullptr};
    const std::string format = toLower(value);
    raw = false;

    if (format == "udzo")
      compression = image::UDIF_ZLIB;
    else if (format == "udro")
      compression = image::UDIF_RAW;
    else if (format == "udbz")
      compression = image::UDIF_BZIP2;
    else if (format == "ulmo")
      compression = image::UDIF_LZMA;
    else if (format == "ulfo" && !compress::lzfseAvailable())
      fail("-format " + value + ": " + compress::lzfseUnavailableReason());
    else if (format == "ulfo")
      compression = image::UDIF_LZFSE;
    else if (format == "udrw")
      raw = true;
    else if (isOneOf(format, Unsupported))
      fail("-format " + value + " is not supported");
    else
      fail(platform::getErrorMessage(ENOSYS) + " (-format " + value + ")");
  }

  // True for "zlib-level=<n>", which sets 'level'.
  bool parseZlibLevel(const std::string &value, int &level) {
    const std::string key = "zlib-level=";

    if (value.compare(0, key.size(), key) != 0)
      return false;

    uint64_t number = 0;

    // hdiutil of macOS 27 takes a level above 9 as the default.
    level = parseNumber(value.substr(key.size()), 10, 9, number)
                ? static_cast<int>(number)
                : 1;
    return true;
  }

  const std::vector<std::string> &args;
  std::vector<std::string> &warnings;
  std::string &message;
  size_t next;
  OptionResult result;
};

class CreateParser : public Parser {
public:
  CreateParser(const std::vector<std::string> &args, create::Options &options,
               std::vector<std::string> &warnings, std::string &message)
      : Parser(args, warnings, message), options(options), format(false) {}

  OptionResult parse() {
    while (result == OPTIONS_OK && next < args.size()) {
      const std::string &arg = args[next++];

      if (arg.size() > 1 && arg[0] == '-')
        parseOption(arg);
      else
        setImage(options.image, arg);
    }

    if (result != OPTIONS_OK)
      return result;

    if (options.image.empty()) {
      message = "image name parameter missing";
      return OPTIONS_USAGE;
    }

    // Without a folder the image is empty and, as with Apple's tool, can be
    // written to unless -format asks for another kind.
    if (options.sources.empty()) {
      if (options.sectors == 0) {
        invalid("-size or -srcfolder is needed");
        return result;
      }

      if (!format)
        options.raw = true;
    }

    options.image = output::addExtension(options.image);

    // -imagekey sets the level of zlib only.
    if (options.compression == image::UDIF_LZMA)
      options.level = XzLevel;

    return result;
  }

private:
  void parseOption(const std::string &option) {
    static const char *const Ignored[] = {"-anyowners", "-noanyowners",
                                          "-atomic",    "-noatomic",
                                          "-verbose",   nullptr};
    static const char *const Unsupported[] = {
        "-encryption",     "-srcdevice",   "-attach",      "-stretch",
        "-copyuid",        "-partitionType", "-segmentSize",
        "-skipunreadable", "-nocrossdev",  nullptr};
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
        setImage(options.image, value);
    } else if (option == "-volname") {
      if (getValue(option, value)) {
        options.hasVolumeName = true;
        options.volumeName = value;
      }
    } else if (option == "-type") {
      if (getValue(option, value) && toLower(value) != "udif")
        fail("-type " + value + " is not supported");
    } else if (option == "-fsargs") {
      if (getValue(option, value))
        warnings.push_back("-fsargs is ignored");
    } else if (option == "-format") {
      if (getValue(option, value)) {
        format = true;
        parseFormat(value, options.compression, options.raw);
      }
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

  void setImageKey(const std::string &value) {
    if (!parseZlibLevel(value, options.level))
      warnings.push_back("-imagekey " + value + " is ignored");
  }

  void setFileSystem(const std::string &value) {
    const std::string name = toLower(value);

    options.fileSystem = diskimage::HFS_PLUS;

    if (name == "hfs+")
      return;

    if (name == "hfs+j" || name == "jhfs+" || name == "journaled hfs+")
      warnings.push_back("-fs " + value +
                         ": the volume is written without a journal");
    else if (name == "apfs")
      options.fileSystem = diskimage::APFS;
    else if (name == "case-sensitive apfs")
      options.fileSystem = diskimage::APFS_CASE_SENSITIVE;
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

  // -size <n>[b|k|m|g|t|p|e] (bytes without a unit, b: sectors, the others
  // powers of 1024), -sectors <n> or -megabytes <n>. As with Apple's tool a
  // number may have a fraction; what is left of a sector is dropped.
  void setSize(const std::string &option, const std::string &value) {
    std::string number = value;
    // Of 'number', in 'parts' of a sector.
    uint64_t factor = option == "-megabytes" ? 2048 : 1;
    uint64_t parts = 1;

    if (option == "-size") {
      factor = 1;
      parts = image::SectorSize;
      const size_t end = value.find_first_not_of("0123456789.");

      if (end != std::string::npos) {
        number = value.substr(0, end);
        std::string unit = toLower(value.substr(end));
        const size_t power = std::string("bkmgtpe").find(unit[0]);
        unit.erase(0, 1);

        if (power == std::string::npos ||
            (!unit.empty() && (power == 0 || (unit != "b" && unit != "ib"))))
          return invalid(option + " " + value);

        factor = power == 0 ? image::SectorSize : uint64_t(1) << (10 * power);
      }
    }

    // Above 2^32 blocks of 4096 bytes there is no HFS+ volume. The writer of
    // APFS has a lower limit of its own.
    const uint64_t limit = uint64_t(1) << 35;
    uint64_t scaled = 0;

    if (!util::scaleDecimal(number, factor, scaled) || scaled / parts == 0 ||
        scaled / parts > limit)
      return invalid(option + " " + value);

    options.sectors = scaled / parts;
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

  create::Options &options;
  bool format; // whether -format was given
};

class ConvertParser : public Parser {
public:
  ConvertParser(const std::vector<std::string> &args,
                convert::Options &options,
                std::vector<std::string> &warnings, std::string &message)
      : Parser(args, warnings, message), options(options), format(false) {}

  OptionResult parse() {
    while (result == OPTIONS_OK && next < args.size()) {
      const std::string &arg = args[next++];

      if (arg.size() > 1 && arg[0] == '-')
        parseOption(arg);
      else if (arg.empty())
        usage("the image name is empty");
      else if (options.source.empty())
        options.source = arg;
      else
        usage("only one source can be given: \"" + options.source +
              "\" and \"" + arg + "\"");
    }

    if (result != OPTIONS_OK)
      return result;

    if (options.source.empty())
      usage("image name parameter missing");
    else if (!format)
      usage("-format is missing");
    else if (options.image.empty())
      usage("-o is missing");
    else
      options.image = output::addExtension(options.image);

    // -imagekey sets the level of zlib only.
    if (options.compression == image::UDIF_LZMA)
      options.level = XzLevel;

    return result;
  }

private:
  void parseOption(const std::string &option) {
    static const char *const Ignored[] = {"-verbose", nullptr};
    static const char *const Unsupported[] = {
        "-encryption",  "-stdinpass", "-agentpass", "-certificate",
        "-segmentSize", "-shadow",    "-align",     "-pmap",
        nullptr};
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
    else if (option == "-o") {
      if (getValue(option, value))
        setImage(options.image, value);
    } else if (option == "-format") {
      if (getValue(option, value)) {
        format = true;
        parseFormat(value, options.compression, options.raw);
      }
    } else if (option == "-imagekey" || option == "-srcimagekey" ||
               option == "-tgtimagekey") {
      if (getValue(option, value))
        setImageKey(option, value);
    } else if (option == "-tasks") {
      uint64_t number = 0;

      if (!getValue(option, value))
        return;

      if (!parseNumber(value, 10, 1024, number) || number == 0)
        return invalid(option + " " + value);

      options.tasks = static_cast<unsigned>(number);
    } else {
      usage("unknown option \"" + option + "\"");
    }
  }

  // -imagekey is for the source and the target, as with Apple's tool.
  void setImageKey(const std::string &option, const std::string &value) {
    if (option != "-tgtimagekey" &&
        value == "diskimage-class=CRawDiskImage")
      options.rawSource = true;
    else if (option == "-srcimagekey" ||
             !parseZlibLevel(value, options.level))
      warnings.push_back(option + " " + value + " is ignored");
  }

  convert::Options &options;
  bool format;
};

} // unnamed namespace

OptionResult parseCreateOptions(const std::vector<std::string> &args,
                                create::Options &options,
                                std::vector<std::string> &warnings,
                                std::string &message) {
  options = create::Options();
  return CreateParser(args, options, warnings, message).parse();
}

OptionResult parseConvertOptions(const std::vector<std::string> &args,
                                 convert::Options &options,
                                 std::vector<std::string> &warnings,
                                 std::string &message) {
  options = convert::Options();
  return ConvertParser(args, options, warnings, message).parse();
}

} // namespace program
