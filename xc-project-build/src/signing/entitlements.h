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

#ifndef OSXCROSS_XC_PROJECT_BUILD_SIGNING_ENTITLEMENTS_H
#define OSXCROSS_XC_PROJECT_BUILD_SIGNING_ENTITLEMENTS_H

// The entitlements of a product that is signed with a provisioning profile.

#include <string>

#include "common/base/plist/plist.h"
#include "common/codesign/profile/profile.h"

namespace signing {

struct ProfileEntitlements {
  ProfileEntitlements()
      : macOS(false), injectBase(true), postprocessing(false),
        keepGetTaskAllow(false) {}

  std::string bundleID; // of the product, without variables
  std::string team;     // DEVELOPMENT_TEAM, may be empty
  bool macOS;
  bool injectBase;       // CODE_SIGN_INJECT_BASE_ENTITLEMENTS
  bool postprocessing;   // DEPLOYMENT_POSTPROCESSING
  bool keepGetTaskAllow; // ENTITLEMENTS_DONT_REMOVE_GET_TASK_ALLOW
};

// Completes 'value', the entitlements of the signature without a profile,
// with what the profile gives: the application identifier, the team and on
// the platforms other than macOS get-task-allow. Then the profile must
// authorize all of them. Nothing else is added: no capability and no keychain
// group that the project does not ask for. 'source' has the entitlements of
// the project, whose values are kept.
bool addProfileEntitlements(const profile::Profile &profile,
                            const ProfileEntitlements &options,
                            const plist::Value &source, plist::Value &value,
                            std::string &error);

struct ExportEntitlements {
  ExportEntitlements() : macOS(false), debugging(false), appStore(false) {}

  std::string bundleID;
  std::string team;
  bool macOS;
  bool debugging; // the method "debugging"
  bool appStore;
  std::string iCloudEnvironment; // of the options, may be empty
};

// The entitlements of a product of an archive that is signed again. 'source'
// has those of its signature, 'profile' is the new one or nullptr. With a
// profile, the values that depend on it follow it, the application identifier
// keeps its prefix, and the profile must allow all of them. Without one, no
// entitlement may need one. Debugging rights stay only with "debugging".
bool getExportEntitlements(const profile::Profile *profile,
                           const ExportEntitlements &options,
                           const plist::Value &source, plist::Value &value,
                           std::string &error);

} // namespace signing

#endif // OSXCROSS_XC_PROJECT_BUILD_SIGNING_ENTITLEMENTS_H
