/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "bundle/detached.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "bundle/changes.h"
#include "common/codesign/bundle/detached.h"
#include "common/codesign/signature/separate.h"

namespace bundle {

bool writeDetachedSignature(const Bundle &bundle, const util::Bytes &superBlob,
                            std::string &error) {
  Changes changes;
  return prepareDetachedSignature(bundle, superBlob, changes, error) &&
         changes.apply(error);
}

bool prepareDetachedSignature(const Bundle &bundle,
                              const util::Bytes &superBlob,
                              Changes &changes, std::string &error) {
  std::vector<signature::SeparateBlob> blobs;

  if (!signature::splitSignature(superBlob, blobs, error))
    return false;

  for (const std::string &name : signature::getSeparateNames()) {
    const auto found = std::find_if(
        blobs.begin(), blobs.end(),
        [&name](const signature::SeparateBlob &item) {
          return item.name == name;
        });

    if (found == blobs.end())
      changes.remove(getDetachedPath(bundle, name));
    else
      changes.write(getDetachedPath(bundle, name), std::move(found->data));
  }

  return true;
}

bool removeDetachedSignature(const Bundle &bundle, std::string &error) {
  Changes changes;

  for (const std::string &name : signature::getSeparateNames())
    changes.remove(getDetachedPath(bundle, name));

  changes.remove(bundle.getCodeResourcesPath());
  return changes.apply(error);
}

} // namespace bundle
