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

#include "exporting/sign.h"

#include <algorithm>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/profile/match.h"
#include "common/crypto/x509/x509.h"
#include "exporting/tree.h"
#include "signing/entitlements.h"
#include "signing/identity.h"
#include "signing/profile-store.h"

namespace exporting {

namespace {

struct Item {
  Item() : provisioned(false) {}

  Unit unit;
  Signature old;
  BundleInfo info; // of provisionable units
  bool provisioned;
  profile::Profile profile;
  std::string identity;
  plist::Value entitlements;
};

std::string getDefaultSelector(Method method) {
  switch (method) {
  case DEVELOPER_ID:
    return "Developer ID Application";
  case DEBUGGING:
  case MAC_APPLICATION:
    return "Apple Development";
  default:
    return "Apple Distribution";
  }
}

bool allowsAdHoc(Method method) {
  return method == DEBUGGING || method == RELEASE_TESTING ||
         method == MAC_APPLICATION;
}

bool fitsMethod(profile::Type type, Method method) {
  switch (method) {
  case DEBUGGING:
    return type == profile::DEVELOPMENT;
  case RELEASE_TESTING:
    return type == profile::ADHOC;
  case ENTERPRISE:
    return type == profile::ENTERPRISE;
  case APP_STORE_CONNECT:
  case VALIDATION:
    return type == profile::APPSTORE;
  case DEVELOPER_ID:
    return type == profile::DEVELOPER_ID;
  case MAC_APPLICATION:
    break;
  }

  return true;
}

profile::Type getWantedType(Method method) {
  switch (method) {
  case RELEASE_TESTING:
    return profile::ADHOC;
  case ENTERPRISE:
    return profile::ENTERPRISE;
  case APP_STORE_CONNECT:
  case VALIDATION:
    return profile::APPSTORE;
  case DEVELOPER_ID:
    return profile::DEVELOPER_ID;
  default:
    return profile::DEVELOPMENT;
  }
}

bool needsProfile(const Item &item, const std::string &team) {
  const plist::Value &entitlements = item.old.entitlements;

  for (size_t i = 0; i < entitlements.size(); ++i) {
    if (profile::needsProfile(entitlements.keys[i], entitlements.values[i],
                              /*macOS=*/true, team))
      return true;
  }

  return false;
}

class Signer {
public:
  Signer(const SignRequest &r, SignResult &s, std::string &e)
      : request(r), result(s), error(e),
        codesign(r.codesign, r.work),
        macOS(r.archive.info.macOS) {}

  bool sign() {
    return readItems() && findTeam() && resolve() && change() && signItems() &&
           checkResult();
  }

private:
  const SignRequest &request;
  SignResult &result;
  std::string &error;
  Codesign codesign;
  const bool macOS;
  std::vector<Item> items; // the app last
  std::string selector;

  bool fail(const std::string &message) {
    error = message;
    return false;
  }

  std::string getName(const Item &item) const {
    return util::getBaseName(item.unit.path);
  }

  // The signatures of the archive, which are checked before their
  // entitlements are believed.
  bool readItems() {
    std::vector<Unit> units;

    if (!findUnits(request.app, units, error))
      return false;

    for (const Unit &unit : units) {
      Item item;
      item.unit = unit;

      if (unit.provisionable && !readBundle(unit.path, item.info, error))
        return false;

      if (!codesign.read(unit.path, item.old, error) ||
          (item.old.isSigned &&
           !codesign.verify(unit.path, /*deep=*/false, error)))
        return false;

      items.push_back(item);
    }

    return true;
  }

  bool findTeam() {
    const Item &app = items.back();
    result.team = !request.options.teamID.empty() ? request.options.teamID
                  : !app.old.team.empty()         ? app.old.team
                                                  : request.archive.team;
    return result.team.empty() ? fail("No Team Found in Archive") : true;
  }

  // The value of provisioningProfiles for a unit.
  bool findMapping(const Item &item, std::set<std::string> &used,
                   std::string &value) {
    std::string path = request.archive.relative;

    if (!item.unit.relative.empty())
      path += "/" + item.unit.relative;

    value.clear();

    for (const std::string &key : {item.info.bundleID, path}) {
      const auto found = request.options.profiles.find(key);

      if (found == request.options.profiles.end())
        continue;

      if (!value.empty() && value != found->second)
        return fail("provisioningProfiles has two profiles for " +
                    getName(item));

      value = found->second;
      used.insert(key);
    }

    return true;
  }

  bool selectProfile(Item &item, const signing::ProfileStore &store,
                     const std::string &name) {
    const Method method = request.options.method;
    signing::ProfileStore typed;
    typed.rejected = store.rejected;

    for (const profile::Profile &candidate : store.profiles) {
      if (fitsMethod(profile::getType(candidate), method))
        typed.profiles.push_back(candidate);
    }

    signing::ProfileRequest wanted;
    wanted.specifier = name;
    wanted.sdkPlatform = item.info.sdkPlatform;
    wanted.bundleID = item.info.bundleID;
    wanted.team = result.team;
    wanted.now = request.now;
    std::string reason;

    if (signing::selectProfile(typed, wanted, item.profile, reason) ==
        signing::PROFILE_FOUND) {
      item.provisioned = true;
      return true;
    }

    return fail("No \"" +
                profile::getTypeName(getWantedType(method), macOS) +
                "\" profiles for team '" + result.team + "' matching '" +
                name + "' are installed.\n" + reason);
  }

