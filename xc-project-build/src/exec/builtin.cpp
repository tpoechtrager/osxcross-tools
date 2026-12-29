/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "exec/builtin.h"

#include <ctime>
#include <sstream>
#include <algorithm>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/plist/openstep.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/plist/plist.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"
#include "exec/info-plist.h"
#include "exec/resources.h"
#include "exec/swift.h"
#include "exec/watch.h"
#include "plan/paths.h"
#include "xcframework/xcframework.h"
#include "signing/provider.h"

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

// Gives files the mode 755 or 644, depending on the execute permission of
// the owner, and directories 755. Links stay as they are.
bool normalizeModes(const std::string &path) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, /*followLinks=*/false, info))
    return false;

  if (info.type == platform::FILE_SYMLINK)
    return true;

  if (info.type != platform::FILE_DIRECTORY)
    return util::setMode(path, info.mode & 0100 ? 0755 : 0644);

  std::vector<std::string> names;

  if (!util::setMode(path, 0755) || !util::listDirectory(path, names))
    return false;

  for (const std::string &name : names) {
    if (!normalizeModes(util::joinPath(path, name)))
      return false;
  }

  return true;
}

// builtin-mergeInfoPlist <output> <source>...: the property lists of the
// architectures as one. Equal files are copied, so that a file that is not
// a property list is reported when it is read. Otherwise the keys of all
// are taken; a key with two values is an error.
bool runMergeInfoPlist(const std::vector<std::string> &args,
                       std::string &error) {
  std::vector<std::string> texts;

  for (size_t i = 2; i < args.size(); ++i) {
    util::Bytes data;

    if (!util::readFile(args[i], data)) {
      error = "unable to read '" + args[i] + "'";
      return false;
    }

    texts.push_back(util::toString(data));
  }

  if (args.size() < 3) {
    error = "builtin-mergeInfoPlist: no source or destination";
    return false;
  }

  std::string output = texts[0];

  if (std::count(texts.begin(), texts.end(), texts[0]) !=
      static_cast<long>(texts.size())) {
    plist::Value merged;

    for (size_t i = 0; i < texts.size(); ++i) {
      plist::Value value;

      if ((!plist::parse(texts[i], value) &&
           !plist::parseOpenStep(texts[i], value, error)) ||
          !value.isDict()) {
        error = "unable to read property list from file: " + args[i + 2];
        return false;
      }

      if (!i) {
        merged = value;
        continue;
      }

      for (size_t k = 0; k < value.size(); ++k) {
        const std::string &key = value.keys[k];

        if (std::find(merged.keys.begin(), merged.keys.end(), key) ==
            merged.keys.end()) {
          merged.set(key, value.values[k]);
        } else if (plist::writeXML(merged[key.c_str()]) !=
                   plist::writeXML(value.values[k])) {
          error = "the key '" + key +
                  "' of the Info.plist differs between the architectures";
          return false;
        }
      }
    }

    output = plist::writeXML(merged);
  }

  return writeContent(args[1], output, error);
}

// True for an executable, a library or a bundle without a signature and
// for a static library. A signature that only the linker wrote does not
// count, as with Xcode.
bool canStrip(const std::string &path) {
  util::Bytes data;
  macho::Container container;
  std::string error;

  if (!util::readFile(path, data))
    return false;

  if (util::startsWith(util::toString(data), "!<arch>\n"))
    return true;

  if (!macho::isMachO(data) ||
      !macho::parseContainer(data, container, error))
    return false;

  for (const macho::Slice &slice : container.slices) {
    const util::Bytes bytes(data.begin() + slice.offset,
                            data.begin() + slice.offset + slice.size);
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (util::startsWith(util::toString(bytes), "!<arch>\n"))
      continue;

    // MH_EXECUTE, MH_DYLIB and MH_BUNDLE.
    if (!macho::parseImage(bytes, image, error) ||
        (image.fileType != 2 && image.fileType != 6 && image.fileType != 8))
      return false;

    if (image.hasSignature &&
        (!signature::readEmbeddedSignature(bytes, image, embedded, error) ||
         !embedded.isLinkerSigned()))
      return false;
  }

  return true;
}

