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

#include "exporting/signed-entitlements.h"

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/util/file.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"

namespace exporting {

namespace {

// The content of the blob of a slot, without its header; false if the slot
// is missing.
bool getPayload(const signature::EmbeddedSignature &embedded, uint32_t slot,
                util::Bytes &payload) {
  const blob::Entry *entry = blob::find(embedded.blobs, slot);

  if (!entry || entry->payload.size() < 8)
    return false;

  payload.assign(entry->payload.begin() + 8, entry->payload.end());
  return true;
}

// The entitlements of one signature, an empty dictionary without any.
bool readSlice(const signature::EmbeddedSignature &embedded,
               plist::Value &value, std::string &error) {
  value = plist::makeDict();
  util::Bytes xml, der;
  const bool hasXML =
      getPayload(embedded, signature::SlotEntitlements, xml);
  const bool hasDER =
      getPayload(embedded, signature::SlotDEREntitlements, der);
  plist::Value fromXML, fromDER;

  if (hasXML && (!plist::parse(util::toString(xml), fromXML) ||
                 !fromXML.isDict())) {
    error = "the entitlements are not a property list";
    return false;
  }

  if (hasDER) {
    std::string reason;

    if (!signature::decodeEntitlements(der, fromDER, reason) ||
        !fromDER.isDict()) {
      error = "the DER entitlements cannot be read: " + reason;
      return false;
    }
  }

  if (hasXML && hasDER && !isSameValue(fromXML, fromDER)) {
    error = "the XML and the DER entitlements differ";
    return false;
  }

  if (hasDER)
    value = fromDER;
  else if (hasXML)
    value = fromXML;

  return true;
}

} // unnamed namespace

bool isSameValue(const plist::Value &a, const plist::Value &b) {
  if (a.type != b.type)
    return false;

  if (a.type == plist::Value::DICT) {
    if (a.size() != b.size())
      return false;

    for (size_t i = 0; i < a.size(); ++i) {
      if (!isSameValue(a.values[i], b[a.keys[i].c_str()]))
        return false;
    }

    return true;
  }

  if (a.type == plist::Value::ARRAY) {
    if (a.values.size() != b.values.size())
      return false;

    for (size_t i = 0; i < a.values.size(); ++i) {
      if (!isSameValue(a.values[i], b.values[i]))
        return false;
    }

    return true;
  }

  return a.string == b.string && a.boolean == b.boolean;
}

bool readSignedEntitlements(const std::string &path, plist::Value &value,
                            std::string &error) {
  value = plist::makeDict();
  util::Bytes data;
  macho::Container container;

  if (!util::readRegularFile(path, data) ||
      !macho::parseContainer(data, container, error)) {
    error = path + ": not a Mach-O file";
    return false;
  }

  bool first = true;

  for (const macho::Slice &slice : container.slices) {
    const util::Bytes bytes(data.begin() + slice.offset,
                            data.begin() + slice.offset + slice.size);
    macho::Image image;
    signature::EmbeddedSignature embedded;
    plist::Value read;

    if (!macho::parseImage(bytes.data(), bytes.size(), image, error) ||
        !signature::readEmbeddedSignature(bytes, image, embedded, error) ||
        !readSlice(embedded, read, error)) {
      error = path + ": " + error;
      return false;
    }

    if (!first && !isSameValue(value, read)) {
      error = path + ": the entitlements of the architectures differ";
      return false;
    }

    value = read;
    first = false;
  }

  return true;
}

} // namespace exporting
