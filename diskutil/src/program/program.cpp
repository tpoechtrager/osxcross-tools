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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "program/program.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/build-info.h"
#include "common/formats/compress/lzfse.h"
#include "create/create.h"
#include "info/collect.h"
#include "info/print.h"
#include "program/options.h"
#include "forward/forward.h"

namespace program {

namespace {

const int UsageStatus = 64;

const char *const Help =
    "Usage: diskutil image create from [options] <source> <image>\n"
    "       diskutil image create blank --size <size> [options] <image>\n"
    "       diskutil image info [--plist] [--extra] <image>\n"
    "       diskutil --help | --version\n"
    "\n"
    "Options of create from:\n"
    "  -f, --format UDZO|UDRO|ULMO|ULFO|RAW\n"
    "  --volumeName <name>   of the volume that is made of a folder\n"
    "Options of create blank:\n"
    "  -s, --size <size>     in bytes, or with b, s, k, m, g, t, p, e; \"ib\" "
    "for 1024\n"
    "  --fs APFS|None        file system, APFS by default\n"
    "  -f, --format RAW\n"
    "  --volumeName <name>\n"
    "Both take --plist.\n";

// The usage lines of Apple's diskutil, which its error messages show.
const char *const ImageUsage =
    "diskutil image [--verbose] [--stdinpassphrase] [--plist] <subcommand>";
const char *const CreateUsage =
    "diskutil image create [--encrypt] [--verbose] [--stdinpassphrase] "
    "[--plist] <subcommand>";
const char *const FromUsage =
    "diskutil image create from [--encrypt] [--verbose] [--stdinpassphrase] "
    "[--plist] [--format <format>] [--volumeName <volumeName>] "
    "[--shadow <shadow> ...] <source> <destination>";
const char *const BlankUsage =
    "diskutil image create blank [--encrypt] [--verbose] [--stdinpassphrase] "
    "[--plist] [--format <format>] --size <size> "
    "[--volumeName <volumeName>] [--fs <fs>] <image-path>";

const char *const InfoUsage =
    "diskutil image info [--verbose] [--stdinpassphrase] [--plist] [--extra] "
    "<image-url>";

const Option Extra = {"--extra", nullptr, nullptr, nullptr, nullptr};
const Option Plist = {"--plist", nullptr, nullptr, nullptr, nullptr};
const Option Verbose = {"--verbose", "-v", nullptr, nullptr, nullptr};
const Option HelpFlag = {"--help", "-h", nullptr, nullptr, nullptr};
const Option Passphrase = {"--stdinpassphrase", nullptr, "--stdinpass",
                           nullptr, nullptr};
const Option Encrypt = {"--encrypt", "-e", nullptr, nullptr, nullptr};
const Option FromFormat = {
    "--format", "-f", nullptr, "<format>",
    "Format of the image: RAW, UDRO, UDZO, ULFO or ULMO."};
const Option BlankFormat = {"--format", "-f", nullptr, "<format>",
                            "Format of the image: RAW."};
const Option VolumeName = {"--volumeName", nullptr, "--volname",
                           "<volumeName>", "Name of the APFS volume."};
const Option Shadow = {"--shadow", nullptr, nullptr, "<shadow>",
                       "Shadow file of the source image."};
const Option Size = {"--size", "-s", nullptr, "<size>",
                     "Size of the image, in bytes without a unit."};
const Option FileSystem = {"--fs", nullptr, nullptr, "<fs>",
                           "File system: APFS or None."};

std::string toLower(std::string text) {
  for (char &c : text) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return text;
}

class Command {
public:
  Command(const std::vector<std::string> &args, const std::string &systemTool,
          std::ostream &out, std::ostream &err)
      : args(args), systemTool(systemTool), out(out), err(err) {}

  int run() {
    if (args.empty()) {
      err << Help;
      return 1;
    }

    if (args[0] == "--help" || args[0] == "-h") {
      out << Help;
      return 0;
    }

    if (args[0] == "--version") {
      out << util::formatBuildInfo("diskutil");
      return 0;
    }

    if (args[0] != "image")
      return passOn("'" + args[0] + "' is not supported; only 'image' is");

    return image();
  }

private:
  int usageError(const std::string &message, const char *usage) {
    const std::string text = usage;
    // The command in front of the first option.
    const std::string command = text.substr(0, text.find(" ["));
    err << "Error: " << message << "\nUsage: " << text << "\n  See '"
        << command << " --help' for more information.\n";
    return UsageStatus;
  }

  int fail(const std::string &message) {
    err << "Error: " << message << std::endl;
    return 1;
  }

