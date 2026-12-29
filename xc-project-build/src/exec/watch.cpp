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
#include "exec/watch.h"

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exec {
namespace {

bool readInfoPlist(const std::string &bundle, plist::Value &info) {
  util::Bytes data;
  return util::readFile(util::joinPath(bundle, "Info.plist"), data) &&
         plist::parse(util::toString(data), info) && info.isDict();
}

std::string getAttribute(plist::Value &info) {
  return info["NSExtension"]["NSExtensionAttributes"]["WKAppBundleIdentifier"]
      .string;
}

bool isWatchExtension(plist::Value &info) {
  return info["NSExtension"]["NSExtensionPointIdentifier"].string ==
         "com.apple.watchkit";
}

// The WatchKit extensions of a watch app.
std::vector<plist::Value> findExtensions(const std::string &bundle) {
  const std::string dir = util::joinPath(bundle, "PlugIns");
  std::vector<std::string> names;
  std::vector<plist::Value> found;

  if (!util::listDirectory(dir, names))
    return found;

  for (const std::string &name : names) {
    plist::Value info;

    if (readInfoPlist(util::joinPath(dir, name), info) &&
        isWatchExtension(info))
      found.push_back(info);
  }

  return found;
}

bool checkWatchApp(const std::string &bundle, plist::Value &info,
                   plist::Value &parent, std::string &error) {
  const std::string companion =
      info["WKCompanionAppBundleIdentifier"].string;
  const std::string identifier = info["CFBundleIdentifier"].string;
  const bool standalone = parent["ITSWatchOnlyContainer"].boolean;
  std::vector<plist::Value> extensions = findExtensions(bundle);

  if (standalone) {
    for (plist::Value &extension : extensions) {
      if (!extension["WKWatchOnly"].boolean) {
        error = "The WKWatchOnly key must be present in your WatchKit "
                "extension's Info.plist and set to YES in order to mark it as "
                "a standalone WatchKit app.";
        return false;
      }
    }

    if (info["WKCompanionAppBundleIdentifier"].type != plist::Value::NONE) {
      error = "The WKCompanionAppBundleIdentifier key in your WatchKit app's "
              "Info.plist must not be present for standalone WatchKit apps.";
      return false;
    }
  } else if (companion != parent["CFBundleIdentifier"].string) {
    error = "The value of WKCompanionAppBundleIdentifier in your WatchKit "
            "app's Info.plist \"" +
            companion +
            "\" does not match the bundle identifier of your companion app "
            "\"" +
            parent["CFBundleIdentifier"].string + "\".";
    return false;
  }

  for (plist::Value &extension : extensions) {
    if (getAttribute(extension) == identifier)
      return true;
  }

  error = "WatchKit App doesn't contain any WatchKit Extensions whose "
          "WKAppBundleIdentifier matches \"" +
          identifier + "\".";
  return false;
}

} // unnamed namespace

bool runValidateEmbeddedBinary(const std::vector<std::string> &args,
                               std::string &error) {
  plist::Value info;
  plist::Value parent;
  util::Bytes data;

  if (args.size() != 3 || !readInfoPlist(args[1], info) ||
      !util::readFile(args[2], data) ||
      !plist::parse(util::toString(data), parent) || !parent.isDict()) {
    error = "unable to read the property lists of the embedded bundle and "
            "its app";
    return false;
  }

  const bool app = info["WKWatchKitApp"].boolean;

  if (!app && !isWatchExtension(info))
    return true;

  if (!util::startsWith(info["CFBundleIdentifier"].string,
                        parent["CFBundleIdentifier"].string + ".")) {
    error = "Embedded binary's bundle identifier is not prefixed with the "
            "parent app's bundle identifier.";
    return false;
  }

  return !app || checkWatchApp(args[1], info, parent, error);
}

} // namespace exec
