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

#include "package/manifest.h"

#include <algorithm>

#include "common/base/json/json.h"

namespace package {

namespace {

std::vector<std::string> getStrings(const json::Value &value) {
  std::vector<std::string> strings;

  for (const json::Value &entry : value.values) {
    if (entry.isString())
      strings.push_back(entry.string);
  }

  return strings;
}

Condition getCondition(const json::Value &value) {
  Condition condition;
  condition.platforms = getStrings(value["platformNames"]);
  condition.configuration = value["config"].string;
  return condition;
}

// The kind is the only key of the object, {"define":{"_0":"X"}}.
Setting getSetting(const json::Value &value) {
  Setting setting;
  setting.tool = value["tool"].string;
  setting.condition = getCondition(value["condition"]);
  const json::Value &kind = value["kind"];

  if (kind.isObject() && kind.size() > 0) {
    setting.kind = kind.keys[0];
    const json::Value &argument = kind.values[0]["_0"];
    setting.values = argument.isString()
                         ? std::vector<std::string>(1, argument.string)
                         : getStrings(argument);
  }

  return setting;
}

Dependency getDependency(const json::Value &value) {
  Dependency dependency;

  if (!value.isObject() || value.size() == 0)
    return dependency;

  dependency.kind = value.keys[0];
  // [name, condition] and, for a product, [name, package, aliases,
  // condition].
  const json::Value &list = value.values[0];
  const bool product = dependency.kind == "product";
  dependency.name = list[0].string;

  if (product)
    dependency.package = list[1].string;

  dependency.condition = getCondition(list[product ? 3 : 1]);
  return dependency;
}

Target getTarget(const json::Value &value) {
  Target target;
  target.name = value["name"].string;
  target.type = value["type"].string;
  target.path = value["path"].string;
  target.publicHeadersPath = value["publicHeadersPath"].string;
  target.url = value["url"].string;
  target.checksum = value["checksum"].string;
  target.sources = getStrings(value["sources"]);
  target.exclude = getStrings(value["exclude"]);

  for (const json::Value &entry : value["resources"].values) {
    Resource resource;
    resource.path = entry["path"].string;
    resource.copy = entry["rule"]["copy"].isObject();
    target.resources.push_back(resource);
  }

  for (const json::Value &entry : value["dependencies"].values)
    target.dependencies.push_back(getDependency(entry));

  for (const json::Value &entry : value["settings"].values)
    target.settings.push_back(getSetting(entry));

  target.usesPlugins = value["pluginUsages"].size() > 0;

  return target;
}

Product getProduct(const json::Value &value) {
  Product product;
  product.name = value["name"].string;
  product.targets = getStrings(value["targets"]);
  const json::Value &type = value["type"];

  if (type.isObject() && type.size() > 0) {
    product.type = type.keys[0];
    product.linkage = type.values[0][0].string;
  }

  return product;
}

bool checkPaths(const Target &target) {
  std::vector<std::string> paths = target.sources;
  paths.insert(paths.end(), target.exclude.begin(), target.exclude.end());
  paths.push_back(target.path);
  paths.push_back(target.publicHeadersPath);

  for (const Resource &resource : target.resources)
    paths.push_back(resource.path);

  for (const Setting &setting : target.settings) {
    if (setting.kind == "headerSearchPath")
      paths.insert(paths.end(), setting.values.begin(), setting.values.end());
  }

  return std::all_of(paths.begin(), paths.end(), [](const std::string &path) {
    return path.empty() || isContainedPath(path);
  });
}

} // unnamed namespace

const Target *Manifest::findTarget(const std::string &name) const {
  for (const Target &target : targets) {
    if (target.name == name)
      return &target;
  }

  return nullptr;
}

const Product *Manifest::findProduct(const std::string &name) const {
  for (const Product &product : products) {
    if (product.name == name)
      return &product;
  }

  return nullptr;
}

bool isValidName(const std::string &name) {
  if (name.empty() || name == "." || name == ".." || name[0] == '-')
    return false;

  return std::all_of(name.begin(), name.end(), [](char c) {
    return static_cast<unsigned char>(c) >= 0x20 && c != '/' && c != '\\' &&
           c != '"' && c != '\'' && c != '$' && c != '`';
  });
}

bool isContainedPath(const std::string &path) {
  if (path.empty() || path[0] == '/')
    return false;

  int depth = 0;

  for (size_t start = 0; start <= path.size();) {
    size_t end = path.find('/', start);

    if (end == std::string::npos)
      end = path.size();

    const std::string part = path.substr(start, end - start);

    if (part == "..")
      --depth;
    else if (!part.empty() && part != ".")
      ++depth;

    if (depth < 0)
      return false;

    start = end + 1;
  }

  return true;
}

bool parseManifest(const std::string &output, Manifest &manifest,
                   std::string &error) {
  // Warnings of the toolchain come first.
  size_t start = output.compare(0, 1, "{") == 0 ? 0 : output.find("\n{");

  if (start != std::string::npos && start > 0)
    ++start;

  json::Value root;
  const size_t end = output.rfind('}');

  if (start == std::string::npos || end == std::string::npos ||
      !json::parse(output.substr(start, end - start + 1), root,
                   /*maxValues=*/1000000) ||
      !root.isObject()) {
    error = "cannot read the output of 'swift package dump-package'";
    return false;
  }

  manifest = Manifest();
  manifest.name = root["name"].string;
  manifest.toolsVersion = root["toolsVersion"]["_version"].string;
  manifest.cLanguageStandard = root["cLanguageStandard"].string;
  manifest.cxxLanguageStandard = root["cxxLanguageStandard"].string;
  manifest.swiftLanguageVersions = getStrings(root["swiftLanguageVersions"]);

  for (const json::Value &entry : root["platforms"].values)
    manifest.platforms.push_back(std::make_pair(entry["platformName"].string,
                                                entry["version"].string));

  for (const json::Value &entry : root["products"].values)
    manifest.products.push_back(getProduct(entry));

  for (const json::Value &entry : root["targets"].values)
    manifest.targets.push_back(getTarget(entry));

  bool valid = isValidName(manifest.name);

  for (const Product &product : manifest.products)
    valid = valid && isValidName(product.name);

  for (const Target &target : manifest.targets)
    valid = valid && isValidName(target.name);

  if (!valid) {
    error = "a name in the manifest of package '" + manifest.name +
            "' is not usable as a file name";
    return false;
  }

  for (const Target &target : manifest.targets) {
    if (!checkPaths(target)) {
      error = "a path of target '" + target.name + "' of package '" +
              manifest.name + "' leaves the package";
      return false;
    }
  }

  return true;
}

} // namespace package
