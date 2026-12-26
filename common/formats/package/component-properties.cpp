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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/package/component-properties.h"

#include <algorithm>
#include <map>

#include "common/base/plist/plist.h"
#include "common/base/util/text.h"

namespace package {

namespace {

const char *const DefaultScriptTimeout = "21600";

const char *const PathKey = "RootRelativeBundlePath";
const char *const RelocatableKey = "BundleIsRelocatable";
const char *const VersionCheckedKey = "BundleIsVersionChecked";
const char *const StrictIdentifierKey = "BundleHasStrictIdentifier";
const char *const OverwriteActionKey = "BundleOverwriteAction";
const char *const PreInstallKey = "BundlePreInstallScriptPath";
const char *const PostInstallKey = "BundlePostInstallScriptPath";
const char *const TimeoutKey = "BundleInstallScriptTimeout";
const char *const PreviousNamesKey = "BundlePreviousNames";
const char *const ChildBundlesKey = "ChildBundles";

// Resolves "." and ".." of a path below a root. False for a path that leads
// out of it or names it.
bool normalizePath(const std::string &path, std::string &normalized) {
  std::vector<std::string> names;

  size_t start = 0;

  while (start <= path.size()) {
    const size_t end = std::min(path.find('/', start), path.size());
    const std::string name = path.substr(start, end - start);
    start = end + 1;

    if (name.empty() || name == ".")
      continue;

    if (name != "..") {
      names.push_back(name);
      continue;
    }

    if (names.empty())
      return false;

    names.pop_back();
  }

  normalized.clear();

  for (const std::string &name : names)
    normalized += (normalized.empty() ? "" : "/") + name;

  return !normalized.empty();
}

// Booleans, numbers other than 0 and the strings "yes", "true" and "1".
bool isOn(const plist::Value &value) {
  if (value.type == plist::Value::BOOLEAN)
    return value.boolean;

  if (value.type == plist::Value::INTEGER)
    return value.string != "0";

  const std::string text = util::asciiLower(value.string);
  return value.isString() && (text == "yes" || text == "true" || text == "1");
}

bool readList(const plist::Value &value,
              std::vector<ComponentProperties> &list, std::string &error);

bool readDictionary(const plist::Value &value, ComponentProperties &properties,
                    std::string &error) {
  if (!value[PathKey].isString()) {
    error = std::string("component property list dictionary is missing the ") +
            PathKey + " key";
    return false;
  }

  if (!normalizePath(value[PathKey].string, properties.path)) {
    error = "component path \"" + printablePath(value[PathKey].string) +
            "\" does not name a folder below the root";
    return false;
  }

  properties.relocatable = isOn(value[RelocatableKey]);
  properties.versionChecked = isOn(value[VersionCheckedKey]);
  properties.strictIdentifier = isOn(value[StrictIdentifierKey]);
  properties.overwriteAction = value[OverwriteActionKey].string;
  properties.preInstallScript = value[PreInstallKey].string;
  properties.postInstallScript = value[PostInstallKey].string;

  if (value[TimeoutKey].type == plist::Value::INTEGER)
    properties.scriptTimeout = value[TimeoutKey].string;

  for (const plist::Value &name : value[PreviousNamesKey].values)
    if (name.isString())
      properties.previousNames.push_back(name.string);

  const plist::Value &children = value[ChildBundlesKey];
  return children.type == plist::Value::NONE ||
         readList(children, properties.children, error);
}

bool readList(const plist::Value &value,
              std::vector<ComponentProperties> &list, std::string &error) {
  if (!value.isArray()) {
    error = "component property list is not an array of dictionaries";
    return false;
  }

  for (const plist::Value &element : value.values) {
    if (!element.isDict()) {
      error = "component property list is not an array of dictionaries";
      return false;
    }

    ComponentProperties properties;

    if (!readDictionary(element, properties, error))
      return false;

    list.push_back(properties);
  }

  return true;
}

plist::Value writeList(const std::vector<ComponentProperties> &list) {
  plist::Value array = plist::makeArray();

  for (const ComponentProperties &properties : list) {
    plist::Value dictionary = plist::makeDict();
    dictionary.set(PathKey, plist::makeString(properties.path));
    dictionary.set(OverwriteActionKey,
                   plist::makeString(properties.overwriteAction));

    if (properties.versionChecked)
      dictionary.set(VersionCheckedKey, plist::makeBoolean(true));

    if (properties.strictIdentifier)
      dictionary.set(StrictIdentifierKey, plist::makeBoolean(true));

    if (!properties.children.empty())
      dictionary.set(ChildBundlesKey, writeList(properties.children));

    array.append(dictionary);
  }

  return array;
}

bool isApp(const std::string &path) {
  return util::endsWith(path, ".app");
}

typedef std::map<std::string, const ComponentProperties *> PropertiesByPath;

void addByPath(const std::vector<ComponentProperties> &list,
               PropertiesByPath &byPath) {
  for (const ComponentProperties &properties : list) {
    byPath[properties.path] = &properties;
    addByPath(properties.children, byPath);
  }
}

std::string scriptFile(const std::string &path) {
  return util::startsWith(path, "./") ? path
         : util::startsWith(path, "/") ? "." + path
                                       : "./" + path;
}

void addBundle(const Bundle &bundle, const ComponentProperties &properties,
               PackageInfo &info) {
  BundleRecord record;
  record.path = "./" + bundle.path;
  record.id = bundle.id;
  record.shortVersion = bundle.shortVersion;
  record.version = bundle.version;
  info.bundles.push_back(record);

  const std::string action = util::asciiLower(properties.overwriteAction);

  if (properties.versionChecked)
    info.bundleVersion.push_back(bundle.id);

  if (action == "upgrade")
    info.upgradeBundle.push_back(bundle.id);
  else if (action == "update")
    info.updateBundle.push_back(bundle.id);

  if (properties.strictIdentifier)
    info.strictIdentifier.push_back(bundle.id);

  if (properties.relocatable)
    info.relocate.push_back(bundle.id);

  for (const std::string &name : properties.previousNames)
    info.previousBundleNames.push_back({bundle.id, name});

  const std::string timeout = properties.scriptTimeout.empty()
                                  ? DefaultScriptTimeout
                                  : properties.scriptTimeout;

  if (!properties.preInstallScript.empty())
    info.preinstall.push_back(
        {scriptFile(properties.preInstallScript), bundle.id, timeout});

  if (!properties.postInstallScript.empty())
    info.postinstall.push_back(
        {scriptFile(properties.postInstallScript), bundle.id, timeout});
}

} // unnamed namespace

bool readComponentProperties(const std::string &data,
                             std::vector<ComponentProperties> &list,
                             std::string &error) {
  plist::Value value;
  list.clear();

  if (!plist::parse(data, value)) {
    error = "component property list is not a property list";
    return false;
  }

  return readList(value, list, error);
}

std::string
writeComponentProperties(const std::vector<ComponentProperties> &list) {
  return plist::writeXML(writeList(list));
}

std::vector<ComponentProperties>
defaultComponentProperties(const std::vector<Bundle> &bundles) {
  std::vector<ComponentProperties> list;

  // Sorted by path, the bundles within one follow it, though not always
  // immediately ("A", "A x", "A/B").
  for (const Bundle &bundle : bundles) {
    ComponentProperties properties;
    properties.path = bundle.path;
    properties.strictIdentifier = isApp(bundle.path);
    ComponentProperties *outer = nullptr;

    for (ComponentProperties &candidate : list)
      if (util::startsWith(bundle.path, candidate.path + "/"))
        outer = &candidate;

    if (outer) {
      outer->children.push_back(properties);
      continue;
    }

    properties.versionChecked = true;
    properties.overwriteAction = "upgrade";
    list.push_back(properties);
  }

  return list;
}

void addComponentBundles(std::vector<Bundle> named, PackageInfo &info) {
  std::stable_sort(
      named.begin(), named.end(),
      [](const Bundle &a, const Bundle &b) { return a.path < b.path; });

  for (const Bundle &bundle : named) {
    ComponentProperties properties;
    properties.versionChecked = true;
    properties.strictIdentifier = isApp(bundle.path);
    properties.overwriteAction = "upgrade";
    addBundle(bundle, properties, info);
  }
}

bool applyComponentProperties(const std::vector<ComponentProperties> &list,
                              const Tree &tree,
                              const std::vector<Bundle> &bundles,
                              PackageInfo &info, std::string &error) {
  PropertiesByPath byPath;
  addByPath(list, byPath);

  for (const Bundle &bundle : bundles) {
    const auto found = byPath.find(bundle.path);

    if (found == byPath.end())
      continue;

    addBundle(bundle, *found->second, info);
    byPath.erase(found);
  }

  if (byPath.empty())
    return true;

  const std::string &path = byPath.begin()->first;

  for (const Entry &entry : tree.entries) {
    if (entry.info.path == path) {
      error = "path \"" + printablePath(path) +
              "\" is not a valid bundle component";
      return false;
    }
  }

  error = "component path \"" + printablePath(path) + "\" does not exist";
  return false;
}

} // namespace package
