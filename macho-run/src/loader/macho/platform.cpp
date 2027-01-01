/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The platform from LC_BUILD_VERSION and LC_VERSION_MIN_*. See
// macho/platform.h.
#include "macho/file.h"
#include "macho/format.h"
#include "macho/platform.h"
#include "support/directories.h"
#include <sys/stat.h>

std::string systemDir64(const Bytes &d, const std::string &arch,
                        std::string *missing) {
  // PLATFORM_* of <mach-o/loader.h> and the suffix of its runtime directory
  static const std::unordered_map<uint32_t, const char *> Plat = {
      {1, "macos"},       {3, "tvos"},    {4, "watchos"},
      {6, "macabi"},      {7, "ios-sim"}, {8, "tvos-sim"},
      {9, "watchos-sim"}, {11, "xros"},   {12, "xros-sim"}};

  // The runtime without a platform in its name is that of iOS, for x86_64 of
  // the iOS simulator.
  const bool x86 = arch == "x86_64";
  const std::string basePlatform = x86 ? "ios-sim" : "ios";
  LoadCommands commands(d, 32);
  uint32_t cmd;
  uint64_t o;
  std::string wanted;

  while (commands.next(cmd, o)) {
    uint32_t platform = 0;

    if (cmd == LC_BUILD_VERSION) {
      platform = get<uint32_t>(d, o + 8);
    } else if (cmd == LC_VERSION_MIN_TVOS) {
      platform = x86 ? 8 : 3;
    } else if (cmd == LC_VERSION_MIN_WATCHOS) {
      platform = x86 ? 9 : 4;
    } else if (cmd == LC_VERSION_MIN_MACOSX) {
      // a minimum of macOS 10.13 or older
      return arch + "-macos";
    }

    auto it = Plat.find(platform);

    if (it != Plat.end() && it->second != basePlatform) {
      std::string dir = arch + "-" + it->second;
      struct stat st;

      if (stat((runtimeDir + "/" + dir + "/libsystem").c_str(), &st) == 0)
        return dir;

      if (wanted.empty())
        wanted = dir;
    }
  }

  if (missing)
    *missing = wanted;

  return arch;
}

bool forSimulatorOrDevice(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      const uint32_t p = get<uint32_t>(d, o + 8);
      return p != 1 && p != 6; // PLATFORM_MACOS, PLATFORM_MACCATALYST
    }

    if (cmd == LC_VERSION_MIN_IPHONEOS || cmd == LC_VERSION_MIN_TVOS ||
        cmd == LC_VERSION_MIN_WATCHOS) {
      return true;
    }
  }

  return false;
}

bool forEmbeddedDevice(const Bytes &d) {
  LoadCommands commands(d, 32);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      uint32_t p = get<uint32_t>(d, o + 8);
      // PLATFORM_IOS, _TVOS, _WATCHOS, _VISIONOS
      return p == 2 || p == 3 || p == 4 || p == 11;
    }

    if (cmd == LC_VERSION_MIN_IPHONEOS || cmd == LC_VERSION_MIN_TVOS ||
        cmd == LC_VERSION_MIN_WATCHOS) {
      return true;
    }
  }

  return false;
}

bool forMacOS(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION)
      return get<uint32_t>(d, o + 8) == 1; // PLATFORM_MACOS

    if (cmd == LC_VERSION_MIN_MACOSX)
      return true;
  }

  return imageIsI386(d); // macOS is the only platform of i386
}

bool forMacOrSimulator(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      // PLATFORM_MACOS, MACCATALYST, and the simulators of iOS, tvOS, watchOS
      // and visionOS.
      const uint32_t p = get<uint32_t>(d, o + 8);
      return p == 1 || (p >= 6 && p <= 9) || p == 12;
    }

    if (cmd == LC_VERSION_MIN_MACOSX)
      return true;
  }

  return false;
}