  bool resolveProfiles() {
    signing::ProfileStore store;

    if (!signing::loadProfiles(request.profilePaths, request.profileDirs,
                               request.trust, request.now, store, error))
      return false;

    std::set<std::string> used;
    std::string missing;

    for (Item &item : items) {
      if (!item.unit.provisionable)
        continue;

      std::string name;

      if (!findMapping(item, used, name))
        return false;

      const bool app = !util::endsWith(item.unit.path, ".xpc");
      const bool needed =
          macOS ? needsProfile(item, result.team) ||
                      (app && isAppStore(request.options.method))
                : app || needsProfile(item, result.team);

      if (selector == "-") {
        // Ad hoc signatures authorize nothing.
        if (!macOS && item.old.entitlements.size() > 0)
          missing += "\"" + getName(item) +
                     "\" requires a provisioning profile.\n";
      } else if (!name.empty()) {
        if (!selectProfile(item, store, name))
          return false;
      } else if (needed) {
        missing +=
            "\"" + getName(item) + "\" requires a provisioning profile.\n";
      }
    }

    if (!missing.empty()) {
      missing.pop_back();
      return fail(missing);
    }

    for (const auto &mapping : request.options.profiles) {
      if (!used.count(mapping.first))
        return fail("provisioningProfiles names '" + mapping.first +
                    "', which is no app or extension of the archive.");
    }

    return true;
  }

  bool resolve() {
    const Method method = request.options.method;
    selector = request.options.signingCertificate.empty()
                   ? getDefaultSelector(method)
                   : request.options.signingCertificate;

    if (selector == "-" && !allowsAdHoc(method))
      return fail("The method \"" + request.options.methodName +
                  "\" needs a certificate, not an ad hoc signature.");

    if (!resolveProfiles())
      return false;

    for (Item &item : items) {
      item.identity = selector;

      if (item.provisioned && selector != "-") {
        signing::IdentityRequest identity;
        identity.selector = selector;
        identity.keychains = request.keychains;
        identity.profile = &item.profile;
        identity.macOS = macOS;

        if (!signing::resolveIdentity(identity, item.identity, error))
          return false;
      }

      if (!resolveEntitlements(item))
        return false;
    }

    return true;
  }

  bool resolveEntitlements(Item &item) {
    item.entitlements = plist::makeDict();

    if (item.unit.provisionable) {
      signing::ExportEntitlements options;
      options.bundleID = item.info.bundleID;
      options.team = result.team;
      options.macOS = macOS;
      options.debugging = request.options.method == DEBUGGING;
      options.appStore = isAppStore(request.options.method);
      options.iCloudEnvironment = request.options.iCloudEnvironment;

      // An ad hoc signature has none that need a profile (see above).
      if (selector == "-" && !item.provisioned) {
        item.entitlements = item.old.entitlements;

        if (!options.debugging)
          item.entitlements.remove("com.apple.security.get-task-allow");

        return true;
      }

      if (!signing::getExportEntitlements(
              item.provisioned ? &item.profile : nullptr, options,
              item.old.entitlements, item.entitlements, error)) {
        error = getName(item) + ": " + error;
        return false;
      }

      return true;
    }

    // A helper keeps its entitlements; it cannot have a profile.
    item.entitlements = item.old.entitlements;

    if (request.options.method != DEBUGGING)
      item.entitlements.remove("com.apple.security.get-task-allow");

    if (macOS ? needsProfile(item, result.team) : item.entitlements.size() > 0)
      return fail(getName(item) + " has entitlements that need a "
                                  "provisioning profile, which a single "
                                  "program cannot have.");

    return true;
  }

  // Removes every profile and Swift symbols, and embeds the new profiles.
  bool change() {
    for (const Item &item : items) {
      const std::string name = getName(item);

      if (util::startsWith(name, "libswift") &&
          util::endsWith(name, ".dylib")) {
        if (isAppStore(request.options.method))
          return fail("The archive embeds the Swift library " + name +
                      ". SwiftSupport for the App Store is not written.");

        std::string output;

        if (request.options.stripSwiftSymbols &&
            !runTool({"xcrun", "strip", "-ST", item.unit.path}, output))
          return fail("strip failed: " + output);
      }

      if (!item.unit.bundle)
        continue;

      const std::string content =
          util::isDirectory(util::joinPath(item.unit.path, "Contents"))
              ? util::joinPath(item.unit.path, "Contents")
              : item.unit.path;

      for (const char *file :
           {"embedded.mobileprovision", "embedded.provisionprofile"}) {
        const std::string path = util::joinPath(content, file);

        if (util::pathExists(path) && !util::removeTree(path))
          return fail("unable to remove " + path);
      }

      if (item.provisioned &&
          !util::writeFile(util::joinPath(content, macOS
                                              ? "embedded.provisionprofile"
                                              : "embedded.mobileprovision"),
                           item.profile.data))
        return fail("unable to write the profile into " + item.unit.path);
    }

    return true;
  }

