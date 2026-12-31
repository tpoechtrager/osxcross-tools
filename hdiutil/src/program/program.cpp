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

#include "program/program.h"

#include "common/base/util/build-info.h"
#include "convert/convert.h"
#include "create/create.h"
#include "program/options.h"
#include "verify/verify.h"

namespace program {

namespace {

const char *const Usage =
    "Usage: hdiutil create [options] -srcfolder <source> "
    "[-srcfolder <source> ...] <image>\n"
    "       hdiutil create [options] -size <n> <image>\n"
    "       hdiutil convert <image> -format <format> -o <image> [options]\n"
    "       hdiutil verify [-quiet] <image>\n"
    "       hdiutil help | -help | --help | --version\n"
    "\n"
    "Options of create:\n"
    "  -volname <name>     name of the volume\n"
    "  -format UDZO|UDRO|ULMO|ULFO|UDBZ|UDRW\n"
    "                      format of the image; UDRW by default for an empty "
    "one\n"
    "  -imagekey zlib-level=0..9\n"
    "  -fs HFS+|APFS|\"Case-sensitive APFS\"\n"
    "                      file system\n"
    "  -layout GPTSPUD|NONE\n"
    "  -size <n>[b|k|m|g|t|p|e], -sectors <n>, -megabytes <n>\n"
    "                      size of the image\n"
    "  -ov                 replace an existing image\n"
    "  -uid <id>, -gid <id>, -mode <octal>\n"
    "                      of the root folder\n"
    "  -quiet, -plist, -puppetstrings\n"
    "\n"
    "Options of convert:\n"
    "  -format UDZO|UDRO|ULMO|ULFO|UDBZ|UDRW\n"
    "  -o <image>, -ov, -imagekey zlib-level=0..9, -tasks <n>\n"
    "  -srcimagekey diskimage-class=CRawDiskImage\n"
    "                      take the source as a raw disk\n"
    "  -quiet, -plist, -puppetstrings\n";

int create(const std::vector<std::string> &args, std::ostream &out,
           std::ostream &err) {
  create::Options options;
  std::vector<std::string> warnings;
  std::string message;
  const OptionResult result =
      parseCreateOptions(args, options, warnings, message);

  for (const std::string &warning : warnings)
    err << "hdiutil: create: warning: " << warning << std::endl;

  if (result == OPTIONS_USAGE) {
    err << "hdiutil: create: " << message << std::endl << Usage;
    return 1;
  }

  if (result == OPTIONS_OK) {
    std::vector<std::string> late;
    const bool done = create::run(options, out, late, message);

    for (const std::string &warning : late)
      err << "hdiutil: create: warning: " << warning << std::endl;

    if (done)
      return 0;
  }

  err << "hdiutil: create failed - " << message << std::endl;
  return 1;
}

int convertImage(const std::vector<std::string> &args, std::ostream &out,
                 std::ostream &err) {
  convert::Options options;
  std::vector<std::string> warnings;
  std::string message;
  const OptionResult result =
      parseConvertOptions(args, options, warnings, message);
  bool done = false;

  if (result == OPTIONS_OK)
    done = convert::run(options, out, warnings, message);

  for (const std::string &warning : warnings)
    err << "hdiutil: convert: warning: " << warning << std::endl;

  if (result == OPTIONS_USAGE) {
    err << "hdiutil: convert: " << message << std::endl << Usage;
    return 1;
  }

  if (done)
    return 0;

  err << "hdiutil: convert failed - " << message << std::endl;
  return 1;
}

int verifyImage(const std::vector<std::string> &args, std::ostream &out,
                std::ostream &err) {
  verify::Options options;
  std::string message;

  for (const std::string &arg : args) {
    if (arg == "-quiet")
      options.quiet = true;
    else if (arg.size() > 1 && arg[0] == '-')
      message = "unknown option \"" + arg + "\"";
    else if (!options.image.empty())
      message = "only one image can be given";
    else
      options.image = arg;
  }

  if (message.empty() && options.image.empty())
    message = "image name parameter missing";

  if (!message.empty()) {
    err << "hdiutil: verify: " << message << std::endl << Usage;
    return 1;
  }

  if (verify::run(options, out, message))
    return 0;

  if (!message.empty())
    err << "hdiutil: verify failed - " << message << std::endl;

  return 1;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  if (args.empty()) {
    err << Usage;
    return 1;
  }

  const std::string &verb = args[0];

  if (verb == "help" || verb == "-help" || verb == "--help") {
    out << Usage;
    return 0;
  }

  if (verb == "--version") {
    out << util::formatBuildInfo("hdiutil");
    return 0;
  }

  if (verb == "create")
    return create({args.begin() + 1, args.end()}, out, err);

  if (verb == "convert")
    return convertImage({args.begin() + 1, args.end()}, out, err);

  if (verb == "verify")
    return verifyImage({args.begin() + 1, args.end()}, out, err);

  if (verb == "makehybrid" || verb == "unflatten" ||
      verb == "attach" || verb == "detach")
    err << "hdiutil: " << verb << " is not supported" << std::endl;
  else
    err << "hdiutil: unknown verb \"" << verb << "\"" << std::endl << Usage;

  return 1;
}

} // namespace program
