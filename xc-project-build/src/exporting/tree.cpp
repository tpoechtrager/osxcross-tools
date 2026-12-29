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

#include "exporting/tree.h"

#include <set>

#include "common/base/macho/file.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/bundle/bundle.h"

namespace exporting {

namespace {

bool getType(const std::string &path, platform::FileType &type) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info))
    return false;

  type = info.type;
  return true;
}

// Appends the parts of a path, without "." and empty ones, in reverse order,
// so that the first one is at the back.
void pushParts(const std::string &path, std::vector<std::string> &parts) {
  std::vector<std::string> split;

  for (size_t start = 0; start < path.size();) {
    size_t end = path.find('/', start);
    end = end == std::string::npos ? path.size() : end;
    const std::string part = path.substr(start, end - start);

    if (!part.empty() && part != ".")
      split.push_back(part);

    start = end + 1;
  }

  parts.insert(parts.end(), split.rbegin(), split.rend());
}

// Whether the link at 'below' leads to a place in the app, following the
// links on the way as the system would. A target that does not exist is
// accepted only if nothing after its first missing part leads upwards, as
// its place is not known then.
bool staysInside(const std::string &root, const std::string &below) {
  std::vector<std::string> todo;
  std::vector<std::string> done;
  int links = 0;
  bool missing = false;
  pushParts(below, todo);

  while (!todo.empty()) {
    const std::string part = todo.back();
    todo.pop_back();

    if (part == "..") {
      if (missing || done.empty())
        return false;

      done.pop_back();
      continue;
    }

    done.push_back(part);

    if (missing)
      continue;

    std::string path = root;

    for (const std::string &name : done)
      path += "/" + name;

    platform::FileType type;

    if (!getType(path, type)) {
      missing = true;
    } else if (type == platform::FILE_SYMLINK) {
      std::string target;

      if (++links > 40 || !util::readLink(path, target) || target.empty() ||
          target[0] == '/')
        return false;

      done.pop_back();
      pushParts(target, todo);
    }
  }

  return true;
}

// Checks what copyApp() may copy.
bool checkEntries(const std::string &root, const std::string &relative,
                  std::string &error) {
  const std::string dir =
      relative.empty() ? root : util::joinPath(root, relative);
  std::vector<std::string> names;

  if (!util::listDirectory(dir, names)) {
    error = "unable to read the directory " + dir;
    return false;
  }

  for (const std::string &name : names) {
    const std::string below =
        relative.empty() ? name : util::joinPath(relative, name);
    const std::string path = util::joinPath(root, below);
    platform::FileType type;

    if (!getType(path, type)) {
      error = "unable to read " + path;
      return false;
    }

    if (type == platform::FILE_DIRECTORY) {
      if (!checkEntries(root, below, error))
        return false;
    } else if (type == platform::FILE_SYMLINK) {
      if (!staysInside(root, below)) {
        error = path + ": the link leads out of the app";
        return false;
      }
    } else if (type != platform::FILE_REGULAR) {
      error = path + ": not a file, directory or symbolic link";
      return false;
    }
  }

  return true;
}

// Only the start is read, as resources can be large.
bool readIsMachO(const std::string &path, bool &result, std::string &error) {
  util::Bytes data;

  if (!util::readRegularFileStart(path, data, 4096, /*followLinks=*/true)) {
    error = path + ": unable to read it";
    return false;
  }

  result = macho::isMachO(data);
  return true;
}

// The executable that a bundle names must be a plain name, and the file in the
// bundle: whoever opens the bundle reads it, also codesign.
bool checkExecutableNames(const std::string &dir, std::string &error) {
  std::vector<std::string> contents = {dir, util::joinPath(dir, "Contents")};
  std::vector<std::string> versions;

  if (util::listDirectory(util::joinPath(dir, "Versions"), versions)) {
    for (const std::string &version : versions)
      contents.push_back(util::joinPath(dir, "Versions/" + version));
  }

  const std::string root = util::getRealPath(dir) + "/";

  for (const std::string &content : contents) {
    for (const char *file : {"Info.plist", "Resources/Info.plist"}) {
      const std::string path = util::joinPath(content, file);
      util::Bytes data;
      plist::Value info;

      if (!util::isRegularFile(path))
        continue;

      if (!util::readRegularFile(path, data, 16 * 1024 * 1024,
                                 /*followLinks=*/true)) {
        error = path + ": unable to read it";
        return false;
      }

      if (!plist::parse(util::toString(data), info))
        continue;

      const std::string name = info["CFBundleExecutable"].string;

      if (name.empty())
        continue;

      if (name == "." || name == ".." || name.find('/') != std::string::npos ||
          name.find('\0') != std::string::npos) {
        error = path + ": CFBundleExecutable is not a file name";
        return false;
      }

      for (const std::string &executable :
           {util::joinPath(content, name),
            util::joinPath(content, "MacOS/" + name)}) {
        if (util::pathExists(executable) &&
            !util::startsWith(util::getRealPath(executable), root)) {
          error = executable + ": the executable is not in its bundle";
          return false;
        }
      }
    }
  }

  return true;
}

struct Finder {
  std::string app;
  std::vector<Unit> &units;
  std::string &error;
  std::set<std::string> executables; // those of bundle units

  std::string getRelative(const std::string &path) const {
    return path.size() > app.size() ? path.substr(app.size() + 1)
                                    : std::string();
  }

