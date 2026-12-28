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

#include "package/packages.h"

#include <algorithm>
#include <map>
#include <set>

#include "common/base/json/json.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "package/manifest.h"
#include "package/manifest-sandbox.h"
#include "package/swiftpm.h"
#include "package/translate.h"

namespace package {

namespace {

// A dependency of the generated root package.
struct Reference {
  bool remote;
  std::string location; // URL, or absolute path
  std::map<std::string, std::string> requirement;
};

bool readText(const std::string &path, std::string &text) {
  util::Bytes data;

  if (!util::readRegularFile(path, data))
    return false;

  text.assign(data.begin(), data.end());
  return true;
}

bool writeText(const std::string &path, const std::string &text) {
  return util::makeDirectories(util::getDirName(path)) &&
         util::writeFile(path, util::Bytes(text.begin(), text.end()));
}

// A Swift string literal.
std::string quote(const std::string &text) {
  static const char *const Digits = "0123456789abcdef";
  std::string result = "\"";

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (c == '"' || c == '\\') {
      result += '\\';
      result += c;
    } else if (byte < 0x20) {
      result += "\\u{";
      result += Digits[byte >> 4];
      result += Digits[byte & 15];
      result += '}';
    } else {
      result += c;
    }
  }

  return result + "\"";
}

// The folders with a Package.swift that the project has as files, the way of
// Xcode for a local package without a reference.
std::vector<std::string> getPackageFolders(const project::Project &project) {
  std::vector<std::string> folders;

  for (const auto &entry : project.fileReferences) {
    const std::string &type = entry.second.fileType();

    if (type != "wrapper" && type != "folder")
      continue;

    project::Location location;

    if (!project::locate(project, entry.first, location) ||
        (!location.base.empty() && location.base != "SOURCE_ROOT"))
      continue;

    const std::string dir =
        location.path[0] == '/'
            ? location.path
            : util::joinPath(project.sourceRoot(), location.path);

    if (util::isRegularFile(dir + "/Package.swift"))
      folders.push_back(dir);
  }

  return folders;
}

bool collectReferences(const project::Container &container,
                       std::vector<Reference> &references,
                       std::string &error) {
  std::set<std::string> seen;
  const auto add = [&references, &seen](const Reference &reference) {
    if (seen.insert(reference.location).second)
      references.push_back(reference);
  };

  for (const project::Project &project : container.projects) {
    for (const auto &entry : project.packageReferences) {
      Reference reference = {entry.second.remote, entry.second.location,
                             entry.second.requirement};

      // git would take a leading '-' as an option.
      if (reference.location.empty() || reference.location[0] == '-') {
        error = "invalid package location '" + reference.location +
                "' in project '" + project.name + "'";
        return false;
      }

      if (!reference.remote) {
        if (reference.location[0] != '/')
          reference.location =
              util::joinPath(project.sourceRoot(), reference.location);

        reference.location = util::getRealPath(reference.location);
      }

      add(reference);
    }

    for (const std::string &folder : getPackageFolders(project))
      add({false, util::getRealPath(folder), {}});
  }

  return true;
}

bool getRequirement(const Reference &reference, std::string &text,
                    std::string &error) {
  std::map<std::string, std::string> r = reference.requirement;
  const std::string kind = r["kind"];

  if (kind == "upToNextMajorVersion")
    text = "from: " + quote(r["minimumVersion"]);
  else if (kind == "upToNextMinorVersion")
    text = ".upToNextMinor(from: " + quote(r["minimumVersion"]) + ")";
  else if (kind == "versionRange")
    text = quote(r["minimumVersion"]) + "..<" + quote(r["maximumVersion"]);
  else if (kind == "exactVersion")
    text = "exact: " + quote(r["version"]);
  else if (kind == "branch")
    text = "branch: " + quote(r["branch"]);
  else if (kind == "revision")
    text = "revision: " + quote(r["revision"]);
  else {
    error = "unknown requirement '" + kind + "' of the package " +
            reference.location;
    return false;
  }

  return true;
}

bool getRootManifest(const std::vector<Reference> &references, bool sandbox,
                     std::string &text, std::string &error) {
  text = "// swift-tools-version:6.0\nimport PackageDescription\n";

#ifndef __APPLE__
  // SwiftPM reads this manifest before all others.
  if (sandbox)
    text += std::string("#if !") + SandboxCondition +
            "\n#error(\"SwiftPM does not use the sandbox of "
            "xc-project-build\")\n#endif\n";
#else
  (void)sandbox;
#endif

  text += "let package = Package(\n  name: \"xc-packages\",\n"
         "  dependencies: [\n";

  for (const Reference &reference : references) {
    if (!reference.remote) {
      text += "    .package(path: " + quote(reference.location) + "),\n";
      continue;
    }

    std::string requirement;

    if (!getRequirement(reference, requirement, error))
      return false;

    text += "    .package(url: " + quote(reference.location) + ", " +
            requirement + "),\n";
  }

  text += "  ],\n  targets: []\n)\n";
  return true;
}

// identity, revision, version and branch of each pin, sorted.
std::vector<std::string> getPins(const std::string &text) {
  std::vector<std::string> pins;
  json::Value root;

  if (!json::parse(text, root, /*maxValues=*/1000000))
    return pins;

  for (const json::Value &pin : root["pins"].values)
    pins.push_back(pin["identity"].string + " " +
                   pin["state"]["revision"].string + " " +
                   pin["state"]["version"].string + " " +
                   pin["state"]["branch"].string);

  std::sort(pins.begin(), pins.end());
  return pins;
}

std::string getResolvedPath(const project::Container &container) {
  return container.path +
         (container.isWorkspace ? "" : "/project.xcworkspace") +
         "/xcshareddata/swiftpm/Package.resolved";
}

// What SwiftPM says without the warnings of the libraries of its host.
std::string filterOutput(const std::string &output) {
  std::string filtered;

  for (size_t start = 0; start < output.size();) {
    size_t end = output.find('\n', start);
    end = end == std::string::npos ? output.size() : end + 1;
    const std::string line = output.substr(start, end - start);
    start = end;

    if (line.find("no version information available") == std::string::npos)
      filtered += line;
  }

  return filtered;
}

// The packages that SwiftPM has, from its workspace-state.json.
bool readState(const std::string &scratch, std::vector<Package> &packages,
               std::string &error) {
  std::string text;
  json::Value state;

  if (!readText(scratch + "/workspace-state.json", text) ||
      !json::parse(text, state, /*maxValues=*/1000000)) {
    error = "cannot read " + scratch + "/workspace-state.json";
    return false;
  }

  for (const json::Value &entry : state["object"]["dependencies"].values) {
    const json::Value &ref = entry["packageRef"];
    const json::Value &kind = entry["state"];
    Package package;
    package.identity = ref["identity"].string;
    const std::string location = ref["location"].string;
    const std::string subpath = entry["subpath"].string;
    const bool checkout = kind["name"].string == "sourceControlCheckout";

    if (!isValidName(package.identity) ||
        (checkout && !isContainedPath(subpath))) {
      error = "unexpected package '" + package.identity + "' in " + scratch;
      return false;
    }

    package.versioned = checkout;
    package.dir = checkout ? scratch + "/checkouts/" + subpath : location;

    if (!checkout && kind["name"].string != "fileSystem" &&
        kind["name"].string != "edited") {
      error = "package '" + package.identity + "': packages of this kind (" +
              kind["name"].string + ") are not supported";
      return false;
    }

    const json::Value &checkoutState = kind["checkoutState"];
    std::string version = checkoutState["version"].string;

    if (version.empty())
      version = checkoutState["branch"].string;

    if (version.empty())
      version = checkoutState["revision"].string.substr(0, 7);

    package.description = location + " @ " + (checkout ? version : "local");
    packages.push_back(package);
  }

  return true;
}

} // unnamed namespace