// The files of a copy that are stripped: a file itself, or the executable
// of a bundle or framework.
std::vector<std::string> getStripCandidates(const std::string &destination) {
  platform::FileInfo info;

  if (!platform::getFileInfo(destination, /*followLinks=*/false, info))
    return {};

  if (info.type == platform::FILE_REGULAR)
    return {destination};

  if (info.type != platform::FILE_DIRECTORY)
    return {};

  std::string name = util::getBaseName(destination);
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos)
    return {};

  name.resize(dot);
  std::vector<std::string> dirs = {destination,
                                   destination + "/Contents/MacOS"};
  std::vector<std::string> versions;

  if (util::listDirectory(destination + "/Versions", versions)) {
    for (const std::string &version : versions)
      dirs.push_back(destination + "/Versions/" + version);
  }

  std::vector<std::string> files;

  // A link, such as Versions/Current, is another name of a file.
  for (const std::string &dir : dirs) {
    platform::FileInfo dirInfo, fileInfo;
    const std::string file = util::joinPath(dir, name);

    if (platform::getFileInfo(dir, /*followLinks=*/false, dirInfo) &&
        dirInfo.type == platform::FILE_DIRECTORY &&
        platform::getFileInfo(file, /*followLinks=*/false, fileInfo) &&
        fileInfo.type == platform::FILE_REGULAR)
      files.push_back(file);
  }

  return files;
}

// Removes the debug symbols of a copy, as -strip-unsigned-binaries does.
bool stripCopy(const std::string &destination, std::string &error) {
  for (const std::string &file : getStripCandidates(destination)) {
    if (!canStrip(file))
      continue;

    platform::Process process;

    if (!platform::startProcess({"xcrun", "strip", "-D", "-S", file},
                                util::getDirName(file), {}, process, error))
      return false;

    platform::waitForAny({&process});

    if (process.exitCode != 0) {
      error = process.output + "unable to strip '" + file + "'";
      return false;
    }
  }

  return true;
}

// builtin-copy [options] <source>... <directory>: copies each source into
// the directory, replacing what is there. -exclude names a pattern of
// names to leave out; -resolve-src-symlinks copies what a source that is a
// symbolic link points to, which can be a link again. With -rename, the last
// argument is the path of the copy. -strip-unsigned-binaries removes the
// debug symbols of the binaries that are not signed.
bool runCopy(const std::vector<std::string> &args, std::string &error) {
  std::vector<std::string> excludes;
  std::vector<std::string> paths;
  bool resolve = false;
  bool rename = false;
  bool strip = false;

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
    } else if (arg == "-strip-unsigned-binaries") {
      strip = true;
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
    std::string source = path;
    std::string target;

    if (resolve && util::readLink(path, target))
      source = target[0] == '/'
                   ? target
                   : util::joinPath(util::getDirName(path), target);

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

    if (plan::isIn(realDestination, realSource) ||
        plan::isIn(realSource, realDestination)) {
      error = "unable to copy '" + path + "' into itself ('" + destination +
              "')";
      return false;
    }

    if (!util::removeTree(destination) ||
        !util::copyTree(source, destination, excludes) ||
        !normalizeModes(destination)) {
      error = "unable to copy '" + path + "' to '" + destination + "'";
      return false;
    }

    if (strip && !stripCopy(destination, error))
      return false;
  }

  return true;
}

