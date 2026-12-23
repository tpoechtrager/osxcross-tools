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

#include <cerrno>
#include <cstring>

#include "bundle/changes.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"

namespace bundle {

namespace {

struct SlotFile {
  uint32_t slot;
  const char *name;
};

const SlotFile SlotFiles[] = {
    {signature::SlotCodeDirectory, "CodeDirectory"},
    {signature::SlotRequirements, "CodeRequirements"},
    {signature::SlotEntitlements, "CodeEntitlements"},
    {signature::SlotDEREntitlements, "CodeEntitlementDER"},
    {signature::SlotLaunchConstraintSelf, "LaunchConstraintSelf"},
    {signature::SlotLaunchConstraintParent, "LaunchConstraintParent"},
    {signature::SlotLaunchConstraintResponsible, "LaunchConstraintResponsible"},
    {signature::SlotLibraryConstraint, "LibraryConstraint"},
    {signature::SlotAlternateCodeDirectories, "CodeRequirements-1"},
    {signature::SlotAlternateCodeDirectories + 1, "CodeRequirements-2"},
    {signature::SlotAlternateCodeDirectories + 2, "CodeRequirements-3"},
    {signature::SlotAlternateCodeDirectories + 3, "CodeRequirements-4"},
    {signature::SlotAlternateCodeDirectories + 4, "CodeRequirements-5"},
    {signature::SlotSignature, "CodeSignature"},
};

std::string getSlotPath(const Bundle &bundle, const char *name) {
  return util::joinPath(bundle.contentDir,
                        std::string("_CodeSignature/") + name);
}

bool removeFile(const std::string &path, std::string &error) {
  if (!platform::removeFile(path) && errno != ENOENT) {
    error = path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  return true;
}

} // unnamed namespace

void listDetachedFiles(const Bundle &bundle, std::vector<std::string> &paths) {
  // codesign lists alternate CodeDirectories but not CodeRequirements.
  for (const char *name : {"CodeDirectory", "CodeSignature", "CodeResources"}) {
    const std::string path = getSlotPath(bundle, name);

    if (util::isRegularFile(path))
      paths.push_back(path);
  }

  for (const SlotFile &file : SlotFiles) {
    if (file.slot < signature::SlotAlternateCodeDirectories ||
        file.slot >= signature::SlotSignature)
      continue;

    const std::string path = getSlotPath(bundle, file.name);

    if (util::isRegularFile(path))
      paths.push_back(path);
  }
}

bool hasDetachedSignature(const Bundle &bundle) {
  return util::isRegularFile(getSlotPath(bundle, "CodeDirectory"));
}

bool isDetachedFile(const std::string &name) {
  for (const SlotFile &file : SlotFiles) {
    if (name == file.name)
      return true;
  }

  return false;
}

bool readDetachedSignature(const Bundle &bundle,
                           signature::EmbeddedSignature &embedded,
                           std::string &error) {
  if (!hasDetachedSignature(bundle)) {
    error = "code object is not signed at all";
    return false;
  }

  std::vector<blob::Entry> entries;

  for (const SlotFile &file : SlotFiles) {
    util::Bytes data;

    if (!util::readRegularFile(getSlotPath(bundle, file.name), data))
      continue;

    // An ad-hoc signature has an empty CodeSignature.
    if (file.slot == signature::SlotSignature)
      data = blob::make(blob::MagicBlobWrapper, data);

    entries.push_back({file.slot, data});
  }

  const util::Bytes superBlob =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
  return signature::parseEmbeddedSignature(superBlob.data(), superBlob.size(),
                                           embedded, error);
}

bool writeDetachedSignature(const Bundle &bundle, const util::Bytes &superBlob,
                            std::string &error) {
  Changes changes;
  return prepareDetachedSignature(bundle, superBlob, changes, error) &&
         changes.apply(error);
}

bool prepareDetachedSignature(const Bundle &bundle,
                              const util::Bytes &superBlob,
                              Changes &changes, std::string &error) {
  std::vector<blob::Entry> entries;

  if (!blob::parseSuperBlob(superBlob.data(), superBlob.size(),
                            blob::MagicEmbeddedSignature,
                            blob::SuperBlobProfile, entries, error))
    return false;

  for (const blob::Entry &entry : entries) {
    bool known = false;

    for (const SlotFile &file : SlotFiles)
      known |= file.slot == entry.type;

    if (!known) {
      error = "no file for slot " + std::to_string(entry.type);
      return false;
    }
  }

  for (const SlotFile &file : SlotFiles) {
    const std::string path = getSlotPath(bundle, file.name);
    const blob::Entry *found = nullptr;

    for (const blob::Entry &entry : entries) {
      if (file.slot == entry.type)
        found = &entry;
    }

    if (!found)
      changes.remove(path);
    else if (file.slot == signature::SlotSignature)
      changes.write(path, util::Bytes(found->payload.begin() + 8,
                                      found->payload.end()));
    else
      changes.write(path, found->payload);
  }

  return true;
}

bool removeDetachedSignature(const Bundle &bundle, std::string &error) {
  for (const SlotFile &file : SlotFiles) {
    if (!removeFile(getSlotPath(bundle, file.name), error))
      return false;
  }

  return removeFile(bundle.getCodeResourcesPath(), error);
}

} // namespace bundle
