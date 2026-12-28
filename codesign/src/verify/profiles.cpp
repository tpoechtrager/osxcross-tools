/***********************************************************************
 *  OSXCross codesign                                                   *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                         *
 ***********************************************************************/

#include "verify/profiles.h"

#include <cstdio>
#include <ctime>
#include <iostream>
#include <set>
#include <vector>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/base/plist/plist.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/bundle/bundle.h"
#include "common/codesign/bundle/verify.h"
#include "common/codesign/profile/check.h"
#include "common/codesign/profile/match.h"
#include "common/codesign/signature/entitlements.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/verify/arch.h"
#include "common/codesign/verify/macho.h"

namespace verify {

namespace {

// The extensions of directories that are code bundles even without an
// Info.plist.
bool hasCodeExtension(const std::string &name) {
  return util::endsWith(name, ".app") || util::endsWith(name, ".appex") ||
         util::endsWith(name, ".xpc");
}

bool isSystemExtension(const std::string &name) {
  return util::endsWith(name, ".systemextension") ||
         util::endsWith(name, ".dext");
}

// Whether the file is a thin or universal program (MH_EXECUTE).
bool isProgram(const std::string &path) {
  util::Bytes data;
  macho::Container container;
  macho::Image image;
  std::string ignored;

  if (!util::readRegularFileStart(path, data, 8, /*followLinks=*/false) ||
      !macho::isMachO(data) || !util::readRegularFile(path, data) ||
      !macho::parseContainer(data, container, ignored) ||
      container.slices.empty())
    return false;

  const macho::Slice &slice = container.slices.front();
  return macho::parseImage(data.data() + slice.offset,
                           static_cast<size_t>(slice.size), image, ignored) &&
         image.fileType == macho::FileTypeExecute;
}

std::string formatTime(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char text[64];
  snprintf(text, sizeof(text), "%04lld-%02d-%02d %02d:%02d:%02d UTC",
           static_cast<long long>(time.year), time.month, time.day, time.hour,
           time.minute, time.second);
  return text;
}

// The entitlements of a signature, from the DER form if it has one.
bool readEntitlements(const signature::EmbeddedSignature &embedded,
                      plist::Value &value, std::string &error) {
  const blob::Entry *der =
      blob::find(embedded.blobs, signature::SlotDEREntitlements);
  const blob::Entry *xml =
      blob::find(embedded.blobs, signature::SlotEntitlements);
  const blob::Entry *entry = der ? der : xml;
  value = plist::makeDict();

  if (!entry)
    return true;

  if (entry->payload.size() < 8) {
    error = "the entitlements cannot be read";
    return false;
  }

  const util::Bytes payload(entry->payload.begin() + 8, entry->payload.end());
  std::string reason;

  if (der ? !signature::decodeEntitlements(payload, value, reason)
          : !plist::parse(util::toString(payload), value)) {
    error = "the entitlements cannot be read";
  } else if (!value.isDict()) {
    error = "the entitlements are not a dictionary";
  } else {
    return true;
  }

  return false;
}

// One program with a verified signature: what the rules need of it.
struct Code {
  Code() : rules(nullptr) {}

