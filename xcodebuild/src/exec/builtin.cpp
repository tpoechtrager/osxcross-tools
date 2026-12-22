/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "exec/builtin.h"

#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "common/codesign/signature/entitlements.h"
#include "common/base/util/text.h"
#include "exec/info-plist.h"

namespace exec {
namespace {

// Writes a file only if its content changes, so that the steps that read
// it stay up to date. A script gets the mode of a program.
bool writeContent(const std::string &path, const std::string &content,
                  std::string &error) {
  util::Bytes old;

  if (util::readFile(path, old) && util::toString(old) == content)
    return true;

  if (!util::makeDirectories(util::getDirName(path)) ||
      !util::writeFile(path, util::toBytes(content)) ||
      (util::startsWith(content, "#!") && !util::setMode(path, 0755))) {
    error = "unable to write file '" + path + "'";
    return false;
  }

  return true;
}

// If path is dir or in it.
bool isIn(const std::string &path, const std::string &dir) {
  return path == dir || util::startsWith(path, dir + "/");
}

// builtin-copy [options] <source>... <directory>: copies each source into
// the directory, replacing what is there. -exclude names a pattern of
// names to leave out; -resolve-src-symlinks copies what a source that is a
// symbolic link points to. With -rename, the last argument is the path of
// the copy. Stripping is not done: the binaries that a
// build copies are signed, and Xcode does not strip those either.
bool runCopy(const std::vector<std::string> &args, std::string &error) {
  std::vector<std::string> excludes;
  std::vector<std::string> paths;
  bool resolve = false;
  bool rename = false;

  for (size_t i = 1; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if ((arg == "-exclude" || arg == "-strip-tool" ||
         arg == "-bitcode-strip-tool") &&
        i + 1 < args.size()) {
      if (arg == "-exclude")
        excludes.push_back(args[i + 1]);
      ++i;
    } else if (arg == "-resolve-src-symlinks") {
      resolve = true;
    } else if (arg == "-rename") {
      rename = true;
    } else if (!util::startsWith(arg, "-")) {
      paths.push_back(arg);
    }
  }

  if (paths.size() < 2) {
    error = "builtin-copy: no source or destination";
    return false;
  }

  const std::string last = paths.back();
  const std::string dir = rename ? util::getDirName(last) : last;
  paths.pop_back();

  if (!util::makeDirectories(dir)) {
    error = "unable to create directory '" + dir + "'";
    return false;
  }

  for (const std::string &path : paths) {
    const std::string source =
        resolve && util::isSymlink(path) ? util::getRealPath(path) : path;
    const std::string destination =
        rename ? last : util::joinPath(dir, util::getBaseName(path));

    if (!util::pathExists(source)) {
      error = path + ": No such file or directory";
      return false;
    }

    // The copy would never end, or remove the source.
    const std::string realSource = util::getRealPath(source);
    const std::string realDestination =
        util::joinPath(util::getRealPath(util::getDirName(destination)),
                       util::getBaseName(destination));

    if (isIn(realDestination, realSource) ||
        isIn(realSource, realDestination)) {
      error = "unable to copy '" + path + "' into itself ('" + destination +
              "')";
      return false;
    }

    if (!util::removeTree(destination) ||
        !util::copyTree(source, destination, excludes)) {
      error = "unable to copy '" + path + "' to '" + destination + "'";
      return false;
    }
  }

  return true;
}

// builtin-copyStrings [--validate] [--outputencoding UTF-16]
// --outfilename <name> --outdir <directory> -- <source>
bool runCopyStrings(const std::vector<std::string> &args,
                    std::string &error) {
  std::string name;
  std::string dir;
  std::string source;

  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--outfilename" && i + 1 < args.size())
      name = args[++i];
    else if (args[i] == "--outdir" && i + 1 < args.size())
      dir = args[++i];
    else if (args[i] == "--outputencoding" && i + 1 < args.size())
      ++i;
    else if (args[i] == "--" && i + 1 < args.size())
      source = args[++i];
  }

  util::Bytes data;
  std::string converted;

  if (source.empty() || dir.empty() || !util::readFile(source, data)) {
    error = "unable to read file '" + source + "'";
    return false;
  }

  if (!convertStrings(util::toString(data), converted, error)) {
    error = source + ": " + error;
    return false;
  }

  const std::string output =
      util::joinPath(dir, name.empty() ? util::getBaseName(source) : name);

  if (!util::makeDirectories(dir) ||
      !util::writeFile(output, util::toBytes(converted))) {
    error = "unable to write file '" + output + "'";
    return false;
  }

  return true;
}

// builtin-productPackagingUtility [<entitlements>] -entitlements -format
// xml -o <file>: writes the entitlements that the plan has put together.
bool runProductPackaging(const plan::Step &step, std::string &error) {
  const std::vector<std::string> &args = step.command;
  std::string output;

  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "-o" && i + 1 < args.size()) {
      output = args[++i];
    } else if (args[i] == "-format" && i + 1 < args.size()) {
      ++i;
    } else if (!util::startsWith(args[i], "-") &&
               !util::isRegularFile(args[i])) {
      error = "The file \"" + args[i] +
              "\" could not be opened. Verify the value of the "
              "CODE_SIGN_ENTITLEMENTS build setting.";
      return false;
    }
  }

  return writeContent(output, step.content, error);
}

