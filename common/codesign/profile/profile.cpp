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

#include "common/codesign/profile/profile.h"

#include <algorithm>
#include <cstdio>
#include <set>

#include "common/base/util/civil-time.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/identity/apple-certificates.h"
#include "common/crypto/trust/chain.h"
#include "common/crypto/x509/x509.h"

namespace profile {
namespace {

const char *const IPhoneSigner =
    "Apple iPhone OS Provisioning Profile Signing";
const char *const IPhoneIssuer = "Apple iPhone Certification Authority";
const char *const OIDWWDR = "1.2.840.113635.100.6.2.1";
const char *const OIDMacProfileSigner = "1.2.840.113635.100.4.11";
const char *const OIDMacProfileSignerCPS = "1.2.840.113635.4.11";
// Apple marks some extensions as critical.
const char *const AppleArc = "1.2.840.113635";

bool fail(const std::string &message, std::string &error) {
  error = message;
  return false;
}

// The path of the signer to one of the roots, if it has the length of
// Apple's policies.
bool buildPath(const cms::SignedData &data, const TrustSettings &settings,
               trust::Policy policy, std::vector<x509::Certificate> &path,
               std::string &error) {
  policy.knownExtensionArc = AppleArc;

  if (!trust::verifyChain(data.chain.front(), data.certificates,
                          settings.roots, policy, path, error))
    return false;

  if (path.size() != 3)
    return fail("the chain does not have three certificates", error);

  return true;
}

bool checkSigner(const cms::SignedData &data, const TrustSettings &settings,
                 int64_t created, std::string &error) {
  const x509::Certificate &signer = data.chain.front();
  std::vector<x509::Certificate> path;
  std::string reason;

  // The two policies are tried independently of each other.
  if (signer.commonName == IPhoneSigner) {
    trust::Policy policy;
    policy.ignoreValidity = true;

    if (buildPath(data, settings, policy, path, reason) &&
        path[1].commonName == IPhoneIssuer)
      return true;
  }

  if (signer.extensions.count(OIDMacProfileSigner) ||
      signer.extensions.count(OIDMacProfileSignerCPS)) {
    trust::Policy policy;
    policy.time = created;
    policy.requireKeyUsage = true;
    policy.intermediateExtensions.push_back(OIDWWDR);

    if (buildPath(data, settings, policy, path, reason))
      return true;
  }

  error = "the signer \"" + signer.commonName + "\", issued by \"" +
          x509::getCommonName(signer.issuer) +
          "\", is not one of Apple's for provisioning profiles";

  if (!reason.empty())
    error += " (" + reason + ")";

  return false;
}

// A date of the XML property list, "2026-12-27T08:00:00Z".
bool parseDate(const plist::Value &value, int64_t &seconds) {
  util::CivilTime time = util::CivilTime();
  int year = 0;
  char zone = 0;

  if (value.type != plist::Value::DATE ||
      sscanf(value.string.c_str(), "%d-%d-%dT%d:%d:%d%c", &year, &time.month,
             &time.day, &time.hour, &time.minute, &time.second, &zone) != 7 ||
      zone != 'Z' || year < 1970 || year > 9999 || time.month < 1 ||
      time.month > 12)
    return false;

  time.year = year;
  seconds = util::toSeconds(time);
  return true;
}

bool readString(const plist::Value &root, const char *key, std::string &text,
                std::string &error) {
  const plist::Value &value = root[key];

  if (!value.isString() || value.string.empty())
    return fail(std::string(key) + " is missing", error);

  text = value.string;
  return true;
}

// A nonempty array of nonempty strings.
bool readStrings(const plist::Value &root, const char *key,
                 std::vector<std::string> &strings, std::string &error) {
  const plist::Value &value = root[key];

  if (!value.isArray() || value.values.empty())
    return fail(std::string(key) + " is missing or empty", error);

  for (const plist::Value &element : value.values) {
    if (!element.isString() || element.string.empty())
      return fail(std::string(key) + " has an element that is not a string",
                  error);

    strings.push_back(element.string);
  }

  return true;
}

// Whether a dictionary, also one inside of the value, has a key twice.
bool hasDuplicateKeys(const plist::Value &value) {
  if (std::set<std::string>(value.keys.begin(), value.keys.end()).size() !=
      value.keys.size())
    return true;

  return std::any_of(value.values.begin(), value.values.end(),
                     hasDuplicateKeys);
}

bool readFields(const plist::Value &root, Profile &profile,
                std::string &error) {
  if (!readString(root, "UUID", profile.uuid, error) ||
      !readString(root, "Name", profile.name, error) ||
      !readStrings(root, "TeamIdentifier", profile.teams, error) ||
      !readStrings(root, "ApplicationIdentifierPrefix", profile.prefixes,
                   error) ||
      !readStrings(root, "Platform", profile.platforms, error))
    return false;

  const plist::Value &certificates = root["DeveloperCertificates"];

  if (!certificates.isArray() || certificates.values.empty())
    return fail("DeveloperCertificates is missing or empty", error);

  for (const plist::Value &certificate : certificates.values) {
    if (certificate.type != plist::Value::DATA)
      return fail("DeveloperCertificates has an element that is not data",
                  error);

    profile.certificates.push_back(util::toBytes(certificate.string));
  }

  profile.entitlements = root["Entitlements"];

  if (!profile.entitlements.isDict())
    return fail("Entitlements is missing", error);

  const plist::Value &all = root["ProvisionsAllDevices"];
  profile.provisionsAllDevices =
      all.type == plist::Value::BOOLEAN && all.boolean;

  if (root["ProvisionedDevices"].type != plist::Value::NONE) {
    if (!readStrings(root, "ProvisionedDevices", profile.devices, error))
      return false;

    if (profile.provisionsAllDevices)
      return fail("it has ProvisionedDevices and ProvisionsAllDevices",
                  error);
  }

  const plist::Value &managed = root["IsXcodeManaged"];
  profile.xcodeManaged =
      managed.type == plist::Value::BOOLEAN && managed.boolean;
  return true;
}

} // unnamed namespace

TrustSettings getAppleTrust() {
  TrustSettings settings;
  settings.roots = identity::getAppleRoots();
  return settings;
}

bool hasPlatform(const Profile &profile, const std::string &platform) {
  return std::find(profile.platforms.begin(), profile.platforms.end(),
                   platform) != profile.platforms.end();
}

Type getType(const Profile &profile) {
  const bool macOS = hasPlatform(profile, "OSX");

  if (profile.provisionsAllDevices)
    return macOS ? DEVELOPER_ID : ENTERPRISE;

  if (profile.devices.empty())
    return APPSTORE;

  const plist::Value &debugging = profile.entitlements["get-task-allow"];
  return macOS || (debugging.type == plist::Value::BOOLEAN &&
                   debugging.boolean)
             ? DEVELOPMENT
             : ADHOC;
}

std::string getTypeName(Type type, bool macOS) {
  const std::string system = macOS ? "Mac" : "iOS";

  switch (type) {
  case DEVELOPMENT:
    return system + " App Development";
  case ADHOC:
    return system + " Ad Hoc";
  case APPSTORE:
    return system + " App Store";
  case ENTERPRISE:
    return "iOS In House";
  case DEVELOPER_ID:
    return "Developer ID";
  }

  return system;
}

bool read(const util::Bytes &file, const TrustSettings &settings, int64_t now,
          Profile &profile, std::string &error) {
  if (file.size() > MaxSize)
    return fail("the file is too large for a provisioning profile", error);

  cms::SignedData data;
  util::Bytes content;

  if (!cms::verifyContent(file, data, content, error))
    return false;

  // The dates are needed to check the signer and are not trusted before.
  plist::Value root;
  Profile result;

  if (!plist::parse(util::toString(content), root) || !root.isDict() ||
      hasDuplicateKeys(root))
    return fail("the content is not a property list with a dictionary",
                error);

  if (!parseDate(root["CreationDate"], result.created) ||
      !parseDate(root["ExpirationDate"], result.expires))
    return fail("CreationDate or ExpirationDate is missing", error);

  if (result.created > now + 24 * 3600 || result.expires < result.created)
    return fail("CreationDate and ExpirationDate are not plausible", error);

  if (!checkSigner(data, settings, result.created, error) ||
      !readFields(root, result, error))
    return false;

  result.data = file;
  profile = result;
  return true;
}

} // namespace profile
