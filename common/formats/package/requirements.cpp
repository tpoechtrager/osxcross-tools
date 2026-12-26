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

#include "common/formats/package/requirements.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>

#include "common/base/plist/plist.h"
#include "common/formats/package/predicate.h"

namespace package {

namespace {

// The lowest versions of macOS that know the graphics requirements and
// sysctl-requirements.
const char *const GlRendererFloor = "10.6.8";
const char *const ClDeviceFloor = "10.7";
const char *const MetalDeviceFloor = "10.14.4";
const char *const SysctlFloor = "10.10";

typedef std::array<unsigned long, 3> Version;

Version parseVersion(const std::string &text) {
  Version version = {{0, 0, 0}};
  const char *at = text.c_str();

  for (unsigned long &part : version) {
    char *end = nullptr;
    part = std::strtoul(at, &end, 10);

    if (*end != '.')
      break;

    at = end + 1;
  }

  return version;
}

// "12" and "12.0" -> "12.0.0".
std::string padVersion(std::string text) {
  for (size_t dots = std::count(text.begin(), text.end(), '.'); dots < 2;
       ++dots)
    text += ".0";

  return text;
}

std::string nextMinor(const std::string &text) {
  const Version version = parseVersion(text);
  return std::to_string(version[0]) + "." + std::to_string(version[1] + 1);
}

bool badValue(const std::string &key, std::string &error) {
  error = "unexpected value for key " + key;
  return false;
}

bool readStrings(const plist::Value &root, const char *key,
                 std::vector<std::string> &strings, std::string &error) {
  const plist::Value &value = root[key];

  if (value.type == plist::Value::NONE)
    return true;

  if (!value.isArray())
    return badValue(key, error);

  for (const plist::Value &element : value.values) {
    if (!element.isString())
      return badValue(key, error);

    strings.push_back(element.string);
  }

  return true;
}

bool readBoolean(const plist::Value &root, const char *key, bool &result,
                 std::string &error) {
  const plist::Value &value = root[key];

  if (value.type == plist::Value::NONE)
    return true;

  if (value.type != plist::Value::BOOLEAN)
    return badValue(key, error);

  result = value.boolean;
  return true;
}

bool readMemory(const plist::Value &root, std::string &ram,
                std::string &error) {
  const plist::Value &value = root["ram"];

  if (value.type == plist::Value::NONE)
    return true;

  if (value.type != plist::Value::INTEGER && value.type != plist::Value::REAL)
    return badValue("ram", error);

  char text[64];
  std::snprintf(text, sizeof(text), "%.2f",
                std::strtod(value.string.c_str(), nullptr));
  ram = text;
  return true;
}

bool readPredicate(const plist::Value &root, const char *key,
                   std::string &predicate, std::string &error) {
  const plist::Value &value = root[key];

  if (value.type == plist::Value::NONE)
    return true;

  if (!value.isString() || !formatPredicate(value.string, predicate)) {
    error = std::string("invalid predicate string for key ") + key;
    return false;
  }

  return true;
}

PlistString getOptional(const plist::Value &dictionary, const char *key) {
  const plist::Value &value = dictionary[key];
  return value.isString() ? PlistString(value.string) : PlistString();
}

bool readBundles(const plist::Value &root,
                 std::vector<RequiredBundle> &bundles, std::string &error) {
  const plist::Value &value = root["bundle"];

  if (value.type == plist::Value::NONE)
    return true;

  if (!value.isArray())
    return badValue("bundle", error);

  for (const plist::Value &element : value.values) {
    if (!element.isDict())
      return badValue("bundle", error);

    RequiredBundle bundle;
    bundle.path = getOptional(element, "path");
    bundle.shortVersion = getOptional(element, "CFBundleShortVersionString");
    bundle.version = getOptional(element, "CFBundleVersion");

    if (!element["id"].isString() || element["id"].string.empty()) {
      error = "incomplete required bundle specification for identifier "
              "\"(null)\" and path \"" +
              (bundle.path.present ? bundle.path.text : "(null)") + "\"";
      return false;
    }

    bundle.id = element["id"].string;

    if (!readBoolean(element, "search", bundle.search, error))
      return false;

    bundles.push_back(bundle);
  }

  return true;
}

// The highest of the versions that raise lower ones, or empty.
std::string getFloor(const Requirements &requirements,
                     const std::string &packageMinimum) {
  std::string floor =
      packageMinimum.empty() ? std::string() : padVersion(packageMinimum);
  const std::pair<const std::string &, const char *> graphics[] = {
      {requirements.glRenderer, GlRendererFloor},
      {requirements.clDevice, ClDeviceFloor},
      {requirements.metalDevice, MetalDeviceFloor}};

  for (const auto &requirement : graphics) {
    if (!requirement.first.empty() &&
        (floor.empty() || isLowerVersion(floor, requirement.second)))
      floor = requirement.second;
  }

  return floor;
}

} // unnamed namespace

RequirementsResult readRequirements(const std::string &data,
                                    Requirements &requirements,
                                    std::string &error) {
  plist::Value root;
  requirements = Requirements();

  if (!plist::parse(data, root) || !root.isDict())
    return REQUIREMENTS_NOT_VALID;

  return readStrings(root, "os", requirements.os, error) &&
                 readStrings(root, "arch", requirements.architectures,
                             error) &&
                 readMemory(root, requirements.ram, error) &&
                 readBoolean(root, "home", requirements.home, error) &&
                 readBundles(root, requirements.bundles, error) &&
                 readBoolean(root, "all-bundles", requirements.allBundles,
                             error) &&
                 readPredicate(root, "gl-renderer", requirements.glRenderer,
                               error) &&
                 readPredicate(root, "cl-device", requirements.clDevice,
                               error) &&
                 readPredicate(root, "metal-device", requirements.metalDevice,
                               error) &&
                 readPredicate(root, "sysctl-requirements",
                               requirements.sysctl, error) &&
                 readBoolean(root, "single-graphics-device",
                             requirements.singleGraphicsDevice, error)
             ? REQUIREMENTS_OK
             : REQUIREMENTS_BAD_VALUE;
}

bool isLowerVersion(const std::string &a, const std::string &b) {
  return parseVersion(a) < parseVersion(b);
}

OsRanges makeOsRanges(const Requirements &requirements,
                      const std::string &componentMinimum,
                      const std::string &packageMinimum) {
  OsRanges result;
  std::vector<std::string> values = requirements.os;

  if (!componentMinimum.empty())
    values.push_back(componentMinimum);

  result.fromFloorsOnly = values.empty() && packageMinimum.empty() &&
                          requirements.bundles.empty();
  const std::string floor = getFloor(requirements, packageMinimum);

  if (values.empty() && !floor.empty())
    values.push_back(floor);

  for (std::string &value : values) {
    if (!floor.empty() && isLowerVersion(value, floor))
      value = floor;
  }

  if (!requirements.sysctl.empty())
    values.erase(std::remove_if(values.begin(), values.end(),
                                [](const std::string &value) {
                                  return isLowerVersion(value, SysctlFloor);
                                }),
                 values.end());

  std::stable_sort(values.begin(), values.end(), isLowerVersion);
  values.erase(std::unique(values.begin(), values.end(),
                           [](const std::string &a, const std::string &b) {
                             return parseVersion(a) == parseVersion(b);
                           }),
               values.end());

  if (values.empty())
    return result;

  result.ranges.push_back({values.back(), std::string()});
  values.pop_back();

  for (const std::string &value : values) {
    if (value.find('.') == std::string::npos)
      result.ignored.push_back(value);
    else
      result.ranges.push_back({value, nextMinor(value)});
  }

  return result;
}

} // namespace package
