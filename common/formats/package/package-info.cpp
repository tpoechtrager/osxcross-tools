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

#include "common/formats/package/package-info.h"

#include "common/base/util/text.h"
#include "common/base/xml/element.h"
#include "common/base/xml/writer.h"

namespace package {

namespace {

const size_t MaxDepth = 16;
const size_t MaxElements = 1000000;

xml::Element element(const std::string &name) {
  xml::Element result;
  result.name = name;
  return result;
}

void set(xml::Element &target, const char *name, const std::string &value) {
  target.attributes.push_back(std::make_pair(name, value));
}

// The list <name> of <bundle id="..."/>, also an empty one.
void addList(xml::Element &root, const char *name,
             const std::vector<std::string> &ids) {
  xml::Element list = element(name);

  for (const std::string &id : ids) {
    xml::Element bundle = element("bundle");
    set(bundle, "id", id);
    list.children.push_back(std::move(bundle));
  }

  root.children.push_back(std::move(list));
}

void addScripts(xml::Element &scripts, const char *name,
                const std::vector<PackageScript> &list) {
  for (const PackageScript &script : list) {
    xml::Element child = element(name);
    set(child, "file", script.file);

    if (!script.componentId.empty())
      set(child, "component-id", script.componentId);

    set(child, "timeout", script.timeout);
    scripts.children.push_back(std::move(child));
  }
}

bool isText(const xml::Element &element) {
  for (const auto &attribute : element.attributes)
    if (!util::isUTF8(attribute.second))
      return false;

  for (const xml::Element &child : element.children)
    if (!isText(child))
      return false;

  return true;
}

std::string get(const xml::Element &element, const char *name) {
  std::string value;
  element.attribute(name, value);
  return value;
}

bool getNumber(const xml::Element &element, const char *name,
               uint64_t &number) {
  const std::string text = get(element, name);

  if (text.empty() || text.size() > 19 ||
      text.find_first_not_of("0123456789") != std::string::npos)
    return false;

  number = std::stoull(text);
  return true;
}

std::vector<std::string> getList(const xml::Element &root, const char *name) {
  std::vector<std::string> ids;

  for (const xml::Element *list : root.findChildren(name))
    for (const xml::Element *bundle : list->findChildren("bundle"))
      ids.push_back(get(*bundle, "id"));

  return ids;
}

PlistString getOptional(const xml::Element &element, const char *name) {
  std::string value;
  return element.attribute(name, value) ? PlistString(value) : PlistString();
}

std::vector<PackageScript> getScripts(const xml::Element &root,
                                      const char *name) {
  std::vector<PackageScript> list;

  for (const xml::Element *scripts : root.findChildren("scripts"))
    for (const xml::Element *script : scripts->findChildren(name))
      list.push_back({get(*script, "file"), get(*script, "component-id"),
                      get(*script, "timeout")});

  return list;
}

} // unnamed namespace

bool writePackageInfo(const PackageInfo &info, std::string &document,
                      std::string &error) {
  xml::Element root = element("pkg-info");
  set(root, "overwrite-permissions", "true");
  set(root, "relocatable", "false");
  set(root, "identifier", info.identifier);
  set(root, "postinstall-action", "none");
  set(root, "version", info.version);
  set(root, "format-version", "2");
  set(root, "generator-version", info.generatorVersion);

  if (!info.contentType.empty())
    set(root, "content-type", info.contentType);

  if (info.hasInstallLocation)
    set(root, "install-location", info.installLocation);

  set(root, "auth", info.auth);

  if (info.preserveXattr)
    set(root, "preserve-xattr", "true");

  if (!info.minimumSystemVersion.empty())
    set(root, "minimumSystemVersion", info.minimumSystemVersion);

  if (info.hasPayload || info.largeSegmented) {
    xml::Element payload = element("payload");

    if (info.largeSegmented)
      set(payload, "large-segmented", "true");

    if (info.hasPayload) {
      set(payload, "numberOfFiles", std::to_string(info.numberOfFiles));
      set(payload, "installKBytes", std::to_string(info.installKBytes));
    }

    root.children.push_back(std::move(payload));
  }

  for (const BundleRecord &record : info.bundles) {
    xml::Element bundle = element("bundle");
    set(bundle, "path", record.path);
    set(bundle, "id", record.id);

    if (record.shortVersion.present)
      set(bundle, "CFBundleShortVersionString", record.shortVersion.text);

    if (record.version.present)
      set(bundle, "CFBundleVersion", record.version.text);

    root.children.push_back(std::move(bundle));
  }

  addList(root, "bundle-version", info.bundleVersion);
  addList(root, "upgrade-bundle", info.upgradeBundle);
  addList(root, "update-bundle", info.updateBundle);
  addList(root, "atomic-update-bundle", info.atomicUpdateBundle);
  addList(root, "strict-identifier", info.strictIdentifier);
  addList(root, "relocate", info.relocate);

  if (!info.previousBundleNames.empty()) {
    xml::Element list = element("previous-bundle-name");

    for (const PreviousBundleName &previous : info.previousBundleNames) {
      xml::Element bundle = element("bundle");
      set(bundle, "id", previous.id);
      set(bundle, "name", previous.name);
      list.children.push_back(std::move(bundle));
    }

    root.children.push_back(std::move(list));
  }

  if (!info.preinstall.empty() || !info.postinstall.empty()) {
    xml::Element scripts = element("scripts");
    addScripts(scripts, "preinstall", info.preinstall);
    addScripts(scripts, "postinstall", info.postinstall);
    root.children.push_back(std::move(scripts));
  }

  if (!isText(root)) {
    error = "a value of the PackageInfo is not UTF-8 text";
    return false;
  }

  xml::WriteSettings settings;
  settings.indent = "    ";
  settings.declaration = false;
  std::string text = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";

  if (!xml::write(root, settings, text, error)) {
    error = "cannot write the PackageInfo: " + error;
    return false;
  }

  // Apple ends the file without a line feed.
  text.pop_back();

  if (text.size() > MaxPackageInfoSize) {
    error = "the PackageInfo would have more than " +
            std::to_string(MaxPackageInfoSize) + " bytes";
    return false;
  }

  document.swap(text);
  return true;
}

bool readPackageInfo(const std::vector<uint8_t> &document, PackageInfo &info,
                     std::string &error) {
  xml::Settings settings;
  settings.maxDepth = MaxDepth;
  settings.maxElements = MaxElements;
  xml::Element root;
  xml::Error parseError;

  if (document.size() > MaxPackageInfoSize ||
      !xml::parse(reinterpret_cast<const char *>(document.data()),
                  document.size(), settings, root, parseError) ||
      root.name != "pkg-info") {
    error = "the PackageInfo is not a <pkg-info> document";
    return false;
  }

  PackageInfo result;
  result.identifier = get(root, "identifier");
  result.version = get(root, "version");
  result.hasInstallLocation =
      root.attribute("install-location", result.installLocation);
  result.generatorVersion = get(root, "generator-version");
  result.contentType = get(root, "content-type");
  result.auth = get(root, "auth");
  result.minimumSystemVersion = get(root, "minimumSystemVersion");

  if (const xml::Element *payload = root.findChild("payload")) {
    std::string ignored;
    result.largeSegmented = get(*payload, "large-segmented") == "true";
    // A large package without payload has the element without sizes.
    result.hasPayload = !result.largeSegmented ||
                        payload->attribute("numberOfFiles", ignored) ||
                        payload->attribute("installKBytes", ignored);

    if (result.hasPayload &&
        (!getNumber(*payload, "numberOfFiles", result.numberOfFiles) ||
         !getNumber(*payload, "installKBytes", result.installKBytes))) {
      error = "the PackageInfo has a <payload> without its sizes";
      return false;
    }
  }

  for (const xml::Element *bundle : root.findChildren("bundle"))
    result.bundles.push_back(
        {get(*bundle, "path"), get(*bundle, "id"),
         getOptional(*bundle, "CFBundleShortVersionString"),
         getOptional(*bundle, "CFBundleVersion")});

  result.bundleVersion = getList(root, "bundle-version");
  result.upgradeBundle = getList(root, "upgrade-bundle");
  result.updateBundle = getList(root, "update-bundle");
  result.atomicUpdateBundle = getList(root, "atomic-update-bundle");
  result.strictIdentifier = getList(root, "strict-identifier");
  result.relocate = getList(root, "relocate");

  for (const xml::Element *list : root.findChildren("previous-bundle-name"))
    for (const xml::Element *bundle : list->findChildren("bundle"))
      result.previousBundleNames.push_back(
          {get(*bundle, "id"), get(*bundle, "name")});

  result.preinstall = getScripts(root, "preinstall");
  result.postinstall = getScripts(root, "postinstall");
  info = result;
  return true;
}

} // namespace package
