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

#include "display/display.h"

#include <cstdio>

#include "common/base/macho/macho.h"
#include "common/codesign/verify/directory.h"
#include "policy/names.h"
#include "common/codesign/signature/code-directory.h"

namespace display {

std::string getFormat(const macho::Container &container) {
  std::string names;

  for (size_t i : macho::getSliceOrder(container, /*nativeFirst=*/false))
    names += (names.empty() ? "" : " ") +
             macho::getArchName(container.slices[i].cpuType,
                                container.slices[i].cpuSubtype);

  return std::string(container.fat ? "Mach-O universal (" : "Mach-O thin (") +
         names + ")";
}

namespace {

std::string hexNumber(unsigned long long value) {
  char text[32];
  snprintf(text, sizeof(text), "%llx", value);
  return text;
}

bool isBound(const signature::CodeDirectory &directory, uint32_t slot) {
  const util::Bytes hash = directory.getSpecialSlot(slot);
  return !hash.empty() && hash != util::Bytes(hash.size(), 0);
}

// "Nested=<path>" for each nested code in CodeResources, one level. Apple's
// codesign prints them in the order of a hash table; here they keep the
// sorted order of the file.
std::string getNestedLines(const util::Bytes &data) {
  plist::Value resources;
  std::string out;

  if (data.empty() || !plist::parse(util::toString(data), resources))
    return out;

  const plist::Value &files = resources["files2"];

  for (size_t i = 0; i < files.keys.size(); ++i) {
    if (files.values[i].isDict() &&
        files.values[i]["requirement"].isString())
      out += "Nested=" + files.keys[i] + "\n";
  }

  return out;
}

} // unnamed namespace

std::string describe(const Description &description,
                     const macho::Image &image,
                     const signature::EmbeddedSignature &embedded,
                     int verbosity) {
  util::Bytes bestBlob;
  const signature::CodeDirectory &directory =
      verify::getBestDirectory(embedded, &bestBlob);
  std::string out = "Executable=" + description.executable + "\n";
  const std::string nested = description.listNested
                                 ? getNestedLines(description.resources)
                                 : std::string();

  if (verbosity < 1)
    return out + nested;

  const std::string flagNames = policy::getFlagNames(directory.flags);
  out += "Identifier=" + directory.identifier + "\n";
  out += "Format=" + description.format + "\n";
  out += "CodeDirectory v=" + hexNumber(directory.version) +
         " size=" + std::to_string(bestBlob.size()) +
         " flags=0x" + hexNumber(directory.flags) + "(" +
         (flagNames.empty() ? "none" : flagNames) +
         ") hashes=" + std::to_string(directory.codeSlots.size()) + "+" +
         std::to_string(directory.specialSlots.size()) +
         (description.external ? " location=explicit detached\n"
                               : " location=embedded\n");

  if (directory.platform)
    out += "Platform identifier=" + std::to_string(directory.platform) +
           "\n";

  const util::Bytes cdHash =
      signature::getCDHash(bestBlob, directory.hashType);
  const std::vector<size_t> byHashType =
      verify::getDirectoriesByHashType(embedded);

  if (verbosity >= 4 && !image.buildVersions.empty()) {
    const macho::BuildVersion &version = image.buildVersions.front();
    out += "VersionPlatform=" + std::to_string(version.platform) + "\n";
    out += "VersionMin=" + std::to_string(version.minOS) + "\n";
    out += "VersionSDK=" + std::to_string(version.sdk) + "\n";
  }

  if (verbosity >= 3) {
    out += "Hash type=" + policy::getHashTypeName(directory.hashType) +
           " size=" + std::to_string(directory.getHashSize()) + "\n";
    std::string choices;

    for (size_t i : byHashType) {
      const uint8_t type = embedded.directories[i].hashType;
      const std::string name = policy::getHashTypeName(type);
      const util::Bytes full =
          signature::getCDHash(embedded.directoryBlobs[i], type);
      out += "CandidateCDHash " + name + "=" +
             util::toHex(full.data(), 20) + "\n";
      out += "CandidateCDHashFull " + name + "=" + util::toHex(full) + "\n";
      choices += (choices.empty() ? "" : ",") + name;
    }

    // SHA-256 of the CodeDirectory with the lowest hash type, whatever
    // its own hash type, as Apple's codesign computes it.
    const util::Bytes &first = embedded.directoryBlobs[byHashType.front()];
    out += "Hash choices=" + choices + "\n";
    out += "CMSDigest=" +
           util::toHex(signature::hashData(signature::HashTypeSHA256,
                                           first.data(), first.size())) +
           "\n";
    out += "CMSDigestType=" + std::to_string(signature::HashTypeSHA256) +
           "\n";

    // Signatures of disk images have CodeDirectories without the fields
    // of the executable segment.
    if (verbosity >= 4 &&
        directory.version >= signature::VersionExecSegment) {
      out += "Executable Segment base=" +
             std::to_string(directory.execSegBase) + "\n";
      out += "Executable Segment limit=" +
             std::to_string(directory.execSegLimit) + "\n";
      out += "Executable Segment flags=0x" +
             hexNumber(directory.execSegFlags) + "\n";
    }

    if (verbosity >= 4)
      out += "Page size=" +
             (directory.pageSizeLog2
                  ? std::to_string(directory.getPageSize())
                  : std::string("none")) +
             "\n";

    const bool self =
        blob::find(embedded.blobs, signature::SlotLaunchConstraintSelf);
    const bool parent =
        blob::find(embedded.blobs, signature::SlotLaunchConstraintParent);
    const bool responsible =
        blob::find(embedded.blobs, signature::SlotLaunchConstraintResponsible);

    if (self || parent || responsible)
      out += "Launch Constraints:\n";
    if (self)
      out += "\tHas Self Launch Constraints\n";
    if (parent)
      out += "\tHas Parent Launch Constraints\n";
    if (responsible)
      out += "\tHas Responsible Launch Constraints\n";
    if (blob::find(embedded.blobs, signature::SlotLibraryConstraint))
      out += "Library Load Constraints:\n\tHas Library Load Constraints\n";

    out += "CDHash=" + util::toHex(cdHash.data(), 20) + "\n";
  }

  const util::Bytes cms = embedded.getCMS();

  if (directory.flags & signature::FlagAdhoc) {
    out += "Signature=adhoc\n";
  } else if (!cms.empty()) {
    out += "Signature size=" + std::to_string(cms.size()) + "\n";

    // Apple's codesign lists the certificates from -dvv on.
    if (verbosity >= 2) {
      for (const std::string &authority : description.authorities)
        out += "Authority=" + authority + "\n";
    }

    // Apple's codesign shows the time of the time-stamp token instead of
    // the signing time if there is one.
    if (!description.timestamp.empty())
      out += "Timestamp=" + description.timestamp + "\n";
    else if (!description.signedTime.empty())
      out += "Signed Time=" + description.signedTime + "\n";
  } else {
    out += "Signature=none\n";
  }

  if (verbosity >= 2 && description.stapledTicket)
    out += "Notarization Ticket=stapled\n";

  // Apple's codesign counts the entries only of an Info.plist that
  // matches the signature.
  if (isBound(directory, signature::SlotInfo) && description.hasInfoPlist &&
      signature::hashData(directory.hashType,
                          description.infoPlistData.data(),
                          description.infoPlistData.size()) ==
          directory.getSpecialSlot(signature::SlotInfo))
    out += "Info.plist entries=" +
           std::to_string(description.infoPlist.size()) + "\n";
  else
    out += "Info.plist=not bound\n";

  out += "TeamIdentifier=" +
         (directory.teamID.empty() ? std::string("not set")
                                   : directory.teamID) +
         "\n";

  if (directory.version >= signature::VersionRuntime && directory.runtime)
    out += "Runtime Version=" + std::to_string(directory.runtime >> 16) +
           "." + std::to_string((directory.runtime >> 8) & 0xff) + "." +
           std::to_string(directory.runtime & 0xff) + "\n";

  plist::Value resources;

  // Apple's codesign on macOS 26 also writes "none" for a Mach-O file
  // outside its bundle whose signature binds a CodeResources.
  if (!isBound(directory, signature::SlotResources) ||
      description.resources.empty())
    out += "Sealed Resources=none\n";
  else if (plist::parse(util::toString(description.resources), resources) &&
           resources["rules2"].isDict())
    out += "Sealed Resources version=2 rules=" +
           std::to_string(resources["rules2"].size()) +
           " files=" + std::to_string(resources["files2"].size()) + "\n";
  else
    out += "Sealed Resources=present\n";

  out += nested;

  if (const blob::Entry *requirements =
          blob::find(embedded.blobs, signature::SlotRequirements)) {
    const uint32_t count =
        requirements->payload.size() >= 12
            ? util::readBE32(requirements->payload.data() + 8)
            : 0;
    out += "Internal requirements count=" + std::to_string(count) +
           " size=" + std::to_string(requirements->payload.size()) + "\n";
  } else {
    out += "Internal requirements=none\n";
  }

  // Apple's codesign counts the signatures of an embedded signature that has
  // a slot for a CMS signature, also an empty one. There is only one.
  if (verbosity >= 2 &&
      blob::find(embedded.blobs, signature::SlotSignature))
    out += "Total signatures=1\nChosen signature=1\n";

  return out;
}

namespace {

void formatValue(const plist::Value &value, size_t level, std::string &out) {
  out.append(level, '\t');

  switch (value.type) {
  case plist::Value::BOOLEAN:
    out += value.boolean ? "[Bool] true\n" : "[Bool] false\n";
    break;
  case plist::Value::INTEGER:
    out += "[Int] " + value.string + "\n";
    break;
  case plist::Value::STRING:
    out += "[String] " + value.string + "\n";
    break;
  case plist::Value::ARRAY:
    out += "[Array]\n";

    for (const plist::Value &element : value.values)
      formatValue(element, level + 1, out);

    break;
  case plist::Value::DICT:
    out += "[Dict]\n";

    for (size_t i = 0; i < value.keys.size(); ++i) {
      out.append(level + 1, '\t');
      out += "[Key] " + value.keys[i] + "\n";
      out.append(level + 1, '\t');
      out += "[Value]\n";
      formatValue(value.values[i], level + 2, out);
    }

    break;
  default:
    out += "[Unknown]\n";
    break;
  }
}

std::string escapeXML(const std::string &text) {
  std::string out;

  for (char c : text) {
    if (c == '&')
      out += "&amp;";
    else if (c == '<')
      out += "&lt;";
    else if (c == '>')
      out += "&gt;";
    else
      out += c;
  }

  return out;
}

void formatXMLValue(const plist::Value &value, std::string &out) {
  switch (value.type) {
  case plist::Value::BOOLEAN:
    out += value.boolean ? "<true/>" : "<false/>";
    break;
  case plist::Value::INTEGER:
    out += "<integer>" + value.string + "</integer>";
    break;
  case plist::Value::STRING:
    out += "<string>" + escapeXML(value.string) + "</string>";
    break;
  case plist::Value::ARRAY:
    out += "<array>";

    for (const plist::Value &element : value.values)
      formatXMLValue(element, out);

    out += "</array>";
    break;
  case plist::Value::DICT:
    out += "<dict>";

    for (size_t i = 0; i < value.keys.size(); ++i) {
      out += "<key>" + escapeXML(value.keys[i]) + "</key>";
      formatXMLValue(value.values[i], out);
    }

    out += "</dict>";
    break;
  default:
    break;
  }
}

} // unnamed namespace

std::string formatEntitlements(const plist::Value &value) {
  std::string out;
  formatValue(value, 0, out);
  return out;
}

std::string formatEntitlementsXML(const plist::Value &value) {
  std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><!DOCTYPE "
                    "plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                    "\"https://www.apple.com/DTDs/PropertyList-1.0.dtd\">"
                    "<plist version=\"1.0\">";
  formatXMLValue(value, out);
  return out + "</plist>\n";
}

} // namespace display
