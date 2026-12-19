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

#ifndef XC_SDK_GEN_EXTRACT_PAX_PACKAGES_H
#define XC_SDK_GEN_EXTRACT_PAX_PACKAGES_H

// The SDKs of Xcode 1 and 2 (disk images of the DVDs): installer packages
// that are bundles, Packages/MacOSX10.4.Universal.pkg/Contents/Archive.pax.gz
// (Xcode 2.5 has them in Packages/Packages). The archive is a gzip stream of
// a cpio archive in the odc format, with the SDK in Developer/SDKs/<name>.sdk
// (Xcode 2.5: SDKs/<name>.sdk). Unlike the single .pkg files of Xcode 3.2,
// which are copied as they are, these are unpacked and written as tarballs of
// the SDK, as for any other Xcode. The archives are read twice, once to find
// the SDKs and once to write them, each time in one pass with a memory that
// does not depend on their size.
//
// The tarball has what gen_sdk_package.sh would take from an SDK directory.
// These Xcodes have no libc++ headers and no manual pages to add.

#include <string>
#include <vector>

#include "common/formats/image/hfsplus.h"
#include "extract/extractor.h"
#include "extract/index.h"
#include "extract/plan.h"

namespace extract {

struct PaxPackage {
  std::string name;          // "MacOSX10.4.Universal.pkg"
  image::HfsEntry archive;   // Contents/Archive.pax.gz
};

// Reads the archives and adds the SDKs to the index (as the SDKs of the
// application Xcode.app, which the index gets for them): the directories with
// the sizes of their files, and the symbolic links among them. 'packageOf'
// receives for each SDK directory of the index the position of its package.
// The hard links of files in the SDKs whose data is with another link, in the
// archive or outside the SDKs, are entered in the index (linkTargets and
// linkMembers, with the position of the package in the high bits of the
// offset), as for an .xip. Fails if an archive cannot be read, or has a
// hard link without data that has no single link with the data.
bool indexPaxPackages(const image::HfsVolume &volume,
                      const std::vector<PaxPackage> &packages, Index &index,
                      std::vector<size_t> &packageOf, std::string &error);

// Writes the tarballs of the plan from the archives. 'created' receives the
// paths of the files that were opened, also after an error.
bool writePaxTarballs(const image::HfsVolume &volume,
                      const std::vector<PaxPackage> &packages,
                      const std::vector<size_t> &packageOf, const Index &index,
                      const Plan &plan, const ExtractOptions &options,
                      std::vector<std::string> &created, std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_PAX_PACKAGES_H
