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

#include "xcframework/xcframework.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "common/base/platform/tree.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace xcframework {
namespace {

// A name of a file or directory inside the XCFramework: not absolute and
// without "." and "..".
bool isRelative(const std::string &path) {
  if (path.empty() || path[0] == '/')
    return false;

  for (const std::string &part : splitPath(path)) {
    if (part == "." || part == "..")
      return false;
  }

  return true;
}

// The platform as Xcode names it in messages.
std::string getName(const std::string &platform, const std::string &variant) {
  std::string name = platform == "macos"     ? "macOS"
                     : platform == "ios"     ? "iOS"
                     : platform == "tvos"    ? "tvOS"
                     : platform == "watchos" ? "watchOS"
                     : platform == "xros"    ? "visionOS"
                                             : platform;

  if (variant == "simulator")
    name += " Simulator";
  else if (variant == "maccatalyst")
    name = "Mac Catalyst";

  return name;
}

bool readLibrary(const plist::Value &value, Library &library) {
  library.identifier = value["LibraryIdentifier"].string;
  library.libraryPath = value["LibraryPath"].string;
  library.binaryPath = value["BinaryPath"].string;
  library.headersPath = value["HeadersPath"].string;
  library.debugSymbolsPath = value["DebugSymbolsPath"].string;
  library.platform = value["SupportedPlatform"].string;
  library.variant = value["SupportedPlatformVariant"].string;

  for (const plist::Value &arch : value["SupportedArchitectures"].values)
    library.archs.push_back(arch.string);

  // Without BinaryPath (XCFrameworks of old Xcode versions), the linker
  // finds the binary of a framework by its name.
  if (library.binaryPath.empty()) {
    library.binaryPath = library.libraryPath;

    if (util::endsWith(library.libraryPath, ".framework")) {
      const std::string name = library.libraryPath.substr(
          0, library.libraryPath.size() - std::string(".framework").size());
      library.binaryPath += "/" + util::getBaseName(name);
    }
  }

  return isRelative(library.identifier) && isRelative(library.libraryPath) &&
         isRelative(library.binaryPath) &&
         (library.headersPath.empty() || isRelative(library.headersPath)) &&
         (library.debugSymbolsPath.empty() ||
          isRelative(library.debugSymbolsPath)) &&
         !library.platform.empty();
}

// Adds what is below from, or from itself if it is not a directory, to
// files, with the same names below to. Links are files of their own.
bool addFiles(const std::string &from, const std::string &to,
              std::vector<File> &files, std::string &error) {
  if (!util::isDirectory(from) || util::isSymlink(from)) {
    if (!util::pathExists(from)) {
      error = "the XCFramework has no file '" + from + "'";
      return false;
    }

    files.push_back({from, to});
    return true;
  }

  struct Visitor : platform::TreeVisitor {
    Visitor(const std::string &f, const std::string &t, std::vector<File> &out)
        : from(f), to(t), files(out) {}

    Action entry(const platform::TreeEntry &entry) override {
      if (entry.type != platform::FILE_DIRECTORY)
        files.push_back(
            {util::joinPath(from, entry.path), util::joinPath(to, entry.path)});

      return CONTINUE;
    }

    const std::string &from;
    const std::string &to;
    std::vector<File> &files;
  } visitor(from, to, files);

  return platform::walkTree(from, visitor, error);
}

// Nothing below the directory of the products may be written through a link,
// which can lead anywhere. The directory itself can be one.
bool checkParents(const std::string &products, const std::string &path,
                  std::string &error) {
  for (std::string dir = util::getDirName(path);
       dir.size() > products.size(); dir = util::getDirName(dir)) {
    if (util::isSymlink(dir)) {
      error = "'" + dir + "' is a link, so '" + path + "' is not written";
      return false;
    }
  }

  return true;
}

} // unnamed namespace

std::vector<std::string> splitPath(const std::string &path) {
  std::vector<std::string> parts;
  size_t start = 0;

  for (size_t end = path.find('/'); end != std::string::npos;
       end = path.find('/', start)) {
    parts.push_back(path.substr(start, end - start));
    start = end + 1;
  }

  parts.push_back(path.substr(start));
  return parts;
}

bool read(const std::string &dir, XCFramework &framework, std::string &error) {
  framework = XCFramework();
  const std::string path = util::joinPath(dir, "Info.plist");
  util::Bytes data;
  plist::Value value;

  if (!util::readRegularFile(path, data)) {
    error = "unable to read the Info.plist of the XCFramework '" + dir + "'";
    return false;
  }

  if (!plist::parse(util::toString(data), value) || !value.isDict() ||
      value["CFBundlePackageType"].string != "XFWK" ||
      !value["AvailableLibraries"].isArray()) {
    error = "the Info.plist of '" + dir + "' is not that of an XCFramework";
    return false;
  }

  for (const plist::Value &item : value["AvailableLibraries"].values) {
    Library library;

    if (!readLibrary(item, library)) {
      error = "the Info.plist of '" + dir + "' has a damaged library";
      return false;
    }

    framework.libraries.push_back(library);
  }

  return true;
}