// builtin-copyPlist [--convert binary1|xml1] --outdir <directory> -- <source>,
// builtin-copyStrings [--validate] [--outputencoding <encoding>]
// --outfilename <name> --outdir <directory> -- <source>
bool runCopyPlist(const std::vector<std::string> &args, std::string &error) {
  const bool strings = args[0] == "builtin-copyStrings";
  std::string name;
  std::string dir;
  std::string encoding = "UTF-16";
  std::string source;
  bool convert = strings;
  bool validate = false;

  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--validate") {
      validate = true;
    } else if (i + 1 == args.size()) {
      break;
    } else if (args[i] == "--convert") {
      encoding = args[++i] == "binary1" ? "binary" : args[i];
      convert = true;
    } else if (args[i] == "--outfilename") {
      name = args[++i];
    } else if (args[i] == "--outdir") {
      dir = args[++i];
    } else if (args[i] == "--outputencoding") {
      encoding = args[++i];
    } else if (args[i] == "--") {
      source = args[++i];
    }
  }

  util::Bytes data;

  if (source.empty() || dir.empty() || !util::readFile(source, data)) {
    error = "unable to read file '" + source + "'";
    return false;
  }

  const std::string text = util::toString(data);
  std::string converted = text;
  std::string binary;

  bool ok = true;

  // Unlike an empty .strings file, an empty property list is not valid.
  if (strings ? util::startsWith(text, "bplist") : convert && text.empty()) {
    error = "unexpected contents of the file";
    ok = false;
  }

  if (ok && validate)
    ok = convertStrings(text, "binary", binary, error);

  if (ok && convert)
    ok = convertStrings(text, encoding, converted, error);

  if (!ok) {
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

// builtin-process-xcframework --xcframework <path> --platform <platform>
// [--environment <variant>] --library-identifier <id> --target-path <dir>
bool runProcessXCFramework(const std::vector<std::string> &args,
                           std::string &error) {
  std::string dir;
  std::string identifier;
  std::string products;

  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--xcframework")
      dir = args[i + 1];
    else if (args[i] == "--library-identifier")
      identifier = args[i + 1];
    else if (args[i] == "--target-path")
      products = args[i + 1];
  }

  return xcframework::process(dir, identifier, products, error);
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

// Reads UTF-8, or UTF-16 with a byte order mark, as UTF-16 code units.
bool decodeText(const std::string &input, std::vector<unsigned> &units,
                std::string &error) {
  const bool littleEndian = util::startsWith(input, "\xff\xfe");

  if (!littleEndian && !util::startsWith(input, "\xfe\xff")) {
    if (decodeUTF8(util::startsWith(input, "\xef\xbb\xbf") ? input.substr(3)
                                                           : input,
                   units))
      return true;

    error = "the text is neither UTF-8 nor UTF-16 with a byte order mark";
    return false;
  }

  if (input.size() % 2) {
    error = "the UTF-16 text has an odd number of bytes";
    return false;
  }

  for (size_t i = 2; i < input.size(); i += 2) {
    const unsigned first = static_cast<unsigned char>(input[i]);
    const unsigned second = static_cast<unsigned char>(input[i + 1]);
    units.push_back(littleEndian ? second << 8 | first : first << 8 | second);
  }

  return true;
}

std::string encodeUTF8(const std::vector<unsigned> &units) {
  std::string out;

  for (size_t i = 0; i < units.size(); ++i) {
    unsigned code = units[i];

    if (code >= 0xd800 && code < 0xdc00 && i + 1 < units.size() &&
        units[i + 1] >= 0xdc00 && units[i + 1] < 0xe000)
      code = 0x10000 + ((code - 0xd800) << 10) + (units[++i] - 0xdc00);
    else if (code >= 0xd800 && code < 0xe000)
      code = 0xfffd;

    util::appendUTF8(out, code);
  }

  return out;
}

// builtin-concatenate <output> <file>...
bool runConcatenate(const std::vector<std::string> &args, std::string &error) {
  std::string content;

  for (size_t i = 2; i < args.size(); ++i) {
    util::Bytes data;

    if (!util::readFile(args[i], data)) {
      error = "unable to read file '" + args[i] + "'";
      return false;
    }

    content += util::toString(data);
  }

  return writeContent(args[1], content, error);
}

} // unnamed namespace

// builtin-copyProgram <source> <destination>
bool runCopyProgram(const std::vector<std::string> &args, std::string &error) {
  util::Bytes data;

  if (args.size() == 3 && util::readFile(args[1], data) &&
      util::makeDirectories(util::getDirName(args[2])) &&
      util::writeFile(args[2], data) && util::setMode(args[2], 0755))
    return true;

  error = "unable to copy the program to '" +
          (args.size() == 3 ? args[2] : std::string()) + "'";
  return false;
}

bool isBuiltin(const plan::Step &step) {
  return step.command.empty() ||
         util::startsWith(step.command[0], "builtin-") ||
         step.kind == "ProcessProductPackagingDER" ||
         step.kind == "MkDir" || step.kind == "SymLink" || step.kind == "Touch";
}

// builtin-checkProductIdentifier <Info.plist> <identifier>: the product must
// have the identifier that its provisioning profile was chosen for.
bool runCheckIdentifier(const std::vector<std::string> &args,
                        std::string &error) {
  util::Bytes data;
  plist::Value info;

  if (args.size() != 3 || !util::readFile(args[1], data) ||
      !plist::parse(util::toString(data), info)) {
    error = "unable to read the property list of the product";
    return false;
  }

  if (info["CFBundleIdentifier"].string == args[2])
    return true;

  error = "the CFBundleIdentifier of the product is '" +
          info["CFBundleIdentifier"].string + "', not '" + args[2] +
          "', for which the provisioning profile was chosen";
  return false;
}

// builtin-checkEmbeddedProfile <bundle> resign|keep, with the fingerprint of
// the certificate as the content.
bool runCheckEmbeddedProfile(const plan::Step &step, std::string &error) {
  return signing::checkEmbeddedProfile(
      step.command[1], step.command[2] == "resign",
      step.content.substr(0, step.content.find('\n')),
      signing::getProfileTrust(), static_cast<int64_t>(time(nullptr)), error);
}

