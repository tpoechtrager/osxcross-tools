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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_H
#define OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_H

// The manifest of a Swift package as 'swift package dump-package' writes it.
// The package and everything it names is from somebody else: names are
// checked so that they can be used in file names and settings.

#include <string>
#include <vector>

namespace package {

// Where a setting or a dependency applies. Empty: everywhere.
struct Condition {
  std::vector<std::string> platforms; // "macos", "ios", "maccatalyst", ...
  std::string configuration;          // "debug", "release"
};

struct Setting {
  std::string tool; // "c", "cxx", "swift", "linker"
  std::string kind; // "define", "headerSearchPath", "linkedLibrary", ...
  std::vector<std::string> values;
  Condition condition;
};

struct Dependency {
  // "target": one of this package; "product": of the package 'package';
  // "byName": a target of this package, else a product of a dependency.
  std::string kind;
  std::string name;
  std::string package;
  Condition condition;
};

struct Resource {
  std::string path;
  bool copy; // false: processed
};

struct Target {
  std::string name;
  std::string type; // "regular", "executable", "binary", "system", "test",
                    // "plugin", "macro"
  std::string path;
  std::string publicHeadersPath;
  std::string url, checksum;
  std::vector<std::string> sources, exclude;
  std::vector<Resource> resources;
  std::vector<Dependency> dependencies;
  std::vector<Setting> settings;
  bool usesPlugins = false;
};

struct Product {
  std::string name;
  std::string type; // "library", "executable", "plugin", ...
  std::string linkage; // of a library: "automatic", "static", "dynamic"
  std::vector<std::string> targets;
};

struct Manifest {
  std::string name;
  std::string toolsVersion;
  std::string cLanguageStandard, cxxLanguageStandard;
  std::vector<std::string> swiftLanguageVersions;
  // Platform name -> minimum version.
  std::vector<std::pair<std::string, std::string>> platforms;
  std::vector<Product> products;
  std::vector<Target> targets;

  const Target *findTarget(const std::string &name) const;
  const Product *findProduct(const std::string &name) const;
};

// True if a name can be a part of a file name and of a build setting.
bool isValidName(const std::string &name);

// True for a relative path that does not leave the directory it starts in.
bool isContainedPath(const std::string &path);

// Parses the output of dump-package; lines before the JSON are skipped.
bool parseManifest(const std::string &output, Manifest &manifest,
                   std::string &error);

} // namespace package

#endif // OSXCROSS_XC_PROJECT_BUILD_PACKAGE_MANIFEST_H