bool getPlatform(const std::string &platformName,
                 const std::string &tripleSuffix, std::string &platform,
                 std::string &variant) {
  static const struct {
    const char *name;
    const char *platform;
    const char *variant;
  } Platforms[] = {
      {"macosx", "macos", ""},
      {"iphoneos", "ios", ""},
      {"iphonesimulator", "ios", "simulator"},
      {"appletvos", "tvos", ""},
      {"appletvsimulator", "tvos", "simulator"},
      {"watchos", "watchos", ""},
      {"watchsimulator", "watchos", "simulator"},
      {"xros", "xros", ""},
      {"xrsimulator", "xros", "simulator"},
      {"driverkit", "driverkit", ""},
  };

  for (const auto &entry : Platforms) {
    if (platformName == entry.name) {
      platform = entry.platform;
      variant = entry.variant;

      if (tripleSuffix == "-macabi") {
        platform = "ios";
        variant = "maccatalyst";
      }

      return true;
    }
  }

  return false;
}

bool select(const XCFramework &framework, const std::string &name,
            const std::string &platform, const std::string &variant,
            Library &library, std::string &error) {
  // An XCFramework has one library for each platform and variant.
  for (const Library &each : framework.libraries) {
    if (each.platform != platform || each.variant != variant)
      continue;

    library = each;
    return true;
  }

  error = "While building for " + getName(platform, variant) +
          ", no library for this platform was found in '" + name + "'.";
  return false;
}

// The Swift modules that lie next to a library, as -create-xcframework puts
// them there. A framework has them inside.
bool getSwiftModules(const std::string &source, const Library &library,
                     std::vector<std::string> &modules, std::string &error) {
  std::vector<std::string> names;

  if (util::endsWith(library.libraryPath, ".framework"))
    return true;

  if (!listOptionalDirectory(source, names, error))
    return false;

  std::sort(names.begin(), names.end());

  for (const std::string &name : names) {
    if (util::endsWith(name, ".swiftmodule") &&
        util::isDirectory(util::joinPath(source, name)))
      modules.push_back(name);
  }

  return true;
}

bool listOptionalDirectory(const std::string &dir,
                           std::vector<std::string> &names,
                           std::string &error) {
  names.clear();

  if (util::listDirectory(dir, names) || errno == ENOENT || errno == ENOTDIR)
    return true;

  error = "unable to list '" + dir + "': " + std::strerror(errno);
  return false;
}

bool getFiles(const std::string &dir, const Library &library,
              const std::string &products, std::vector<File> &files,
              std::string &error) {
  const std::string source = util::joinPath(dir, library.identifier);
  files.clear();

  if (!addFiles(util::joinPath(source, library.libraryPath),
                util::joinPath(products, library.libraryPath), files, error))
    return false;

  // These are merged into directories that others use, too. A link in their
  // place would replace such a directory, so what it leads to is copied.
  const auto add = [&](const std::string &from, const std::string &to) {
    const bool link = util::isSymlink(from) && util::isDirectory(from);
    return addFiles(link ? util::getRealPath(from) : from, to, files, error);
  };

  std::vector<std::string> modules;

  if (!getSwiftModules(source, library, modules, error))
    return false;

  for (const std::string &module : modules) {
    if (!add(util::joinPath(source, module), util::joinPath(products, module)))
      return false;
  }

  if (!library.headersPath.empty() &&
      !add(util::joinPath(source, library.headersPath),
           util::joinPath(products, "include")))
    return false;

  if (library.debugSymbolsPath.empty())
    return true;

  return add(util::joinPath(source, library.debugSymbolsPath), products);
}

bool process(const std::string &dir, const std::string &identifier,
             const std::string &products, std::string &error) {
  XCFramework framework;

  if (!read(dir, framework, error))
    return false;

  for (const Library &library : framework.libraries) {
    if (library.identifier != identifier)
      continue;

    std::vector<File> files;

    if (!getFiles(dir, library, products, files, error))
      return false;

    // A framework of an earlier build may have files that are gone now.
    const std::string product = util::joinPath(products, library.libraryPath);

    if (!util::removeTree(product)) {
      error = "unable to remove '" + product + "'";
      return false;
    }

    // Other targets share the directories of the Swift modules. The build
    // removes the files that are gone from them.
    for (const File &file : files) {
      if (!checkParents(products, file.to, error))
        return false;

      // Never a directory: it can hold the files of others.
      if (!platform::removeFile(file.to) && errno != ENOENT) {
        error = "unable to remove '" + file.to + "'";
        return false;
      }

      if (!util::makeDirectories(util::getDirName(file.to)) ||
          !util::copyTree(file.from, file.to, std::vector<std::string>())) {
        error = "unable to copy '" + file.from + "' to '" + file.to + "'";
        return false;
      }
    }

    return true;
  }

  error = "'" + dir + "' has no library '" + identifier + "'";
  return false;
}

} // namespace xcframework
