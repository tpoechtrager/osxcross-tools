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

#include "exporting/options.h"

#include <algorithm>

namespace exporting {

namespace {

const struct {
  const char *name;
  Method method;
  bool iOS;
  bool macOS;
} Methods[] = {
    {"app-store-connect", APP_STORE_CONNECT, true, true},
    {"release-testing", RELEASE_TESTING, true, false},
    {"enterprise", ENTERPRISE, true, false},
    {"debugging", DEBUGGING, true, true},
    {"developer-id", DEVELOPER_ID, false, true},
    {"mac-application", MAC_APPLICATION, false, true},
    {"validation", VALIDATION, true, true},
};

const char *getTypeName(plist::Value::Type type) {
  switch (type) {
  case plist::Value::BOOLEAN:
    return "a boolean";
  case plist::Value::STRING:
    return "a string";
  case plist::Value::INTEGER:
  case plist::Value::REAL:
    return "a number";
  case plist::Value::ARRAY:
    return "an array";
  case plist::Value::DICT:
    return "a dictionary";
  default:
    return "another value";
  }
}

bool checkType(const std::string &key, const plist::Value &value,
               plist::Value::Type type, std::string &error) {
  if (value.type == type)
    return true;

  const char *const wanted = type == plist::Value::STRING    ? "String"
                             : type == plist::Value::BOOLEAN ? "Bool"
                                                             : "Dictionary";
  error = "Failed to decode \"" + key + "\". Expected to decode " + wanted +
          " but found " + getTypeName(value.type) + " instead.";
  return false;
}

bool setMethod(const std::string &given, bool macOS, ExportOptions &options,
               std::vector<std::string> &warnings, std::string &error) {
  std::string name = given;

  if (name == "app-store")
    name = "app-store-connect";
  else if (name == "development")
    name = "debugging";
  else if (name == "ad-hoc" && !macOS)
    name = "release-testing";

  std::string expected;

  for (const auto &method : Methods) {
    if (!(macOS ? method.macOS : method.iOS))
      continue;

    if (name == method.name) {
      options.method = method.method;
      options.methodName = name;

      if (name != given)
        warnings.push_back("Command line name \"" + given +
                           "\" is deprecated. Use \"" + name +
                           "\" instead.");

      return true;
    }

    expected += (expected.empty() ? "" : ", ") + std::string(method.name);
  }

  error = "exportOptionsPlist error for key \"method\" expected one {" +
          expected + "} but found " + given;
  return false;
}

bool readManifest(const plist::Value &value, ExportOptions &options,
                  std::string &error) {
  if (!checkType("manifest", value, plist::Value::DICT, error))
    return false;

  const struct {
    const char *key;
    std::string *url;
  } keys[] = {{"appURL", &options.appURL},
              {"displayImageURL", &options.displayImageURL},
              {"fullSizeImageURL", &options.fullSizeImageURL}};

  for (const auto &key : keys) {
    const plist::Value &url = value[key.key];

    if (url.type == plist::Value::NONE) {
      error = std::string("Failed to decode \"manifest\": the key \"") +
              key.key + "\" is missing.";
      return false;
    }

    if (!checkType(key.key, url, plist::Value::STRING, error))
      return false;

    *key.url = url.string;
  }

  options.hasManifest = true;
  return true;
}

// The keys whose values are strings, and the member for each.
std::string *getString(const std::string &key, ExportOptions &options) {
  if (key == "signingCertificate")
    return &options.signingCertificate;
  if (key == "installerSigningCertificate")
    return &options.installerCertificate;
  if (key == "teamID")
    return &options.teamID;
  if (key == "iCloudContainerEnvironment")
    return &options.iCloudEnvironment;
  return nullptr;
}

bool readValue(const std::string &key, const plist::Value &value,
               ExportOptions &options, std::vector<std::string> &warnings,
               std::string &error) {
  if (std::string *const text = getString(key, options)) {
    if (!checkType(key, value, plist::Value::STRING, error))
      return false;

    *text = value.string;
    return true;
  }

  if (key == "destination" || key == "signingStyle" || key == "thinning") {
    if (!checkType(key, value, plist::Value::STRING, error))
      return false;

    const std::string only = key == "destination"    ? "export"
                             : key == "signingStyle" ? "manual"
                                                     : "<none>";

    if (value.string != only) {
      error = "exportOptionsPlist error for key \"" + key + "\": only \"" +
              only + "\" is supported, not \"" + value.string + "\"." +
              (key == "thinning"
                   ? ""
                   : " Nothing is sent to or loaded from Apple.");
      return false;
    }

    return true;
  }

  if (key == "stripSwiftSymbols" || key == "uploadSymbols" ||
      key == "manageAppVersionAndBuildNumber" ||
      key == "testFlightInternalTestingOnly" ||
      key == "generateAppStoreInformation") {
    if (!checkType(key, value, plist::Value::BOOLEAN, error))
      return false;

    if (key == "stripSwiftSymbols")
      options.stripSwiftSymbols = value.boolean;
    else if (key == "uploadSymbols")
      options.uploadSymbols = value.boolean;
    else if (value.boolean && key == "manageAppVersionAndBuildNumber")
      warnings.push_back(key + " has no effect, the version stays as it is");
    else if (value.boolean) {
      error = "exportOptionsPlist error for key \"" + key +
              "\": not supported.";
      return false;
    }

    return true;
  }

  if (key == "provisioningProfiles") {
    if (!checkType(key, value, plist::Value::DICT, error))
      return false;

    for (size_t i = 0; i < value.size(); ++i) {
      if (!checkType(value.keys[i], value.values[i], plist::Value::STRING,
                     error))
        return false;

      options.profiles[value.keys[i]] = value.values[i].string;
    }

    return true;
  }

  if (key == "manifest")
    return readManifest(value, options, error);

  if (key == "onDemandResourcesAssetPacksBaseURL" ||
      key == "embedOnDemandResourcesAssetPacksInBundle" ||
      key == "distributionBundleIdentifier") {
    error = "exportOptionsPlist error for key \"" + key + "\": not supported.";
    return false;
  }

  if (key != "method")
    warnings.push_back("exportOptionsPlist: the key \"" + key +
                       "\" has no effect");

  return true;
}

} // unnamed namespace

bool isAppStore(Method method) {
  return method == APP_STORE_CONNECT || method == VALIDATION;
}

bool makesPackage(Method method, bool macOS) {
  return macOS && isAppStore(method);
}

bool parseExportOptions(const plist::Value &plist, bool macOS,
                        ExportOptions &options,
                        std::vector<std::string> &warnings,
                        std::string &error) {
  options = ExportOptions();

  if (!plist.isDict()) {
    error = "the property list is not a dictionary";
    return false;
  }

  const plist::Value &method = plist["method"];
  std::string name = "debugging";

  if (method.type != plist::Value::NONE) {
    if (!checkType("method", method, plist::Value::STRING, error))
      return false;

    name = method.string;
  }

  if (!setMethod(name, macOS, options, warnings, error))
    return false;

  for (size_t i = 0; i < plist.size(); ++i) {
    if (!readValue(plist.keys[i], plist.values[i], options, warnings, error))
      return false;
  }

  if (options.hasManifest && (macOS || isAppStore(options.method))) {
    error = "exportOptionsPlist error for key \"manifest\": not for this "
            "method or platform.";
    return false;
  }

  if (!options.installerCertificate.empty() &&
      !makesPackage(options.method, macOS)) {
    error = "exportOptionsPlist error for key "
            "\"installerSigningCertificate\": only for a macOS app for the "
            "App Store.";
    return false;
  }

  if (!options.iCloudEnvironment.empty() &&
      options.iCloudEnvironment != "Development" &&
      options.iCloudEnvironment != "Production") {
    error = "exportOptionsPlist error for key "
            "\"iCloudContainerEnvironment\" expected one {Development, "
            "Production} but found " +
            options.iCloudEnvironment;
    return false;
  }

  return true;
}

} // namespace exporting