// derq query -f xml -i <entitlements> -o <file> --raw: writes the entitlements
// in DER.
bool runDERQuery(const plan::Step &step, std::string &error) {
  util::Bytes data;
  util::Bytes der;

  if (step.inputs.empty() || !util::readFile(step.inputs[0], data)) {
    error = "unable to read the entitlements";
    return false;
  }

  return signature::encodeEntitlements(util::toString(data), der, error) &&
         writeContent(step.outputs[0], util::toString(der), error);
}

// UTF-16 code units of UTF-8 text. False for bytes that are not UTF-8.
bool decodeUTF8(const std::string &text, std::vector<unsigned> &units) {
  for (size_t i = 0; i < text.size();) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    size_t length = 1;
    unsigned code = lead;

    if (lead >= 0xf8 || (lead >= 0x80 && lead < 0xc0))
      return false;

    if (lead >= 0xf0) {
      length = 4;
      code = lead & 0x07;
    } else if (lead >= 0xe0) {
      length = 3;
      code = lead & 0x0f;
    } else if (lead >= 0xc0) {
      length = 2;
      code = lead & 0x1f;
    }

    if (i + length > text.size())
      return false;

    for (size_t k = 1; k < length; ++k) {
      const unsigned char next = static_cast<unsigned char>(text[i + k]);

      if ((next & 0xc0) != 0x80)
        return false;

      code = code << 6 | (next & 0x3f);
    }

    i += length;

    if (code >= 0x10000) {
      code -= 0x10000;
      units.push_back(0xd800 | code >> 10);
      units.push_back(0xdc00 | (code & 0x3ff));
    } else {
      units.push_back(code);
    }
  }

  return true;
}

} // unnamed namespace

bool isBuiltin(const plan::Step &step) {
  return step.command.empty() ||
         util::startsWith(step.command[0], "builtin-") ||
         step.kind == "ProcessProductPackagingDER" ||
         step.kind == "MkDir" || step.kind == "SymLink" || step.kind == "Touch";
}

bool runBuiltin(const plan::Step &step, const settings::Table &table,
                std::string &error) {
  const std::vector<std::string> &c = step.command;

  if (c.empty())
    return writeContent(step.outputs[0], step.content, error);

  const std::string &name = c[0];

  if (step.kind == "MkDir" || name == "builtin-create-build-directory") {
    if (!util::makeDirectories(c.back())) {
      error = "unable to create directory '" + c.back() + "'";
      return false;
    }

    return true;
  }

  if (step.kind == "SymLink") {
    // ln -sfh <value> <path>
    if (c.size() < 2 || !util::makeDirectories(util::getDirName(c.back())) ||
        !util::makeSymlink(c[c.size() - 2], c.back())) {
      error = "unable to create symbolic link '" + c.back() + "'";
      return false;
    }

    return true;
  }

  if (step.kind == "Touch") {
    // touch -c: a path that does not exist is not created.
    if (util::pathExists(c.back()) && !util::touchFile(c.back())) {
      error = "unable to touch '" + c.back() + "'";
      return false;
    }

    return true;
  }

  if (name == "builtin-copy")
    return runCopy(c, error);

  if (name == "builtin-copyStrings")
    return runCopyStrings(c, error);

  if (name == "builtin-infoPlistUtility")
    return processInfoPlist(std::vector<std::string>(c.begin() + 1, c.end()),
                            table, error);

  if (step.kind == "ProcessProductPackagingDER")
    return runDERQuery(step, error);

  if (name == "builtin-productPackagingUtility")
    return runProductPackaging(step, error);

  error = "unknown builtin command '" + name + "'";
  return false;
}

bool convertStrings(const std::string &input, std::string &output,
                    std::string &error) {
  std::vector<unsigned> units;
  const bool littleEndian = util::startsWith(input, "\xff\xfe");

  if (littleEndian || util::startsWith(input, "\xfe\xff")) {
    if (input.size() % 2) {
      error = "the UTF-16 text has an odd number of bytes";
      return false;
    }

    for (size_t i = 2; i < input.size(); i += 2) {
      const unsigned first = static_cast<unsigned char>(input[i]);
      const unsigned second = static_cast<unsigned char>(input[i + 1]);
      units.push_back(littleEndian ? second << 8 | first
                                   : first << 8 | second);
    }
  } else {
    const std::string text =
        util::startsWith(input, "\xef\xbb\xbf") ? input.substr(3) : input;

    if (!decodeUTF8(text, units)) {
      error = "the text is neither UTF-8 nor UTF-16 with a byte order mark";
      return false;
    }
  }

  // The byte order of the Mac: little-endian, with the mark in front.
  output = "\xff\xfe";

  for (unsigned unit : units) {
    output += static_cast<char>(unit & 0xff);
    output += static_cast<char>(unit >> 8);
  }

  return true;
}

} // namespace exec
