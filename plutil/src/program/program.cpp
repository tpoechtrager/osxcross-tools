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
 *  exception for OpenSSL; see plutil/COPYING.                   *
 ***********************************************************************/

#include "program/program.h"

#include <cerrno>
#include <iterator>

#include "common/base/plist/load.h"
#include "common/base/plist/plist.h"
#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "output/json.h"
#include "output/print.h"
#include "output/raw.h"
#include "program/options.h"

namespace program {

namespace {

const char *const Help =
    "plutil: [command] [options] file...\n"
    "A file named '-' is the standard input. The default command is -lint.\n"
    "  -help                      show this text\n"
    "  -lint                      check the files for syntax errors\n"
    "  -convert <fmt>             rewrite the files as xml1, binary1, json or\n"
    "                             raw\n"
    "  -create <fmt>              create an empty property list\n"
    "  -p                         print the files for people\n"
    "Options:\n"
    "  -o <path>                  write to path; '-' is the standard output\n"
    "  -e <extension>             replace the extension of the input\n"
    "  -r                         write JSON for people\n"
    "  -s                         say nothing on success\n"
    "  -n                         no line break at the end of raw output\n"
    "  --                         only files follow\n"
    "  --version                  show the version of the build\n";

struct Context {
  const Options &options;
  std::istream &in;
  std::ostream &out;
  std::ostream &err;
};

// The name of the file in messages.
std::string getName(const std::string &file) {
  return file == "-" ? "<stdin>" : file;
}

std::string getDisplayName(const std::string &path) {
  return path.empty() ? path : util::getBaseName(path);
}

// Why a file could not be read, as Apple's tool words it.
std::string describeReadError(const std::string &file, int error) {
  if (file.empty())
    return ": Empty path specified";

  const std::string start = file + ": (The file \xe2\x80\x9c" +
                            getDisplayName(file) +
                            "\xe2\x80\x9d couldn\xe2\x80\x99t be opened";

  if (error == ENOENT)
    return start + " because there is no such file.)";

  if (error == EACCES || error == EPERM)
    return start + " because you don\xe2\x80\x99t have permission to view "
                   "it.)";

  return start + ".)";
}

// Why 'path' could not be written, for the input 'file'.
std::string describeWriteError(const std::string &file,
                               const std::string &path, int error) {
  const std::string start = file + ": (";
  const std::string name =
      "\xe2\x80\x9c" + getDisplayName(path) + "\xe2\x80\x9d";
  std::string folder = util::getDirName(path);
  folder = getDisplayName(util::getRealPath(folder.empty() ? "." : folder));

  if (error == ENOENT)
    return start + "The file " + name + " doesn\xe2\x80\x99t exist.)";

  if (error == EACCES || error == EPERM)
    return start + "You don\xe2\x80\x99t have permission to save the file " +
           name + " in the folder \xe2\x80\x9c" + folder + "\xe2\x80\x9d.)";

  return start + "The file " + name + " couldn\xe2\x80\x99t be saved in the "
         "folder \xe2\x80\x9c" + folder + "\xe2\x80\x9d.)";
}

// Writes the output of the input 'file' to 'path', in place if it exists, as
// Apple's tool does; "-" is the standard output.
bool writeOutput(Context &context, const std::string &file,
                 const std::string &path, const std::string &content) {
  if (path == "-") {
    context.out << content;
    return true;
  }

  const util::Bytes data = util::toBytes(content);
  platform::FileInfo info;
  std::string error;

  if (platform::getFileInfo(path, /*followLinks=*/true, info)) {
    if (platform::overwriteFile(path, data, error))
      return true;
  } else if (errno == ENOENT && !platform::getFileInfo(
                                    path, /*followLinks=*/false, info)) {
    util::OutputFile output;

    if (output.open(path, /*overwrite=*/false, {}, error) &&
        output.write(data.data(), data.size()) && output.commit(error))
      return true;
  } else {
    // A link to nothing: create its target.
    if (util::writeFile(path, data))
      return true;
  }

  const int failure = errno;
  context.err << describeWriteError(file, path, failure) << "\n";
  return false;
}

// The text of 'value' in a format of -convert, -create or -extract. False with
// the message.
bool encode(const Options &options, const std::string &format,
            const plist::Value &value, std::string &content,
            std::string &error) {
  if (format == "json") {
    error = "Invalid object in plist for JSON format";
    return output::writeJSON(value, options.readable, content);
  }

  if (format == "raw") {
    if (!output::raw(value, content)) {
      error = "Invalid object in plist for raw format";
      return false;
    }

    if (!options.noNewline)
      content += "\n";

    return true;
  }

  const bool binary = format == "binary1";

  if (!plist::check(value, binary ? plist::BINARY_FORMAT : plist::XML_FORMAT,
                    error))
    return false;

  content = binary ? plist::writeBinary(value) : plist::writeXML(value);
  return true;
}

bool isFormat(const std::string &format) {
  return format == "xml1" || format == "binary1" || format == "json" ||
         format == "raw";
}

// The path with 'extension' in place of its own.
std::string replaceExtension(const std::string &path,
                             const std::string &extension) {
  const size_t slash = path.find_last_of('/');
  const size_t dot = path.find_last_of('.');
  const bool hasExtension =
      dot != std::string::npos && dot &&
      (slash == std::string::npos || dot > slash + 1);
  return path.substr(0, hasExtension ? dot : path.size()) + "." + extension;
}

std::string getDestination(const Options &options, const std::string &file) {
  if (options.hasOutput)
    return options.output;

  // Without -o, the standard input is written to a file named "-", also with
  // -e.
  if (file == "-")
    return "./-";

  if (options.hasExtension)
    return replaceExtension(file, options.extension);

  return file;
}

bool readInput(Context &context, const std::string &file, util::Bytes &data) {
  if (file == "-") {
    data.assign(std::istreambuf_iterator<char>(context.in),
                std::istreambuf_iterator<char>());

    if (!data.empty())
      return true;

    context.err << "<stdin>: (Unable to read file from standard input)\n";
    return false;
  }

  if (util::readFile(file, data))
    return true;

  const int error = errno;
  context.err << describeReadError(file, error) << "\n";
  return false;
}

// Reads the property list of 'file'; false after a message.
bool loadInput(Context &context, const std::string &file,
               plist::Loaded &loaded) {
  util::Bytes data;

  if (!readInput(context, file, data))
    return false;

  const bool lint = context.options.command == LINT;

  if (plist::load(util::toString(data), /*json=*/!lint, loaded))
    return true;

  if (lint)
    context.err << getName(file) << ": (" << loaded.error << ")\n";
  else
    context.err << getName(file) << ": Property List error: " << loaded.error
                << " / JSON error: " << loaded.jsonError << "\n";

  return false;
}

bool runFile(Context &context, const std::string &file) {
  const Options &options = context.options;
  plist::Loaded loaded;

  if (!loadInput(context, file, loaded))
    return false;

  if (options.command == LINT) {
    if (!options.silent)
      context.out << getName(file) << ": OK\n";

    return true;
  }

  if (options.command == PRINT) {
    context.out << output::print(loaded.value);
    return true;
  }

  std::string content, error;

  // A set is read as an array, but no format can hold it.
  if (loaded.hasSet) {
    error = "Invalid object in plist for property list format";
  } else if (encode(options, options.format, loaded.value, content, error)) {
    return writeOutput(context, getName(file), getDestination(options, file),
                       content);
  }

  context.err << getName(file) << ": " << error << "\n";
  return false;
}

// -create: an empty dictionary in every file; -o is ignored, as by Apple's
// tool.
int create(Context &context) {
  const Options &options = context.options;
  std::string content, error;

  if (options.format != "raw" &&
      !encode(options, options.format, plist::makeDict(), content, error)) {
    context.err << error << "\n";
    return 1;
  }

  int status = 0;

  for (const std::string &file : options.files) {
    // Apple's tool prints two line breaks for raw.
    if (!writeOutput(context, file, file,
                     options.format == "raw" && file == "-" ? "\n\n"
                                                            : content))
      status = 1;
  }

  return status;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err) {
  Options options;
  std::string error;

  if (args.empty()) {
    err << "No files specified.\n";
    return 1;
  }

  if (!parseOptions(args, options, error)) {
    err << error << "\n";
    return 1;
  }

  if (options.command == HELP) {
    out << Help;
    return 0;
  }

  if (options.command == VERSION) {
    out << util::formatBuildInfo("plutil");
    return 0;
  }

  if ((options.command == CONVERT || options.command == CREATE) &&
      !isFormat(options.format)) {
    err << "Unknown format specifier: " << options.format << "\n";
    return 1;
  }

  if (options.header && options.format != "objc") {
    err << "-header is only valid for objc literal conversions.\n";
    return 1;
  }

  Context context = {options, in, out, err};

  if (options.command == CREATE)
    return create(context);

  int status = 0;

  for (const std::string &file : options.files) {
    if (!runFile(context, file))
      status = 1;
  }

  return status;
}

} // namespace program