  const profile::PlatformRules *rules;
  std::vector<profile::SignedSlice> slices;
  std::string bundleID; // of the sealed Info.plist
};

// The facts of the program at 'path' with the signatures that have been
// verified for its architectures, which 'architecture' selects.
bool readCode(const std::string &path, const std::string &architecture,
              const std::vector<VerifiedCode> &verified, Code &code,
              std::string &error) {
  util::Bytes data;
  macho::Container container;

  if (!util::readRegularFile(path, data) ||
      !macho::parseContainer(data, container, error)) {
    error = "cannot read the program";
    return false;
  }

  const std::vector<size_t> selected = selectSlices(container, architecture);

  if (selected.size() != verified.size()) {
    error = "the program changed while it was checked";
    return false;
  }

  std::vector<macho::Image> images;

  for (size_t i = 0; i < selected.size(); ++i) {
    const macho::Slice &slice = container.slices[selected[i]];
    macho::Image image;

    if (!macho::parseImage(data.data() + slice.offset,
                           static_cast<size_t>(slice.size), image, error))
      return false;

    images.push_back(image);

    profile::SignedSlice facts;
    facts.arch = macho::getArchName(slice.cpuType, slice.cpuSubtype);
    facts.teamID = verified[i].getSignature().getPrimary().teamID;

    if (!verified[i].getCertificates().empty())
      facts.certificate = verified[i].getCertificates().front().der;

    if (!readEntitlements(verified[i].getSignature(), facts.entitlements,
                          error)) {
      error = facts.arch + ": " + error;
      return false;
    }

    code.slices.push_back(facts);
  }

  if (!verified.empty() && !verified.front().getInfoPlist().empty()) {
    plist::Value info;

    if (plist::parse(util::toString(verified.front().getInfoPlist()), info) &&
        info["CFBundleIdentifier"].isString())
      code.bundleID = info["CFBundleIdentifier"].string;
  }

  return profile::getCodeRules(images, code.rules, error);
}

class Checker {
public:
  Checker(const Options &o, bool v)
      : options(o), verbose(v), trust(getProfileTrust()),
        now(static_cast<int64_t>(time(nullptr))), failed(false) {}

  bool check(const std::string &path, const std::string &bundleVersion) {
    bundle::Bundle opened;
    std::string error;

    if (!bundle::openBundle(path, bundleVersion, opened, error)) {
      report(path, error);
      return false;
    }

    if (checkBundle(path, std::string(), bundleVersion, opened))
      walk(path, std::string(), opened);

    return !failed;
  }

private:
  const Options &options;
  const bool verbose;
  const profile::TrustSettings trust;
  const int64_t now;
  bool failed;
  std::set<std::string> programs; // real paths of those of bundles
  Code app;                       // the outer bundle, if it was checked
  // The devices that the profiles have in common: those of the watch apps,
  // and those of all other code.
  std::vector<std::string> devices[2];

  void report(const std::string &path, const std::string &message) {
    std::cerr << path << ": " << message << "\n";
    failed = true;
  }

  // The bundle at 'path', 'relative' to the outer one (empty for that). False
  // if nothing in it is to be checked.
  bool checkBundle(const std::string &path, const std::string &relative,
                   const std::string &version, const bundle::Bundle &opened) {
    if (isSystemExtension(path)) {
      report(path, "system extensions are not covered by --check-profiles");
      return false;
    }

    const bool outer = relative.empty();
    const bool program = !opened.executablePath.empty() && !opened.detached &&
                         isProgram(opened.executablePath);

    if (!program) {
      // Nothing else gets a profile. In the outer bundle, one would be left
      // unchecked.
      if (outer &&
          (util::pathExists(
               util::joinPath(path, "embedded.mobileprovision")) ||
           util::pathExists(util::joinPath(
               path, "Contents/embedded.provisionprofile"))))
        report(path, "the profile cannot be checked, as the bundle has no "
                     "program");

      return true;
    }

    programs.insert(util::getRealPath(opened.executablePath));

    // Nested code need not have the architecture of -a. All of its
    // architectures are checked.
    Options own = options;
    own.external = nullptr;

    if (!outer)
      own.architecture.clear();

    bundle::VerifyResult result;
    Code code;
    std::string error;

    if (!bundle::verifyBundle(path, /*deep=*/false, version, own, result,
                              error)) {
      report(path, error);
    } else if (!result.isValid()) {
      const char *message = getMessage(result.code.status);
      report(path, message ? message : "a sealed resource is missing or "
                                       "invalid");
    } else if (!readCode(opened.executablePath, own.architecture,
                         result.code.verified, code, error)) {
      report(path, error);
    } else {
      checkCode(path, relative, code);

      if (outer)
        app = code;
    }

    return true;
  }

