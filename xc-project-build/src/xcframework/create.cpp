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

#include "xcframework/create.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "common/base/macho/archive.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "xcframework/xcframework.h"

namespace xcframework {
namespace {

constexpr int Failed = 70;

const char *const Help =
    "OVERVIEW: Utility for packaging multiple build configurations of a "
    "given library or framework into a single xcframework.\n"
    "\n"
    "USAGE:\n"
    "xcodebuild -create-xcframework -framework <path> [-framework <path>...] "
    "-output <path>\n"
    "xcodebuild -create-xcframework -library <path> [-headers <path>] "
    "[-library <path> [-headers <path>]...] -output <path>\n"
    "\n"
    "OPTIONS:\n"
    "-framework <path>               Adds a framework from the given "
    "<path>.\n"
    "-library <path>                 Adds a static or dynamic library from "
    "the given <path>.\n"
    "-headers <path>                 Adds the headers from the given <path>. "
    "Only applicable with -library.\n"
    "-debug-symbols <path>           Adds the debug symbols (dSYMs) from the "
    "given <path>. Can be applied multiple times. Must be used with "
    "-framework or -library.\n"
    "-output <path>                  The <path> to write the xcframework "
    "to.\n"
    "-allow-internal-distribution    Specifies that the created xcframework "
    "contains information not suitable for public distribution.\n"
    "-help                           Show this help content.\n";

struct Input {
  bool isFramework = false;
  std::string path; // absolute
  std::string headers;
  std::vector<std::string> debugSymbols; // as given
};

struct Request {
  std::vector<Input> inputs;
  std::string output;
  bool help = false;
  // Keeps the binary Swift modules, which only one compiler version reads.
  bool allowInternalDistribution = false;
};

// What the binary of an input is built for.
struct Binary {
  uint32_t platform = 0;
  bool dynamic = false;
  std::vector<std::string> archs;
};

// An input with what goes into the XCFramework.
struct Entry {
  Input input;
  Library library;
  std::string source; // the framework directory or the library file
  // The Swift modules that lie next to a library, by name.
  std::vector<std::string> modules;
};

// The path without the slashes at the end.
std::string trimSlashes(std::string path) {
  while (path.size() > 1 && path.back() == '/')
    path.pop_back();

  return path;
}

bool parse(const std::vector<std::string> &args, Request &request,
           std::string &error) {
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];
    const bool takesValue = arg == "-framework" || arg == "-library" ||
                            arg == "-headers" || arg == "-debug-symbols" ||
                            arg == "-output";

    if (arg == "-create-xcframework")
      continue;

    if (arg == "-allow-internal-distribution") {
      request.allowInternalDistribution = true;
      continue;
    }

    if (arg == "-help") {
      request.help = true;
      return true;
    }

    if (arg == "-archive") {
      error = "the option '-archive' is not supported.";
      return false;
    }

    if (!takesValue) {
      error = "invalid argument '" + arg + "'.";
      return false;
    }

    if (++i == args.size()) {
      error = "expected parameter to argument.";
      return false;
    }

    const std::string &value = args[i];

    if (arg == "-framework" || arg == "-library") {
      Input input;
      input.isFramework = arg == "-framework";
      input.path = platform::getAbsolutePath(trimSlashes(value));
      request.inputs.push_back(input);
    } else if (arg == "-headers") {
      if (request.inputs.empty() || request.inputs.back().isFramework) {
        error = "headers are only allowed with the use of '-library'.";
        return false;
      }

      request.inputs.back().headers =
          platform::getAbsolutePath(trimSlashes(value));
    } else if (arg == "-debug-symbols") {
      if (request.inputs.empty()) {
        error = "debug symbols can only be specified using '-framework' or "
                "'-library'.";
        return false;
      }

      request.inputs.back().debugSymbols.push_back(trimSlashes(value));
    } else {
      if (!request.output.empty()) {
        error = "only a single output location may be specified.";
        return false;
      }

      request.output = value;
    }
  }