// builtin-checkProductDevices <product>, with "main <id>" and "watch <id>"
// lines of the destination devices as the content.
bool runCheckProductDevices(const plan::Step &step, std::string &error) {
  std::vector<std::string> main, watch;
  std::istringstream content(step.content);

  for (std::string group, id; content >> group >> id;)
    (group == "watch" ? watch : main).push_back(id);

  return signing::checkProductDevices(
      step.command[1], main, watch, signing::getProfileTrust(),
      static_cast<int64_t>(time(nullptr)), error);
}

// builtin-checkDeepSigning <product>: codesign --deep would give code with a
// profile of its own the identity and entitlements of the product.
bool runCheckDeepSigning(const std::string &product, std::string &error) {
  if (!signing::hasNestedProfile(product))
    return true;

  error = "OTHER_CODE_SIGN_FLAGS has '--deep', which would sign the code in " +
          product + " that has a provisioning profile of its own";
  return false;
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

  if (name == "builtin-copyProgram")
    return runCopyProgram(c, error);

  if (name == "builtin-validateEmbeddedBinary")
    return runValidateEmbeddedBinary(c, error);

  if (name == "builtin-checkProductIdentifier")
    return runCheckIdentifier(c, error);

  if (name == "builtin-checkEmbeddedProfile")
    return runCheckEmbeddedProfile(step, error);

  if (name == "builtin-checkProductDevices")
    return runCheckProductDevices(step, error);

  if (name == "builtin-checkDeepSigning")
    return runCheckDeepSigning(c[1], error);

  if (name == "builtin-concatenate")
    return runConcatenate(c, error);

  if (name == "builtin-process-xcframework")
    return runProcessXCFramework(c, error);

  if (name == "builtin-copyStrings" || name == "builtin-copyPlist")
    return runCopyPlist(c, error);

  if (name == "builtin-xcstringstool")
    return runStringCatalog(c, error);

  if (name == "builtin-actool")
    return runAppIcon(c, table, error);

  if (name == "builtin-mergeInfoPlist")
    return runMergeInfoPlist(c, error);

  if (name == "builtin-infoPlistUtility")
    return processInfoPlist(std::vector<std::string>(c.begin() + 1, c.end()),
                            table, error);

  if (step.kind == "ProcessProductPackagingDER")
    return runDERQuery(step, error);

  if (name == "builtin-productPackagingUtility")
    return runProductPackaging(step, error);

  // Written only if it changed, so that nothing that includes the header is
  // compiled again after a change inside a function.
  if (name == "builtin-swiftHeaderTool") {
    std::string output, content;
    return mergeSwiftHeaders(c, output, content, error) &&
           writeContent(output, content, error);
  }

  error = "unknown builtin command '" + name + "'";
  return false;
}

bool convertStrings(const std::string &input, const std::string &encoding,
                    std::string &output, std::string &error) {
  const bool isBinary = util::startsWith(input, "bplist");
  std::vector<unsigned> units;
  output.clear();
  error.clear();

  if (!isBinary && !decodeText(input, units, error))
    return false;

  // Apple's accepts an empty file and the mark of UTF-16BE alone.
  if (input == "\xff\xfe") {
    error = "no text after the byte order mark";
    return false;
  }

  if (encoding == "binary" || encoding == "xml1") {
    const std::string text = isBinary ? input : encodeUTF8(units);
    plist::Value value;

    if (!plist::parse(text, value) &&
        !plist::parseStrings(text, value, error))
      return false;

    output = encoding == "xml1" ? plist::writeXML(value)
                                : plist::writeBinary(value);
    return true;
  }

  if (isBinary) {
    error = "a binary property list has no text encoding";
    return false;
  }

  if (encoding == "UTF-8") {
    output = encodeUTF8(units);
    return true;
  }

  if (encoding != "UTF-16" && encoding != "UTF-16LE" &&
      encoding != "UTF-16BE") {
    error = "unsupported output encoding '" + encoding + "'";
    return false;
  }

  const bool bigEndian = encoding == "UTF-16BE";

  // The byte order of the Mac, with the mark in front.
  if (encoding == "UTF-16" && !units.empty())
    output = "\xff\xfe";

  for (unsigned unit : units) {
    const char low = static_cast<char>(unit & 0xff);
    const char high = static_cast<char>(unit >> 8);
    output += bigEndian ? high : low;
    output += bigEndian ? low : high;
  }

  return true;
}

} // namespace exec
