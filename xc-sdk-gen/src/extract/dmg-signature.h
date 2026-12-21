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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_DMG_SIGNATURE_H
#define XC_SDK_GEN_EXTRACT_DMG_SIGNATURE_H

#include <set>
#include <string>

#include "common/codesign/signature/resources.h"
#include "common/formats/image/hfsplus.h"

namespace extract {

// The signed resources of Xcode.app. Paths passed by the catalog walker
// include the app name and Contents, paths in CodeResources do not.
class DmgSeal {
public:
  // Check the main signature and the two special slots before indexing.
  bool open(image::HfsVolume &volume, std::string &message,
            std::string &error);

  // Match the entries that go into the tarballs during indexing: those of
  // the SDKs, and the libc++ headers and manual pages of the toolchain.
  // complete() checks the other direction, including entries marked
  // optional by CodeResources.
  bool observe(const image::HfsEntry &entry, std::string &error);
  bool complete(std::string &error) const;

  // Check the original contents, before any changes for the tarball.
  bool checkLink(const std::string &path, const std::string &target,
                 std::string &error) const;
  bool checkFile(const std::string &path, const util::Bytes &data,
                 std::string &error) const;
  const signature::ResourceSeal *find(const std::string &path) const;

  signature::ResourceSeals seals;

private:
  std::set<const signature::ResourceSeal *> seen;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_DMG_SIGNATURE_H
