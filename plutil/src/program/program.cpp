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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "program/program.h"

#include <algorithm>
#include <cerrno>
#include <iterator>

#include "common/base/json/json.h"
#include "common/base/plist/load.h"
#include "common/base/plist/plist.h"
#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "edit/edit.h"
#include "edit/keypath.h"
#include "output/order.h"
#include "output/print.h"
#include "output/raw.h"
#include "output/source.h"
#include "program/options.h"

namespace program {

namespace {

const char *const Help =
    "plutil: [command] [options] file...\n"
    "A file named '-' is the standard input. The default command is -lint.\n"
    "  -help                      show this text\n"
    "  -lint                      check the files for syntax errors\n"
    "  -convert <fmt>             rewrite the files as xml1, binary1, json,\n"
    "                             raw, swift or objc\n"
    "  -create <fmt>              create an empty property list\n"
    "  -insert <path> <type>      add a value; arrays and dictionaries take\n"
    "                             no value, other types one\n"
    "  -replace <path> <type>     add a value or change it\n"
    "  -remove <path>             remove a value\n"
    "  -extract <path> <fmt>      write the value at the key path\n"
    "  -type <path>               print the type of the value\n"
    "Types: -bool -integer -float -string -date -data -xml -json -array\n"
    "  -dictionary. A key path is like dict.array.0; \\. is a dot in a key.\n"
    "  -p                         print the files for people\n"
    "Options:\n"
    "  -o <path>                  write to path; '-' is the standard output\n"
    "  -e <extension>             replace the extension of the input\n"
    "  -r                         write JSON for people\n"
    "  -header                    with objc, also write the header file\n"
    "  -append                    add to the array at the key path\n"
    "  -expect <type>             fail if -extract or -type find another\n"
    "                             type\n"
    "  -s                         say nothing on success\n"
    "  -n                         no line break at the end of raw output\n"
    "  --                         only files follow\n"
    "  --version                  show the version of the build\n";

struct Context {
  const Options &options;
  std::istream &in;
  std::ostream &out;
  std::ostream &err;
  plist::Value value; // of -insert and -replace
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

// Raw output and type names end with a line break on the standard output
// only.
void endLine(const Options &options, const std::string &path,
             std::string &content) {
  if (path == "-" && !options.noNewline)
    content += "\n";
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

// JSON as plutil writes it: "/" as "\/", no line break at the end and, with
// -r, the keys in the order of lessKey(). False if JSON cannot hold the value,
// which includes a root that is not a dictionary or array.
bool writeJSON(const plist::Value &value, bool readable, std::string &content) {
  json::WriteOptions options;
  options.readable = readable;
  options.escapeSlash = true;
  options.strict = true;
  options.lessKey = output::lessKey;
  return (value.isDict() || value.isArray()) &&
         json::write(value, options, content);
}

// The text of 'value' in a format of -convert, -create or -extract. False with
// the message.
bool encode(const Options &options, const std::string &format,
            const plist::Value &value, std::string &content,
            std::string &error) {
  if (format == "json") {
    error = "Invalid object in plist for JSON format";
    return writeJSON(value, options.readable, content);
  }

  if (format == "raw") {
    error = "Invalid object in plist for raw format";
    return output::raw(value, content);
  }

  const bool binary = format == "binary1";

  if (!plist::check(value, binary ? plist::BINARY_FORMAT : plist::XML_FORMAT,
                    error))
    return false;

  content = binary ? plist::writeBinary(value) : plist::writeXML(value);
  return true;
}

bool isSource(const std::string &format) {
  return format == "swift" || format == "objc";
}

bool isFormat(const std::string &format) {
  return format == "xml1" || format == "binary1" || format == "json" ||
         format == "raw" || isSource(format);
}

bool hasExtension(const std::string &path) {
  const size_t slash = path.find_last_of('/');
  const size_t dot = path.find_last_of('.');
  return dot != std::string::npos && dot &&
         (slash == std::string::npos || dot > slash + 1);
}

// The path with 'extension' in place of its own.
std::string replaceExtension(const std::string &path,
                             const std::string &extension) {
  return path.substr(0, hasExtension(path) ? path.find_last_of('.')
                                           : path.size()) +
         "." + extension;
}

std::string getDestination(const Options &options, const std::string &file,
                           const std::string &format) {
  if (options.hasOutput)
    return options.output;

  // Without -o, the standard input is written to a file named "-", also with
  // -e.
  if (file == "-")
    return "./-";

  // Source code gets its own extension, -e does not count.
  if (isSource(format))
    return hasExtension(file)
               ? replaceExtension(file, format == "swift" ? "swift" : "m")
               : file;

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

const char *const SetError =
    "Invalid object in plist for property list format";

// Writes 'value' as Swift or Objective-C to 'path', and with -header the
// header next to it.
bool saveSource(Context &context, const std::string &file,
                const std::string &path, const std::string &format,
                const plist::Value &value) {
  const bool objc = format == "objc";
  output::Source source;
  std::string error;

  if (!(objc ? output::writeObjC : output::writeSwift)(value, file, source,
                                                       error)) {
    context.err << getName(file) << ": " << error << "\n";
    return false;
  }

  if (path != "-" && objc) {
    const std::string header = replaceExtension(path, "h");

    if (context.options.header) {
      // Apple's tool overwrites the source with the header then.
      if (header == path || !hasExtension(path)) {
        context.err << getName(file)
                    << ": -header needs an output name with an extension "
                       "other than .h\n";
        return false;
      }

      if (!writeOutput(context, getName(file), header, source.header))
        return false;
    }

    source.code =
        "#import \"" + util::getBaseName(header) + "\"\n\n" + source.code;
  }

  return writeOutput(context, getName(file), path, source.code);
}

// Encodes 'value' and writes it to 'path'; false after a message.
bool save(Context &context, const std::string &file, const std::string &path,
          const std::string &format, const plist::Value &value) {
  if (isSource(format))
    return saveSource(context, file, path, format, value);

  std::string content, error;

  if (encode(context.options, format, value, content, error)) {
    if (format == "raw")
      endLine(context.options, path, content);

    return writeOutput(context, getName(file), path, content);
  }

  context.err << getName(file) << ": " << error << "\n";
  return false;
}

// The type in the messages of -expect.
std::string describeType(const std::string &type) {
  return type == "bool" ? "boolean" : type;
}

// -extract and -type. Raw output and types never go to the input.
bool query(Context &context, const std::string &file,
           const plist::Loaded &loaded) {
  const Options &options = context.options;
  const plist::Value *value = edit::find(loaded.value, options.keyPath);

  if (!value) {
    context.err << getName(file)
                << ": Could not extract value, error: No value at that key "
                   "path or invalid key path: "
                << options.keyPath << "\n";
    return false;
  }

  if (options.hasExpect &&
      output::getTypeName(*value) != options.expect) {
    context.err << getName(file) << ": Value at [" << options.keyPath
                << "] expected to be " << describeType(options.expect)
                << " but is " << describeType(output::getTypeName(*value))
                << "\n";
    return false;
  }

  const std::string print = options.hasOutput ? options.output : "-";

  if (options.command == TYPE) {
    std::string name = output::getTypeName(*value);
    endLine(options, print, name);
    return writeOutput(context, getName(file), print, name);
  }

  if (options.format == "raw")
    return save(context, file, print, options.format, *value);

  if (loaded.hasSet) {
    context.err << getName(file) << ": " << SetError << "\n";
    return false;
  }

  return save(context, file, getDestination(options, file, options.format),
              options.format, *value);
}

// -insert, -replace and -remove keep the format of the file.
bool change(Context &context, const std::string &file,
            plist::Loaded &loaded) {
  const Options &options = context.options;
  std::string error;

  const bool done =
      options.command == REMOVE
          ? edit::remove(loaded.value, options.keyPath, error)
          : edit::insert(loaded.value, options.keyPath, context.value,
                         options.command == REPLACE, options.append, error);

  if (done && loaded.format == plist::OPENSTEP_FORMAT)
    error = "Conversion to OpenStep format is not supported";
  else if (done && loaded.hasSet)
    error = SetError;

  if (!error.empty()) {
    context.err << getName(file) << ": " << error << "\n";
    return false;
  }

  const char *format = loaded.format == plist::BINARY_FORMAT ? "binary1"
                       : loaded.format == plist::JSON_FORMAT ? "json"
                                                             : "xml1";
  return save(context, file, getDestination(options, file, format), format,
              loaded.value);
}

bool runFile(Context &context, const std::string &file) {
  const Options &options = context.options;
  plist::Loaded loaded;

  if (!loadInput(context, file, loaded))
    return false;

  switch (options.command) {
  case LINT:
    if (!options.silent)
      context.out << getName(file) << ": OK\n";

    return true;
  case PRINT:
    context.out << output::print(loaded.value);
    return true;
  case INSERT:
  case REPLACE:
  case REMOVE:
    return change(context, file, loaded);
  case EXTRACT:
  case TYPE:
    return query(context, file, loaded);
  default:
    break;
  }

  // A set is read as an array, but no format can hold it.
  if (loaded.hasSet) {
    context.err << getName(file) << ": " << SetError << "\n";
    return false;
  }

  return save(context, file, getDestination(options, file, options.format),
              options.format, loaded.value);
}

bool isType(const std::string &name) {
  static const char *const Types[] = {"bool",       "integer", "float",
                                      "string",     "date",    "data",
                                      "dictionary", "array"};
  return std::find(std::begin(Types), std::end(Types), name) !=
         std::end(Types);
}

// -create: an empty dictionary in every file; -o is ignored, as by Apple's
// tool.
int create(Context &context) {
  const Options &options = context.options;
  std::string content, error;

  if (options.format != "raw" && !isSource(options.format) &&
      !encode(options, options.format, plist::makeDict(), content, error)) {
    context.err << error << "\n";
    return 1;
  }

  int status = 0;

  for (const std::string &file : options.files) {
    // Apple's tool writes a line break for raw, two to the standard output.
    if (options.format == "raw")
      content = file == "-" ? "\n\n" : "\n";

    // Apple's tool writes this for an empty dictionary from no file.
    if (options.format == "swift")
      content = "/// Generated from -\nlet - = [\n    ]";
    else if (options.format == "objc")
      content = "/// Generated from -\n__attribute__((visibility(\"hidden\")))"
                "\nNSDictionary * const _ = @{\n};";

    if (!writeOutput(context, file, file, content))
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

  // Windows: the names of output files are made from these.
  for (std::string &file : options.files)
    file = platform::normalizePath(file);

  options.output = platform::normalizePath(options.output);

  if (options.command == HELP) {
    out << Help;
    return 0;
  }

  if (options.command == VERSION) {
    out << util::formatBuildInfo("plutil");
    return 0;
  }

  if ((options.command == CONVERT || options.command == CREATE ||
       options.command == EXTRACT) &&
      !isFormat(options.format)) {
    err << "Unknown format specifier: " << options.format << "\n";
    return 1;
  }

  if (options.header && options.format != "objc") {
    err << "-header is only valid for objc literal conversions.\n";
    return 1;
  }

  if (options.hasExpect && !isType(options.expect)) {
    err << "-expect type [" << options.expect << "] not valid.\n";
    return 1;
  }

  Context context = {options, in, out, err, plist::Value()};

  if ((options.command == INSERT || options.command == REPLACE) &&
      !edit::makeValue(options.type, options.value, context.value, error)) {
    err << error << "\n";
    return 1;
  }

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