  return true;
}

bool checkRequest(const Request &request, std::string &error) {
  if (request.output.empty()) {
    error = "no output was specified.";
    return false;
  }

  if (request.inputs.empty()) {
    error = "at least one framework or library must be specified.";
    return false;
  }

  if (!util::endsWith(request.output, ".xcframework")) {
    error = "the output path must end with the extension 'xcframework'.";
    return false;
  }

  for (const Input &input : request.inputs) {
    if (input.isFramework != request.inputs[0].isFramework) {
      error = "an xcframework cannot contain both frameworks and libraries.";
      return false;
    }
  }

  return true;
}

// The platform of a binary for one architecture: the first build version.
// An old iOS, tvOS or watchOS object for an Intel CPU is for a simulator.
uint32_t getPlatformOf(const macho::Image &image) {
  const uint32_t platform = image.getPlatform();
  const bool intel = image.cpuType == macho::CPUTypeX86 ||
                     image.cpuType == macho::CPUTypeX8664;

  if (intel) {
    if (platform == macho::PlatformIOS)
      return macho::PlatformIOSSimulator;
    if (platform == macho::PlatformTVOS)
      return macho::PlatformTVOSSimulator;
    if (platform == macho::PlatformWatchOS)
      return macho::PlatformWatchOSSimulator;
  }

  return platform;
}

// Reads a thin Mach-O file or a static library of one architecture.
bool readSlice(const uint8_t *data, size_t size, const std::string &path,
               Binary &binary, std::string &error) {
  std::vector<macho::Image> images;
  const std::string notMachO =
      "unable to create a Mach-O from the binary at '" + path + "'";
  macho::Image image;
  std::string ignored;

  if (macho::isArchive(data, size)) {
    std::vector<macho::ArchiveMember> members;

    if (!macho::parseArchive(data, size, members, ignored)) {
      error = notMachO;
      return false;
    }

    for (const macho::ArchiveMember &member : members) {
      if (macho::parseImage(data + member.offset, member.size, image, ignored))
        images.push_back(image);
    }
  } else if (macho::parseImage(data, size, image, ignored)) {
    images.push_back(image);
    binary.dynamic = image.fileType == macho::FileTypeDylib;
  }

  if (images.empty()) {
    error = notMachO;
    return false;
  }

  binary.archs.push_back(
      macho::getArchName(images[0].cpuType, images[0].cpuSubtype));

  for (const macho::Image &each : images) {
    const uint32_t platform = getPlatformOf(each);

    if (!platform)
      continue;

    if (binary.platform && binary.platform != platform) {
      error =
          "binaries with multiple platforms are not supported '" + path + "'";
      return false;
    }

    binary.platform = platform;
  }

  return true;
}

bool readBinary(const std::string &path, Binary &binary, std::string &error) {
  util::Bytes data;

  if (!util::readRegularFile(path, data)) {
    error = "unable to read the file at '" + path + "'";
    return false;
  }

  if (data.size() < 8 || (util::readBE32(data.data()) != macho::MagicFat &&
                          util::readBE32(data.data()) != macho::MagicFat64))
    return readSlice(data.data(), data.size(), path, binary, error);

  macho::Container container;

  if (!macho::parseContainer(data, container, error)) {
    error = "unable to create a Mach-O from the binary at '" + path + "'";
    return false;
  }

  for (const macho::Slice &slice : container.slices) {
    if (!readSlice(data.data() + slice.offset, static_cast<size_t>(slice.size),
                   path, binary, error))
      return false;
  }

  return true;
}