  bool fail(const std::string &path, const std::string &what) {
    error = path + ": " + what;
    return false;
  }

  void add(const std::string &path, const std::string &executable,
           bool isBundle, bool provisionable) {
    Unit unit;
    unit.executable = executable;
    unit.path = path;
    unit.relative = getRelative(path);
    unit.bundle = isBundle;
    unit.provisionable = provisionable;
    unit.appClip = provisionable && util::endsWith(path, ".app") &&
                   util::getDirName(path) == app + "/AppClips";
    units.push_back(unit);
  }

  // Adds the units of a directory, and the directory itself if it is a
  // bundle with code.
  bool walk(const std::string &dir) {
    const std::string name = util::getBaseName(dir);
    const bool top = dir == app;
    const bool provisionable = util::endsWith(name, ".app") ||
                               util::endsWith(name, ".appex") ||
                               util::endsWith(name, ".xpc");
    const bool framework = util::endsWith(name, ".framework");
    bool isBundle = provisionable || framework ||
                    util::endsWith(name, ".bundle") ||
                    util::endsWith(name, ".plugin");

    if (util::endsWith(name, ".systemextension") ||
        util::endsWith(name, ".dext") || name == "SystemExtensions")
      return fail(dir, "system extensions cannot be exported");

    if (name == "AppClips" && !checkAppClips(dir))
      return false;

    std::string executable;

    if (!checkExecutableNames(dir, error))
      return false;

    if (isBundle) {
      bundle::Bundle opened;
      std::string problem;

      if (bundle::openBundle(dir, "", opened, problem))
        executable = opened.executablePath;
      else if (provisionable || framework)
        return fail(dir, problem);

      bool isCode = false;

      if (!executable.empty() && !readIsMachO(executable, isCode, error))
        return false;

      // A bundle of resources only is not signed by itself.
      if (!isCode) {
        if (provisionable)
          return fail(dir, "it has no executable");

        isBundle = false;
      } else {
        executables.insert(util::getRealPath(executable));
      }
    }

    std::vector<std::string> names;

    if (!util::listDirectory(dir, names))
      return fail(dir, "unable to read the directory");

    // The program that a watch app of watchOS 2 keeps for the App Store has
    // Apple's signature, which stays.
    const bool keepsSignatures =
        name == "_WatchKitStub" &&
        util::endsWith(util::getDirName(dir), ".app") &&
        util::getBaseName(util::getDirName(util::getDirName(dir))) == "Watch";

    for (const std::string &entry : names) {
      const std::string path = util::joinPath(dir, entry);
      platform::FileType type;

      if (!getType(path, type))
        return fail(path, "unable to read it");

      if (type == platform::FILE_DIRECTORY) {
        if (framework && entry == "Versions") {
          if (!walkVersions(path))
            return false;
        } else if (!walk(path)) {
          return false;
        }
      } else if (type == platform::FILE_REGULAR && !keepsSignatures &&
                 !executables.count(util::getRealPath(path))) {
        bool isCode = false;

        if (!readIsMachO(path, isCode, error))
          return false;

        if (isCode)
          add(path, path, /*isBundle=*/false, /*provisionable=*/false);
      }
    }

    if (isBundle && !top)
      add(dir, executable, /*isBundle=*/true, provisionable);

    return true;
  }

  // An iOS app has at most one App Clip, directly in it.
  bool checkAppClips(const std::string &dir) {
    std::vector<std::string> names;

    if (dir != app + "/AppClips" || util::isDirectory(app + "/Contents"))
      return fail(dir, "only an iOS app can have an App Clip");

    if (!util::listDirectory(dir, names))
      return fail(dir, "unable to read the directory");

    if (names.size() != 1 || !util::endsWith(names.front(), ".app") ||
        !util::isDirectory(util::joinPath(dir, names.front())))
      return fail(dir, "it must have one App Clip and nothing else");

    return true;
  }

  // The current version of a framework is part of the framework.
  bool walkVersions(const std::string &versions) {
    const std::string current =
        util::getRealPath(util::joinPath(versions, "Current"));
    std::vector<std::string> names;

    if (!util::listDirectory(versions, names))
      return fail(versions, "unable to read the directory");

    for (const std::string &entry : names) {
      const std::string path = util::joinPath(versions, entry);
      platform::FileType type;

      if (!getType(path, type) || type != platform::FILE_DIRECTORY)
        continue;

      if (util::getRealPath(path) != current)
        return fail(path, "a framework with several versions cannot be "
                          "exported");

      if (!walk(path))
        return false;
    }

    return true;
  }
};

} // unnamed namespace

bool copyApp(const std::string &from, const std::string &to,
             std::string &error) {
  const std::string root = util::getRealPath(from);

  if (!checkEntries(root, std::string(), error))
    return false;

  if (!util::copyTree(root, to, std::vector<std::string>())) {
    error = "unable to copy " + from + ": " +
            platform::getErrorMessage(errno);
    return false;
  }

  return true;
}

bool findUnits(const std::string &app, std::vector<Unit> &units,
               std::string &error) {
  units.clear();
  Finder finder = {util::getRealPath(app), units, error, {}};

  if (!finder.walk(finder.app))
    return false;

  bundle::Bundle opened;

  if (!bundle::openBundle(finder.app, "", opened, error))
    return false;

  finder.add(finder.app, opened.executablePath, /*isBundle=*/true,
             /*provisionable=*/true);
  return true;
}

} // namespace exporting