  // What Apple's diskutil does and ours does not.
  int refuse(const std::string &message) {
    return fail(message + (systemTool.empty()
                               ? ""
                               : " (" + systemTool + " can do it)"));
  }

  int passOn(const std::string &refusal) {
    if (systemTool.empty())
      return fail(refusal);

    std::string error;
    forward::passOn(systemTool, args, error);
    return fail(error);
  }

  int help() {
    out << Help;
    return 0;
  }

  int image() {
    Arguments parsed;
    size_t next = 0;
    std::string message;

    if (!parseArguments(args, 1, {Plist, Verbose, Passphrase, HelpFlag}, 1,
                        /*firstPositionalEnds=*/true, parsed, next, message)) {
      // The options of "attach" are not ours to judge. The first name of a
      // command decides, so that a command of ours is never passed on, also
      // when one of its operands is called "attach".
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "create" || args[i] == "info")
          break;

        if (isSystemCommand(args[i]))
          return passOnImage(args[i]);
      }

      return usageError(message, ImageUsage);
    }

    if (parsed.positionals.empty() || parsed.has("--help"))
      return help();

    const std::string command = parsed.positionals[0];

    if (command == "create")
      return create(next, parsed);

    if (command == "info")
      return imageInfo(next, parsed);

    if (isSystemCommand(command))
      return passOnImage(command);

    return usageError("Unexpected argument '" + command + "'", ImageUsage);
  }

  int imageInfo(size_t start, const Arguments &before) {
    Arguments parsed = before;
    parsed.positionals.clear();
    size_t next = 0;
    std::string message;

    if (!parseArguments(args, start,
                        {Plist, Verbose, Passphrase, HelpFlag, Extra}, 1,
                        /*firstPositionalEnds=*/false, parsed, next, message))
      return usageError(message, InfoUsage);

    if (parsed.has("--help") || (start == args.size()))
      return help();

    if (parsed.positionals.empty())
      return usageError("Missing expected argument '<image-url>'", InfoUsage);

    if (const int status = checkEncryption(parsed))
      return status;

    const std::string &path = parsed.positionals[0];
    platform::FileInfo type;

    if (!platform::getFileInfo(path, true, type) && errno == ENOENT)
      return fail("Disk Image " + platform::getAbsolutePath(path) +
                  " doesn't exist");

    plist::Value facts;
    std::string error;

    if (!info::collect(path, parsed.has("--extra"), facts, error))
      return fail("Failed to retrieve info for disk image: " + error);

    if (parsed.has("--plist")) {
      info::cleanForXML(facts);
      out << plist::writeXML(facts) << std::endl;
    } else {
      info::printText(facts, out);
    }

    return 0;
  }

  static bool isSystemCommand(const std::string &command) {
    return command == "attach" || command == "resize" || command == "chpass";
  }

  int passOnImage(const std::string &command) {
    return passOn("'image " + command + "' is not supported");
  }

  int create(size_t start, const Arguments &before) {
    Arguments parsed = before;
    parsed.positionals.clear();
    size_t next = 0;
    std::string message;

    if (!parseArguments(args, start,
                        {Plist, Verbose, Passphrase, Encrypt, HelpFlag}, 1,
                        /*firstPositionalEnds=*/true, parsed, next, message))
      return usageError(message, CreateUsage);

    if (parsed.positionals.empty() || parsed.has("--help"))
      return help();

    const std::string command = parsed.positionals[0];

    if (command == "from")
      return createFrom(next, parsed);

    if (command == "blank")
      return createBlank(next, parsed);

    return usageError("Unexpected argument '" + command + "'", CreateUsage);
  }

  // Refuses what no command of create takes; 0 if there is nothing.
  int checkEncryption(const Arguments &parsed) {
    if (parsed.has("--encrypt") || parsed.has("--stdinpassphrase"))
      return refuse("encryption is not supported");

    return 0;
  }