bool getNames(uint32_t platform, std::string &name, std::string &variant) {
  static const struct {
    uint32_t platform;
    const char *name;
    const char *variant;
  } Platforms[] = {
      {macho::PlatformMacOS, "macos", ""},
      {macho::PlatformIOS, "ios", ""},
      {macho::PlatformIOSSimulator, "ios", "simulator"},
      {macho::PlatformMacCatalyst, "ios", "maccatalyst"},
      {macho::PlatformTVOS, "tvos", ""},
      {macho::PlatformTVOSSimulator, "tvos", "simulator"},
      {macho::PlatformWatchOS, "watchos", ""},
      {macho::PlatformWatchOSSimulator, "watchos", "simulator"},
      {macho::PlatformDriverKit, "driverkit", ""},
      {macho::PlatformVisionOS, "xros", ""},
      {macho::PlatformVisionOSSimulator, "xros", "simulator"},
  };

  for (const auto &entry : Platforms) {
    if (entry.platform == platform) {
      name = entry.name;
      variant = entry.variant;
      return true;
    }
  }

  return false;
}

// The path with the links below root followed, relative to root: the binary
// of a framework with versions is named through them.
std::string resolveIn(const std::string &root, const std::string &relative) {
  std::vector<std::string> parts = splitPath(relative);
  std::string out;
  int links = 0;

  for (size_t i = 0; i < parts.size(); ++i) {
    const std::string path =
        out.empty() ? parts[i] : util::joinPath(out, parts[i]);
    std::string target;

    if (links < 16 && util::readLink(util::joinPath(root, path), target)) {
      // The target takes the place of the link.
      const std::vector<std::string> followed = splitPath(target);
      parts.insert(parts.begin() + static_cast<ptrdiff_t>(i) + 1,
                   followed.begin(), followed.end());
      ++links;
    } else {
      out = path;
    }
  }

  return out;
}

// The name of the executable of a framework.
std::string getExecutableName(const std::string &framework) {
  std::string name = util::getBaseName(framework);
  const size_t dot = name.rfind('.');

  if (dot != std::string::npos)
    name.resize(dot);

  for (const char *path :
       {"Versions/Current/Resources/Info.plist", "Info.plist"}) {
    util::Bytes data;
    plist::Value value;

    if (util::readRegularFile(util::joinPath(framework, path), data) &&
        plist::parse(util::toString(data), value) &&
        value["CFBundleExecutable"].isString())
      return value["CFBundleExecutable"].string;
  }

  return name;
}

// The entries of a directory that end with 'suffix'. None for a directory
// that does not exist.
bool getEntries(const std::string &dir, const std::string &suffix,
                std::vector<std::string> &matching, std::string &error) {
  std::vector<std::string> names;
  matching.clear();

  if (!listOptionalDirectory(dir, names, error))
    return false;

  for (const std::string &name : names) {
    if (util::endsWith(name, suffix))
      matching.push_back(name);
  }

  std::sort(matching.begin(), matching.end());
  return true;
}

// Whether the path below root stays below it through its links, also in a
// copy of root: none of them is absolute or goes above root.
bool staysInside(const std::string &root, const std::string &relative) {
  std::vector<std::string> parts = splitPath(relative);
  std::vector<std::string> done;
  int links = 0;

  for (size_t i = 0; i < parts.size(); ++i) {
    if (parts[i] == "..") {
      if (done.empty())
        return false;

      done.pop_back();
      continue;
    }

    if (parts[i].empty() || parts[i] == ".")
      continue;

    std::string path = root;

    for (const std::string &part : done)
      path = util::joinPath(path, part);

    std::string target;

    if (!util::readLink(util::joinPath(path, parts[i]), target)) {
      done.push_back(parts[i]);
      continue;
    }

    if (++links > 16 || target.empty() || target[0] == '/')
      return false;

    const std::vector<std::string> followed = splitPath(target);
    parts.insert(parts.begin() + static_cast<ptrdiff_t>(i) + 1,
                 followed.begin(), followed.end());
  }

  return true;
}

