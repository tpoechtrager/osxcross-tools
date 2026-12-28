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


#include "harness/sdk.h"

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

std::string fakeSDKPath(const std::string &platform) {
  return ut::tmpDir() + "/sdks/" +
         (platform == "iphoneos"         ? "iPhoneOS26.5.sdk"
          : platform == "watchos"        ? "WatchOS26.5.sdk"
          : platform == "watchsimulator" ? "WatchSimulator26.5.sdk"
                                         : "MacOSX26.5.sdk");
}

std::string makeFakeSDKs() {
  for (const char *platform :
       {"macosx", "iphoneos", "watchos", "watchsimulator"}) {
    // The macOS SDK has the Mac Catalyst entries, with a few versions of
    // the SDK of Xcode 27.3.
    const std::string catalyst =
        std::string(platform) != "macosx"
            ? ""
            : ", \"SupportedTargets\": {\"iosmac\": {"
              "\"DefaultDeploymentTarget\": \"26.5\", "
              "\"MinimumDeploymentTarget\": \"13.1\", "
              "\"MaximumDeploymentTarget\": \"26.5.99\"}}, "
              "\"VersionMap\": {\"iOSMac_macOS\": {\"13.1\": \"10.15\", "
              "\"14.0\": \"11.0\", \"15.0\": \"12.0\", "
              "\"17.6\": \"14.6\", \"26.5\": \"26.5\"}}";
    REQUIRE(ut::writeFile(fakeSDKPath(platform) + "/SDKSettings.json",
                          std::string("{\"CanonicalName\": \"") + platform +
                              "26.5\", \"Version\": \"26.5\"" + catalyst +
                              "}"));
  }

  REQUIRE(ut::writeFile(fakeSDKPath("macosx") + "/System/iOSSupport/.keep",
                        ""));

  // The build of the macOS SDK of Xcode 26.6.
  REQUIRE(ut::writeFile(fakeSDKPath("macosx") +
                            "/System/Library/CoreServices/SystemVersion.plist",
                        "<plist version=\"1.0\"><dict><key>ProductBuildVersion"
                        "</key><string>25F70</string></dict></plist>"));

  const std::string bin = ut::tmpDir() + "/bin";
  REQUIRE(ut::writeFile(bin + "/xcrun",
                        "#!/bin/sh\n"
                        "[ \"$1\" = --sdk ] && [ \"$3\" = --show-sdk-path ] "
                        "|| exit 1\n"
                        "case $2 in\n"
                        "macosx|macosx26.5) echo " +
                            fakeSDKPath("macosx") +
                            " ;;\n"
                            "iphoneos|iphoneos26.5) echo " +
                            fakeSDKPath("iphoneos") +
                            " ;;\n"
                            "watchos|watchos26.5) echo " +
                            fakeSDKPath("watchos") +
                            " ;;\n"
                            "watchsimulator|watchsimulator26.5) echo " +
                            fakeSDKPath("watchsimulator") +
                            " ;;\n"
                            "*) exit 1 ;;\n"
                            "esac\n",
                        0755));
  return bin;
}

} // namespace harness