  void checkCode(const std::string &path, const std::string &relative,
                 const Code &code) {
    const profile::PlatformRules &rules = *code.rules;

    if (rules.simulator)
      return;

    if (util::startsWith(relative, "AppClips/") && app.rules &&
        !app.rules->simulator) {
      for (const std::string &problem :
           profile::checkAppClip(rules, app.slices, code.slices))
        report(path, problem);
    }

    const std::string file =
        util::joinPath(path, profile::getProfilePath(rules));

    if (!util::pathExists(file) && !util::isSymlink(file)) {
      for (const std::string &problem : profile::checkWithoutProfile(
               rules, code.slices, /*bundle=*/true))
        report(path, problem);

      return;
    }

    util::Bytes data;
    profile::Profile read;
    std::string error;

    if (!util::readRegularFile(file, data, profile::MaxSize,
                               /*followLinks=*/false)) {
      report(path, "cannot read the profile");
      return;
    }

    if (!profile::read(data, trust, now, read, error)) {
      report(path, "the profile is not valid: " + error);
      return;
    }

    if (verbose)
      std::cerr << path << ": profile \"" << read.name << "\" ("
                << profile::getTypeName(profile::getType(read), rules.macOS)
                << "), expires " << formatTime(read.expires) << "\n";

    for (const std::string &problem : profile::checkProfile(
             read, rules, code.bundleID, code.slices, now))
      report(path, problem);

    checkDevices(path, relative, read);
  }

  void checkDevices(const std::string &path, const std::string &relative,
                    const profile::Profile &read) {
    // Store and enterprise profiles name no devices.
    if (read.devices.empty())
      return;

    const bool watch = util::startsWith(relative, "Watch/") ||
                       relative.find("/Watch/") != std::string::npos;
    std::vector<std::string> &common = devices[watch ? 1 : 0];

    if (common.empty()) {
      common = read.devices;
      return;
    }

    const std::vector<std::string> shared =
        profile::getSharedDevices(common, read.devices);

    if (shared.empty())
      report(path, "the profile \"" + read.name +
                       "\" has no device in common with the others");
    else
      common = shared;
  }

  // A program that is not that of a bundle cannot have a profile.
  void checkProgram(const std::string &path) {
    util::Bytes data;

    if (!util::readRegularFile(path, data)) {
      report(path, "cannot read the program");
      return;
    }

    Options own = options;
    own.external = nullptr;
    own.architecture.clear();
    const Result result = verifyMachO(data, own);

    // Without a signature there are no entitlements.
    if (result.status == NOT_SIGNED)
      return;

    if (result.status != VALID) {
      report(path, getMessage(result.status));
      return;
    }

    Code code;
    std::string error;

    if (!readCode(path, std::string(), result.verified, code, error)) {
      report(path, error);
      return;
    }

    for (const std::string &problem : profile::checkWithoutProfile(
             *code.rules, code.slices, /*bundle=*/false))
      report(path, problem);
  }

  // All of a directory, not following links. 'parent' is the bundle that
  // contains it, whose Contents/ and Versions/<version>/ are no bundles of
  // their own.
  void walk(const std::string &dir, const std::string &relative,
            const bundle::Bundle &parent) {
    std::vector<std::string> names;

    if (!util::listDirectory(dir, names)) {
      report(dir, "cannot read the directory");
      return;
    }

    for (const std::string &name : names) {
      const std::string path = util::joinPath(dir, name);
      const std::string below =
          relative.empty() ? name : util::joinPath(relative, name);

      if (util::isSymlink(path))
        continue;

      if (!util::isDirectory(path)) {
        if (!programs.count(util::getRealPath(path)) && isProgram(path))
          checkProgram(path);

        continue;
      }

      const bool isContent =
          (dir == parent.root && name == "Contents" && !parent.shallow) ||
          (parent.versioned &&
           dir == util::joinPath(parent.root, "Versions"));
      bundle::Bundle opened;
      std::string error;
      const bool code = hasCodeExtension(name) || isSystemExtension(name);

      if (!isContent) {
        if (!bundle::openBundle(path, std::string(), opened, error)) {
          if (code)
            report(path, error);
        } else if (code || !opened.infoPlistData.empty()) {
          if (checkBundle(path, below, std::string(), opened))
            walk(path, below, opened);

          continue;
        }
      }

      walk(path, below, parent);
    }
  }
};

} // unnamed namespace

bool checkProfiles(const std::string &path, const std::string &bundleVersion,
                   const Options &options, bool verbose) {
  return Checker(options, verbose).check(path, bundleVersion);
}

} // namespace verify