// The binary modules are removed from the copy of a framework. A link that
// leads out of it names other files from the copy than from the original,
// which would be removed, so it is refused also without such files here.
bool checkModuleLinks(const std::string &framework, std::string &error) {
  const std::string modules = util::joinPath(framework, "Modules");
  const auto isInside = [&](const std::string &relative) {
    if (staysInside(framework, relative))
      return true;

    error = "'" + util::joinPath(framework, relative) +
            "' is a link out of its framework.";
    return false;
  };
  std::vector<std::string> names;

  if (!isInside("Modules") ||
      !getEntries(modules, ".swiftmodule", names, error))
    return false;

  for (const std::string &name : names) {
    if (!isInside("Modules/" + name))
      return false;
  }

  return true;
}

// Without its interfaces, another compiler version cannot import the module
// of a framework.
bool checkSwiftModules(const std::string &framework, std::string &error) {
  const std::string modules = util::joinPath(framework, "Modules");

  std::vector<std::string> names, interfaces;

  if (!getEntries(modules, ".swiftmodule", names, error))
    return false;

  for (const std::string &name : names) {
    const std::string module = util::joinPath(modules, name);

    if (!util::isDirectory(module))
      continue;

    if (!getEntries(module, ".swiftinterface", interfaces, error))
      return false;

    if (interfaces.empty()) {
      error = "No 'swiftinterface' files found within '" + module + "'.";
      return false;
    }
  }

  return true;
}

// The module of the library <name>.a, lib<name>.a or .dylib: the directory
// <name>.swiftmodule next to it, as Xcode writes it.
std::string getLibraryModule(const std::string &library) {
  std::string name = util::getBaseName(library);
  name.resize(name.rfind('.'));

  if (util::startsWith(name, "lib"))
    name.erase(0, 3);

  name += ".swiftmodule";
  return util::isDirectory(util::joinPath(util::getDirName(library), name))
             ? name
             : std::string();
}

bool analyze(const Input &input, bool allowInternalDistribution, Entry &entry,
             std::string &error) {
  entry.input = input;
  entry.source = input.path;
  Library &library = entry.library;
  library.libraryPath = util::getBaseName(input.path);

  if (!util::pathExists(input.path)) {
    error = std::string("the path does not point to a valid ") +
            (input.isFramework ? "framework: " : "library: ") + input.path;
    return false;
  }

  if (!input.headers.empty() && !util::isDirectory(input.headers)) {
    error =
        "the path does not point to a valid headers location: " + input.headers;
    return false;
  }

  // Apple's takes no relative path here.
  for (const std::string &symbols : input.debugSymbols) {
    if (symbols.empty() || symbols[0] != '/' || !util::isDirectory(symbols) ||
        !util::endsWith(symbols, ".dSYM")) {
      error =
          "the path does not point to a valid debug symbols file: " + symbols;
      return false;
    }
  }

  std::string binaryPath = input.path;

  if (input.isFramework && !allowInternalDistribution &&
      (!checkSwiftModules(input.path, error) ||
       !checkModuleLinks(input.path, error)))
    return false;

  if (input.isFramework) {
    const std::string name = getExecutableName(input.path);
    binaryPath = util::joinPath(input.path, name);
    library.binaryPath =
        library.libraryPath + "/" + resolveIn(input.path, name);
  } else {
    library.binaryPath = library.libraryPath;
  }

  Binary binary;

  if (!readBinary(binaryPath, binary, error))
    return false;

  if (!getNames(binary.platform, library.platform, library.variant)) {
    error = "unable to determine the platform of the binary at '" + binaryPath +
            "'";
    return false;
  }

  library.archs = binary.archs;
  std::sort(library.archs.begin(), library.archs.end());
  library.identifier = library.platform + "-";

  for (size_t i = 0; i < library.archs.size(); ++i)
    library.identifier += (i ? "_" : "") + library.archs[i];

  if (!library.variant.empty())
    library.identifier += "-" + library.variant;

  if (!input.isFramework) {
    const std::string name = library.libraryPath;

    if (!util::endsWith(name, ".a") && !util::endsWith(name, ".dylib")) {
      const size_t dot = name.rfind('.');
      error =
          "Unknown library type with extension '" +
          (dot == std::string::npos ? std::string() : name.substr(dot + 1)) +
          "' in library '" + library.identifier + "'.";
      return false;
    }

    const std::string module = getLibraryModule(input.path);

    if (!module.empty())
      entry.modules.push_back(module);
  }

  if (!input.headers.empty())
    library.headersPath = "Headers";

  if (!input.debugSymbols.empty())
    library.debugSymbolsPath = "dSYMs";

  return true;
}

