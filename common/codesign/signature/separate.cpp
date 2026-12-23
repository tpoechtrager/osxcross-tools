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

#include "common/codesign/signature/separate.h"

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/slots.h"

namespace signature {

namespace {

struct SlotName {
  uint32_t slot;
  const char *name;
};

const SlotName SlotNames[] = {
    {SlotCodeDirectory, "CodeDirectory"},
    {SlotRequirements, "CodeRequirements"},
    {SlotEntitlements, "CodeEntitlements"},
    {SlotDEREntitlements, "CodeEntitlementDER"},
    {SlotLaunchConstraintSelf, "LaunchConstraintSelf"},
    {SlotLaunchConstraintParent, "LaunchConstraintParent"},
    {SlotLaunchConstraintResponsible, "LaunchConstraintResponsible"},
    {SlotLibraryConstraint, "LibraryConstraint"},
    {SlotAlternateCodeDirectories, "CodeRequirements-1"},
    {SlotAlternateCodeDirectories + 1, "CodeRequirements-2"},
    {SlotAlternateCodeDirectories + 2, "CodeRequirements-3"},
    {SlotAlternateCodeDirectories + 3, "CodeRequirements-4"},
    {SlotAlternateCodeDirectories + 4, "CodeRequirements-5"},
    {SlotSignature, "CodeSignature"},
};

} // unnamed namespace

const std::vector<std::string> &getSeparateNames() {
  static const std::vector<std::string> Names = [] {
    std::vector<std::string> list;

    for (const SlotName &item : SlotNames)
      list.push_back(item.name);

    return list;
  }();
  return Names;
}

bool splitSignature(const util::Bytes &superBlob,
                    std::vector<SeparateBlob> &blobs, std::string &error) {
  std::vector<blob::Entry> entries;
  blobs.clear();

  if (!blob::parseSuperBlob(superBlob.data(), superBlob.size(),
                            blob::MagicEmbeddedSignature,
                            blob::SuperBlobProfile, entries, error))
    return false;

  for (const blob::Entry &entry : entries) {
    const char *name = nullptr;

    for (const SlotName &item : SlotNames) {
      if (item.slot == entry.type)
        name = item.name;
    }

    if (!name) {
      error = "no name for slot " + std::to_string(entry.type);
      return false;
    }

    const ptrdiff_t header = entry.type == SlotSignature ? 8 : 0;
    blobs.push_back({name, util::Bytes(entry.payload.begin() + header,
                                       entry.payload.end())});
  }

  return true;
}

bool joinSignature(
    const std::function<bool(const std::string &name, util::Bytes &data)> &read,
    EmbeddedSignature &embedded, std::string &error) {
  std::vector<blob::Entry> entries;

  for (const SlotName &item : SlotNames) {
    util::Bytes data;

    if (!read(item.name, data))
      continue;

    if (item.slot == SlotSignature)
      data = blob::make(blob::MagicBlobWrapper, data);

    entries.push_back({item.slot, data});
  }

  const util::Bytes superBlob =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
  return parseEmbeddedSignature(superBlob.data(), superBlob.size(), embedded,
                                error);
}

} // namespace signature