  bool signItems() {
    const bool developerID = request.options.method == DEVELOPER_ID;

    for (size_t i = 0; i < items.size(); ++i) {
      const Item &item = items[i];
      std::vector<std::string> args = {
          "--force", "--sign", item.identity, "--generate-entitlement-der",
          "--preserve-metadata=identifier,flags,runtime,launch-constraints,"
          "library-constraints",
          "--strip-disallowed-xattrs"};

      for (const std::string &keychain : request.keychains)
        args.insert(args.end(), {"--keychain", keychain});

      if (item.entitlements.size() > 0) {
        const std::string file = util::joinPath(
            request.work, "entitlements-" + std::to_string(i) + ".plist");

        if (!util::writeFile(
                file, util::toBytes(plist::writeXML(item.entitlements))))
          return fail("unable to write " + file);

        args.insert(args.end(), {"--entitlements", file});
      }

      // Without the option, codesign asks Apple for the timestamp of a
      // Developer ID signature.
      if (!developerID || !request.timestamps)
        args.push_back("--timestamp=none");

      args.push_back(item.unit.path);

      if (!codesign.run(args, error))
        return false;

      if (developerID && item.unit.provisionable && !item.old.hardenedRuntime)
        result.warnings.push_back(
            getName(item) + " was not signed with the hardened runtime, "
                            "which notarization requires");
    }

    return true;
  }

  static bool isEqual(const plist::Value &a, const plist::Value &b) {
    if (a.type != b.type)
      return false;

    if (a.type == plist::Value::DICT) {
      if (a.size() != b.size())
        return false;

      for (size_t i = 0; i < a.size(); ++i) {
        if (!isEqual(a.values[i], b[a.keys[i].c_str()]))
          return false;
      }

      return true;
    }

    plist::Value left = plist::makeDict();
    plist::Value right = plist::makeDict();
    left.set("v", a);
    right.set("v", b);
    return plist::writeXML(left) == plist::writeXML(right);
  }

  // codesign writes a team only for certificates of Apple's; for others, it
  // is the organizational unit of the certificate.
  static std::string getTeam(const Signature &signature) {
    x509::Certificate certificate;
    std::string error;

    if (!signature.team.empty() ||
        !x509::parseCertificate(signature.certificate, certificate, error))
      return signature.team;

    const auto unit = certificate.subject.find("OU");
    return unit == certificate.subject.end() ? std::string() : unit->second;
  }

  // codesign --verify does not say whether the profile fits what was
  // signed, so that is compared here.
  bool checkResult() {
    const std::string &app = items.back().unit.path;

    if (!codesign.verify(app, /*deep=*/true, error))
      return false;

    for (const Item &item : items) {
      if (!item.unit.provisionable)
        continue;

      SignedProduct product;
      product.path = item.unit.path;
      product.info = item.info;
      product.provisioned = item.provisioned;
      product.profile = item.profile;
      product.entitlements = item.entitlements;

      if (!codesign.read(item.unit.path, product.signature, error))
        return false;

      const Signature &signature = product.signature;
      const std::string name = getName(item);

      if (!signature.isSigned ||
          !isEqual(signature.entitlements, item.entitlements))
        return fail(name + ": the signature does not have the entitlements "
                           "that were asked for");

      const std::string team = getTeam(signature);

      if (selector != "-" && team != result.team)
        return fail(name + " was signed by team '" + team + "', not '" +
                    result.team + "'");

      if (item.provisioned) {
        if (signature.identifier != item.info.bundleID)
          return fail(name + ": the signature's identifier '" +
                      signature.identifier + "' is not the bundle "
                      "identifier");

        const std::vector<util::Bytes> &allowed = item.profile.certificates;

        if (std::find(allowed.begin(), allowed.end(),
                      signature.certificate) == allowed.end())
          return fail(name + " was signed with a certificate that the "
                             "provisioning profile does not have");

        util::Bytes embedded;
        const std::string content =
            macOS ? util::joinPath(item.unit.path, "Contents")
                  : item.unit.path;

        if (!util::readFile(
                util::joinPath(content, macOS ? "embedded.provisionprofile"
                                              : "embedded.mobileprovision"),
                embedded) ||
            embedded != item.profile.data)
          return fail(name + ": the embedded profile is not the chosen one");
      }

      result.products.push_back(product);
    }

    return true;
  }
};

} // unnamed namespace

bool signApp(const SignRequest &request, SignResult &result,
             std::string &error) {
  result = SignResult();
  return Signer(request, result, error).sign();
}

} // namespace exporting
