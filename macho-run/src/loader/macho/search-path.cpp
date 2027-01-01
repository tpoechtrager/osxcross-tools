/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// DynLoader: where dyld looks for a dylib, and the dependencies of an image.
#include "macho/loader.h"
#include "support/path.h"
#include <algorithm>
#include <iterator>
#include <sys/stat.h>

std::string DynLoader::expand(const std::string &p, Image *img) {
  static const std::string LoaderPathPrefix = "@loader_path",
                           ExecutablePathPrefix = "@executable_path";

  if (p.compare(0, LoaderPathPrefix.size(), LoaderPathPrefix) == 0)
    return dirnameOf(img->realPath) + p.substr(LoaderPathPrefix.size());

  if (p.compare(0, ExecutablePathPrefix.size(), ExecutablePathPrefix) == 0)
    return dirnameOf(images[0]->realPath) +
           p.substr(ExecutablePathPrefix.size());

  return p;
}

static std::string baseName(const std::string &p) {
  size_t i = p.rfind('/');
  return i == std::string::npos ? p : p.substr(i + 1);
}

static std::vector<std::string> splitPath(const std::string &s) {
  std::vector<std::string> out;
  size_t i = 0;

  while (i <= s.size()) {
    size_t j = s.find(':', i);

    if (j == std::string::npos)
      j = s.size();

    if (j > i)
      out.push_back(s.substr(i, j - i));

    i = j + 1;
  }

  return out;
}

void DynLoader::setEnvironment(const std::vector<std::string> &env) {
  bool fallbackSet = false;

  for (auto &e : env) {
    if (e.compare(0, 18, "DYLD_LIBRARY_PATH=") == 0) {
      dyldLibraryPath = splitPath(e.substr(18));
    } else if (e.compare(0, 27, "DYLD_FALLBACK_LIBRARY_PATH=") == 0) {
      dyldFallbackPath = splitPath(e.substr(27));
      fallbackSet = true;
    }
  }

  // dyld's default when the variable is not set.
  if (!fallbackSet)
    dyldFallbackPath = {"/usr/local/lib", "/usr/lib"};
}

// Where dyld looks for the dylib NAME that IMG needs (or that IMG opens with
// dlopen): the leaf name in each directory of DYLD_LIBRARY_PATH, then the path
// itself (@rpath, @loader_path and @executable_path expanded), then the
// directories of --lib-dir and the runtime directory, then the leaf name in
// each directory of DYLD_FALLBACK_LIBRARY_PATH.
std::vector<std::string> DynLoader::candidates(const std::string &name,
                                               Image *img) {
  std::vector<std::string> out;
  auto starts = [&](const char *s) {
    return name.compare(0, strlen(s), s) == 0;
  };

  for (auto &dd : dyldLibraryPath)
    out.push_back(joinPath(dd, baseName(name)));

  if (starts("@rpath/")) {
    std::string rest = name.substr(7);
    std::unordered_set<Image *> seen;

    for (Image *k = img; k;
         // the rpaths of the image, then those of the images that loaded it
         k = k->loader) {
      seen.insert(k);

      for (auto &r : k->rpaths)
        out.push_back(joinPath(expand(r, k), rest));
    }

    // dlopen from a dylib that the program loaded with dlopen: the program's
    // rpaths come last.
    if (!images.empty() && !seen.count(images[0]))
      for (auto &r : images[0]->rpaths)
        out.push_back(joinPath(expand(r, images[0]), rest));

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, rest));
  } else if (starts("@loader_path/") || starts("@executable_path/")) {
    out.push_back(expand(name, img));

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, baseName(name)));
  } else {
    out.push_back(name);

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, baseName(name)));

    // /usr/lib/libc++.1.dylib and the like: the dylibs that build.sh puts into
    // the runtime directory. The frameworks that it stands in for (Foundation,
    // CoreFoundation, CoreAnalytics) are found by their file name too.
    if (starts("/usr/lib/") || starts("/System/Library/")) {
      out.push_back(joinPath(rtDir, baseName(name)));

      if (!rtFallbackDir.empty())
        out.push_back(joinPath(rtFallbackDir, baseName(name)));
    }
  }

  for (auto &dd : dyldFallbackPath) {
    std::string c = joinPath(dd, baseName(name));

    if (std::find(out.begin(), out.end(), c) == out.end())
      out.push_back(c);

    // /usr/lib of the program is the runtime directory.
    if (dd == "/usr/lib" &&
        std::find(out.begin(), out.end(), joinPath(rtDir, baseName(name))) ==
            out.end()) {
      out.push_back(joinPath(rtDir, baseName(name)));
    }
  }

  return out;
}