plist::Value toPlist(const std::vector<Entry> &entries) {
  plist::Value libraries = plist::makeArray();

  for (const Entry &entry : entries) {
    const Library &library = entry.library;
    plist::Value archs = plist::makeArray();

    for (const std::string &arch : library.archs)
      archs.append(plist::makeString(arch));

    plist::Value item = plist::makeDict();
    item.set("BinaryPath", plist::makeString(library.binaryPath));

    if (!library.debugSymbolsPath.empty())
      item.set("DebugSymbolsPath", plist::makeString(library.debugSymbolsPath));

    if (!library.headersPath.empty())
      item.set("HeadersPath", plist::makeString(library.headersPath));

    item.set("LibraryIdentifier", plist::makeString(library.identifier));
    item.set("LibraryPath", plist::makeString(library.libraryPath));
    item.set("SupportedArchitectures", archs);
    item.set("SupportedPlatform", plist::makeString(library.platform));

    if (!library.variant.empty())
      item.set("SupportedPlatformVariant", plist::makeString(library.variant));

    libraries.append(item);
  }

  plist::Value root = plist::makeDict();
  root.set("AvailableLibraries", libraries);
  root.set("CFBundlePackageType", plist::makeString("XFWK"));
  root.set("XCFrameworkFormatVersion", plist::makeString("1.0"));
  return root;
}

// What is copied into the XCFramework: the source and its destination
// below the output.
struct Copy {
  std::string from;
  std::string to;
};

std::vector<Copy> getCopies(const Entry &entry) {
  const std::string dir = entry.library.identifier + "/";
  // A framework or module that is a link is copied itself: its binary modules
  // are removed from the copy.
  const auto follow = [](const std::string &path) {
    return util::isSymlink(path) ? util::getRealPath(path) : path;
  };
  std::vector<Copy> copies = {
      {entry.input.isFramework ? follow(entry.source) : entry.source,
       dir + entry.library.libraryPath}};

  if (!entry.input.headers.empty())
    copies.push_back({entry.input.headers, dir + "Headers"});

  for (const std::string &module : entry.modules)
    copies.push_back(
        {follow(util::joinPath(util::getDirName(entry.source), module)),
         dir + module});

  for (const std::string &symbols : entry.input.debugSymbols)
    copies.push_back({symbols, dir + "dSYMs/" + util::getBaseName(symbols)});

  return copies;
}

// Removes the binary modules of the copy of an entry.
bool removeBinaryModules(const Entry &entry, const std::string &output,
                         std::string &error) {
  const std::string dir = util::joinPath(output, entry.library.identifier);
  std::vector<std::string> modules;

  for (const std::string &module : entry.modules)
    modules.push_back(util::joinPath(dir, module));

  if (entry.input.isFramework) {
    const std::string parent = util::joinPath(
        util::joinPath(dir, entry.library.libraryPath), "Modules");

    std::vector<std::string> names;

    if (!getEntries(parent, ".swiftmodule", names, error))
      return false;

    for (const std::string &name : names)
      modules.push_back(util::joinPath(parent, name));
  }

  for (const std::string &module : modules) {
    std::vector<std::string> binaries;

    if (!getEntries(module, ".swiftmodule", binaries, error))
      return false;

    for (const std::string &name : binaries) {
      const std::string path = util::joinPath(module, name);

      if (!platform::removeFile(path)) {
        error = "unable to remove '" + path + "'";
        return false;
      }
    }
  }

  return true;
}