bool hasPackages(const project::Container &container) {
  for (const project::Project &project : container.projects) {
    if (!project.packageReferences.empty() || !project.packageProducts.empty())
      return true;
  }

  return false;
}

bool load(project::Container &container, const LoadOptions &options,
          std::ostream &out, std::vector<std::string> &warnings,
          std::string &error) {
  std::vector<Reference> references;

  if (!collectReferences(container, references, error))
    return false;

  if (references.empty())
    return true;

  SwiftPM swiftpm;

  if (!swiftpm.find(options.swiftExec)) {
    if (options.resolveOnly) {
      error = "Could not resolve package dependencies:\n  no Swift toolchain "
              "was found";
      return false;
    }

    warnings.push_back("warning: no Swift toolchain was found, so Swift "
                       "packages are not resolved");
    return true;
  }

  const std::string &scratch = options.sourcePackagesDir;
  const std::string root = scratch + "/xc-root";
  std::string manifest;

  if (!getRootManifest(references, options.sandbox, manifest, error))
    return false;

  const std::string resolved = getResolvedPath(container);
  std::string pins;
  const bool havePins = readText(resolved, pins);

  if (options.onlyResolvedVersions && !havePins &&
      std::any_of(references.begin(), references.end(),
                  [](const Reference &r) { return r.remote; })) {
    error = "Could not resolve package dependencies:\n  a resolved file is "
            "required when automatic dependency resolution is disabled and "
            "should be placed at " +
            resolved + ".";
    return false;
  }

  if (!writeText(root + "/Package.swift", manifest) ||
      (havePins && !writeText(root + "/Package.resolved", pins))) {
    error = "cannot write into " + root;
    return false;
  }

  if (!havePins)
    util::removeTree(root + "/Package.resolved");

  if (!swiftpm.setSandbox(options.sandbox, scratch + "/xc-sandbox", error)) {
    error = "Could not resolve package dependencies:\n  " + error;
    return false;
  }

  std::vector<std::string> args = {"--scratch-path", scratch};

  if (options.onlyResolvedVersions)
    args.push_back("--force-resolved-versions");

  if (options.skipUpdates)
    args.push_back("--skip-update");

  args.push_back("resolve");
  out << "Resolve Package Graph\n" << std::flush;
  std::string output;
  const bool done = swiftpm.run(root, args, output);
  out << filterOutput(output);

  if (!done) {
    error = "Could not resolve package dependencies:\n" + filterOutput(output);
    return false;
  }

  std::vector<Package> packages;

  if (!readState(scratch, packages, error))
    return false;

  for (Package &package : packages) {
    std::string dump;

    if (!swiftpm.run(package.dir, {"dump-package"}, dump)) {
      error = "package '" + package.identity +
              "': cannot evaluate the manifest:\n" + filterOutput(dump);
      return false;
    }

    std::string message;

    if (!parseManifest(dump, package.manifest, message)) {
      error = "package '" + package.identity + "': " + message;
      return false;
    }
  }

  std::sort(packages.begin(), packages.end(),
            [](const Package &a, const Package &b) {
              return a.manifest.name < b.manifest.name;
            });
  std::string names;
  out << "\n\nResolved source packages:\n";

  for (const Package &package : packages) {
    out << "  " << package.manifest.name << ": " << package.description << "\n";
    names += (names.empty() ? "" : ", ") + package.manifest.name;
  }

  if (options.resolveOnly)
    out << "\nresolved source packages: " << names << "\n";

  out << "\n" << std::flush;
  std::string written;

  // Xcode's file stays as it is as long as the pins do.
  if (readText(root + "/Package.resolved", written) &&
      (!havePins || getPins(written) != getPins(pins)) &&
      !writeText(resolved, written)) {
    error = "cannot write " + resolved;
    return false;
  }

  if (options.resolveOnly)
    return true;

  return translate(container, packages, scratch + "/xc-generated", warnings,
                   error);
}

} // namespace package