static bool isFile(const std::string &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

Image *DynLoader::find(const std::string &name, Image *img, bool &found,
                       bool noload) {
  static const char *provided[] = {
      "/usr/lib/libSystem.B.dylib", "/usr/lib/libunwind.dylib",
      "/usr/lib/libiconv.2.dylib", "/usr/lib/libgcc_s.1.dylib",
      "@loader_path/libatomic.1.dylib"};
  found = true;

  // A runtime built with OPTLIBS=iconv has a libiconv of its own.
  bool ownIconv = name == "/usr/lib/libiconv.2.dylib" &&
                  isFile(joinPath(rtDir, "libiconv.2.dylib"));

  for (const char *p : provided)
    if (name == p && !ownIconv)
      return Standin;

  for (Image *k : images)
    if (k->install == name)
      return k;

  for (auto &c : candidates(name, img)) {
    if (isFile(c)) {
      std::string real = realPath(c);
      auto it = byPath.find(real);

      if (it != byPath.end())
        return it->second;

      if (noload)
        continue;

      return loadDylib(c, real, img);
    }
  }

  // The real libgcc_s is used when it is found; without it the stand-in serves.
  if (!noload && baseName(name).compare(0, 9, "libgcc_s.") == 0)
    return Standin;

  found = false;
  return nullptr;
}

// The option of the build that gives the runtime this dylib, for the message
// about a missing one.
static std::string buildOption(const std::string &name, bool armv6) {
  if (!armv6 && (name == "/usr/lib/libc++.1.dylib" ||
                 name == "/usr/lib/libc++abi.dylib")) {
    return "make rt LIBCXX=1";
  }

  if (name == "/usr/lib/libstdc++.6.dylib")
    return "make rt LIBSTDCXX=1 (if its platform has libstdc++)";

  return name == "/usr/lib/libz.1.dylib" ? "make rt ZLIB=1" : "";
}

static bool isGraphicalFramework(const std::string &name) {
  static const char *const Frameworks[] = {"AppKit",     "Cocoa",   "MetalKit",
                                           "QuartzCore", "SwiftUI", "UIKit",
                                           "WebKit"};
  return std::find(std::begin(Frameworks), std::end(Frameworks), name) !=
         std::end(Frameworks);
}

// A library or framework of the system that the runtime does not have.
static Fail missingSystemLibrary(const Image *img, const Image *program,
                                 const std::string &path,
                                 const std::string &rtDir) {
  const std::string name = baseName(path);
  const bool framework = path.find(".framework/") != std::string::npos;
  const std::string option = buildOption(path, program->sub == ARM_V6);

  Fail fail(EXIT_BAD_IMAGE,
            "\"" + baseName(img->path) + "\" needs a " +
                (framework ? "framework" : "library") + " that " +
                (option.empty() ? "macho-run does not provide"
                                : "the runtime was built without") +
                ": " + name);
  fail.details = "  program: " + program->path + "\n";

  if (img != program)
    fail.details += "  needed by: " + img->path + "\n";

  fail.details += "  library: " + path + "\n  runtime: " + rtDir + "\n";

  if (!option.empty()) {
    fail.details += "  Build the runtime with: " + option + "\n";
  } else if (framework && isGraphicalFramework(name)) {
    fail.details +=
        "  Programs with a graphical interface do not run in macho-run.\n";
  }

  return fail;
}

void DynLoader::loadDeps(Image *img) {
  if (img->depsLoaded)
    return;

  img->depsLoaded = true;

  for (auto &dep : img->deps) {
    bool found;
    Image *r = find(dep.name, img, found);

    if (!found) {
      if (dep.kind == DEP_WEAK) {
        r = nullptr;
      } else if (dep.name.compare(0, 9, "/usr/lib/") == 0 ||
                 dep.name.compare(0, 8, "/System/") == 0) {
        throw missingSystemLibrary(img, images[0], dep.name, rtDir);
      } else {
        std::string list;

        for (auto &c : candidates(dep.name, img))
          list += (list.empty() ? "" : ", ") + c;

        throw Fail(EXIT_BAD_IMAGE, img->path + ": needs " + dep.name +
                                       ", which was not found (searched " +
                                       (list.empty() ? "nowhere" : list) + ")");
      }
    }

    img->depImages.push_back(r);
  }

  for (size_t i = 0; i < img->depImages.size(); i++) {
    Image *r = img->depImages[i];

    if (r && r != Standin)
      loadDeps(r);
  }
}