bool write(const Request &request, const std::vector<Entry> &entries,
           std::string &error) {
  const std::string output = platform::getAbsolutePath(request.output);
  std::vector<Copy> copies;

  for (const Entry &entry : entries) {
    for (const Copy &copy : getCopies(entry)) {
      const std::string to = util::joinPath(output, copy.to);
      bool taken = util::pathExists(to) || util::isSymlink(to);

      for (const Copy &other : copies)
        taken |= other.to == to;

      if (taken) {
        error = "\xe2\x80\x9c" + util::getBaseName(copy.from) +
                "\xe2\x80\x9d couldn\xe2\x80\x99t be copied to \xe2\x80\x9c" +
                util::getBaseName(util::getDirName(to)) +
                "\xe2\x80\x9d because an item with the same name already "
                "exists.";
        return false;
      }

      copies.push_back({copy.from, to});
    }
  }

  const bool existed = util::pathExists(output);
  bool done = util::makeDirectories(output);

  for (const Copy &copy : copies) {
    done = done && util::makeDirectories(util::getDirName(copy.to)) &&
           util::copyTree(copy.from, copy.to, std::vector<std::string>());
  }

  if (!request.allowInternalDistribution) {
    for (const Entry &entry : entries)
      done = done && removeBinaryModules(entry, output, error);
  }

  done =
      done && util::writeFile(util::joinPath(output, "Info.plist"),
                              util::toBytes(plist::writeXML(toPlist(entries))));

  if (!done) {
    if (!existed)
      util::removeTree(output);

    const std::string reason = error.empty() ? error : ": " + error;
    error = "unable to write the xcframework to '" + output + "'" + reason;
  }

  return done;
}

// Apple's messages that do not start with "error: ".
bool hasPrefix(const std::string &error) {
  return !util::startsWith(error, "\xe2\x80\x9c") &&
         !util::startsWith(error, "Both ") &&
         !util::startsWith(error, "An XCFramework") &&
         !util::startsWith(error, "No 'swiftinterface'") &&
         !util::startsWith(error, "Unknown library type");
}

bool create(const Request &request, std::string &error) {
  if (!checkRequest(request, error))
    return false;

  std::vector<Entry> entries;

  for (const Input &input : request.inputs) {
    Entry entry;

    if (!analyze(input, request.allowInternalDistribution, entry, error))
      return false;

    bool duplicate = false;

    for (const Entry &other : entries) {
      if (other.library.platform != entry.library.platform ||
          other.library.variant != entry.library.variant)
        continue;

      // The same input twice counts once.
      if (other.input.path == input.path) {
        duplicate = true;
        break;
      }

      error = "Both '" + entry.library.identifier + "' and '" +
              other.library.identifier +
              "' represent two equivalent library definitions.";
      return false;
    }

    if (duplicate)
      continue;

    entries.push_back(entry);
  }

  // Apple's compares the types of libraries, not those of frameworks.
  if (!request.inputs[0].isFramework) {
    for (const Entry &entry : entries) {
      const bool dynamic = util::endsWith(entry.library.libraryPath, ".dylib");

      if (dynamic != util::endsWith(entries[0].library.libraryPath, ".dylib")) {
        error = "An XCFramework cannot be composed of different library "
                "types: 'dynamic library' and 'static library'.";
        return false;
      }
    }
  }

  return write(request, entries, error);
}

} // unnamed namespace

int runCreate(const std::vector<std::string> &args) {
  Request request;
  std::string error;

  if (parse(args, request, error)) {
    if (request.help) {
      std::cout << Help;
      return 0;
    }

    if (create(request, error)) {
      std::cout << "xcframework successfully written out to: "
                << platform::getAbsolutePath(request.output) << std::endl;
      return 0;
    }
  }

  std::cerr << (hasPrefix(error) ? "error: " : "") << error << std::endl;
  return Failed;
}

} // namespace xcframework