  int createFrom(size_t start, const Arguments &before) {
    Arguments parsed = before;
    parsed.positionals.clear();
    size_t next = 0;
    std::string message;

    if (!parseArguments(args, start,
                        {Plist, Verbose, Passphrase, Encrypt, HelpFlag,
                         FromFormat, VolumeName, Shadow},
                        2, /*firstPositionalEnds=*/false, parsed, next,
                        message))
      return usageError(message, FromUsage);

    if (parsed.has("--help") || (start == args.size()))
      return help();

    create::FromRequest request;

    if (parsed.has("--format")) {
      const std::string format = toLower(parsed.get("--format"));

      if (format == "asif" || format == "udsb")
        return refuse("--format " + parsed.get("--format") +
                      " is not supported");

      if (!create::parseFormat(format, request.format))
        return usageError("Invalid format '" + parsed.get("--format") +
                              "'. Valid formats are: ASIF, RAW, UDRO, UDSB, "
                              "UDZO, ULFO, ULMO",
                          FromUsage);

      if (request.format.compression == image::UDIF_LZFSE &&
          !compress::lzfseAvailable())
        return fail("--format " + parsed.get("--format") + ": " +
                    compress::lzfseUnavailableReason());

      request.hasFormat = true;
    }

    if (parsed.has("--volumeName")) {
      if (parsed.get("--volumeName").empty())
        return usageError(invalidValue(VolumeName, parsed, ""), FromUsage);

      request.hasVolumeName = true;
      request.volumeName = parsed.get("--volumeName");
    }

    if (parsed.positionals.size() < 2)
      return usageError(parsed.positionals.empty()
                            ? "Missing expected argument '<source>'"
                            : "Missing expected argument '<destination>'",
                        FromUsage);

    if (const int status = checkEncryption(parsed))
      return status;

    request.source = parsed.positionals[0];
    request.image = parsed.positionals[1];
    request.hasShadow = parsed.has("--shadow");
    request.plist = parsed.has("--plist");
    request.verbose = parsed.has("--verbose");
    create::Failure failure;
    return finish(create::from(request, out, err, failure), failure);
  }

  int createBlank(size_t start, const Arguments &before) {
    Arguments parsed = before;
    parsed.positionals.clear();
    size_t next = 0;
    std::string message;

    if (!parseArguments(args, start,
                        {Plist, Verbose, Passphrase, Encrypt, HelpFlag,
                         BlankFormat, VolumeName, Size, FileSystem},
                        1, /*firstPositionalEnds=*/false, parsed, next,
                        message))
      return usageError(message, BlankUsage);

    if (parsed.has("--help") || (start == args.size()))
      return help();

    create::BlankRequest request;

    if (parsed.has("--size") &&
        !create::parseSize(parsed.get("--size"), request.size))
      return usageError(invalidValue(Size, parsed, ""), BlankUsage);

    if (parsed.has("--fs")) {
      const std::string fs = toLower(parsed.get("--fs"));

      if (fs == "none")
        request.noFileSystem = true;
      else if (fs != "apfs" && fs != "exfat" && fs != "ms-dos")
        return usageError(
            invalidValue(FileSystem, parsed,
                         "Couldn't match file system for " +
                             parsed.get("--fs")),
            BlankUsage);
    }

    if (parsed.has("--volumeName")) {
      if (parsed.get("--volumeName").empty())
        return usageError(invalidValue(VolumeName, parsed, ""), BlankUsage);

      request.volumeName = parsed.get("--volumeName");
    }

    if (!parsed.has("--size"))
      return usageError("Missing value for '--size <size>'", BlankUsage);

    if (parsed.positionals.empty())
      return usageError("Missing expected argument '<image-path>'",
                        BlankUsage);

    if (const int status = checkEncryption(parsed))
      return status;

    const std::string fs = toLower(parsed.get("--fs"));

    if (fs == "exfat" || fs == "ms-dos")
      return refuse("--fs " + parsed.get("--fs") + " is not supported");

    if (parsed.has("--format")) {
      const std::string format = toLower(parsed.get("--format"));

      if (format == "asif" || format == "udsb")
        return refuse("--format " + parsed.get("--format") +
                      " is not supported");

      if (format != "raw")
        return fail("Unknown disk image format: " + parsed.get("--format"));

      request.hasFormat = true;
    }

    request.image = parsed.positionals[0];
    request.plist = parsed.has("--plist");
    request.verbose = parsed.has("--verbose");
    create::Failure failure;
    return finish(create::blank(request, out, err, failure), failure);
  }

  int finish(bool done, const create::Failure &failure) {
    if (done)
      return 0;

    if (failure.unsupported)
      return refuse(failure.message);

    if (!failure.creating)
      return fail(failure.message);

    out << std::endl;
    return fail("Failed to create disk image: " + failure.message);
  }

  const std::vector<std::string> &args;
  const std::string &systemTool;
  std::ostream &out;
  std::ostream &err;
};

} // unnamed namespace

int run(const std::vector<std::string> &args, const std::string &systemTool,
        std::ostream &out, std::ostream &err) {
  return Command(args, systemTool, out, err).run();
}

} // namespace program
