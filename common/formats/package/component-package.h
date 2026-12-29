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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PACKAGE_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PACKAGE_H

// A component package: makes its members Bom, Payload, Scripts and
// PackageInfo, and adds them to an XAR archive, be it a package of its own or
// a directory in a product archive.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/xml/element.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component.h"
#include "common/formats/package/output.h"
#include "common/formats/package/package-info.h"
#include "common/formats/package/payload.h"
#include "common/formats/package/tree.h"

namespace package {

// PAYLOAD_NONE is the plain cpio archive.
enum PayloadCompression { PAYLOAD_GZIP, PAYLOAD_PBZX, PAYLOAD_NONE };

struct ComponentSettings {
  ComponentSettings()
      : payload(nullptr), compression(PAYLOAD_GZIP), scripts(nullptr) {}

  // Without what the payload and the scripts give: the payload element, and
  // the top-level preinstall and postinstall, which follow the given ones.
  PackageInfo info;
  const Tree *payload; // null: a package without payload
  PayloadSettings payloadSettings;
  PayloadCompression compression;
  const Tree *scripts; // null: none
};

// writePayload() through 'compression' into 'output'.
bool packPayload(const Tree &tree, const PayloadSettings &settings,
                 PayloadCompression compression, compress::Sink &output,
                 PayloadContents &contents, std::string &error);

class ComponentPackage : public Component {
public:
  // Writes the compressed payload into a temporary file in
  // 'stagingDirectory'. 'block' lives as long as this object.
  bool prepare(const ComponentSettings &settings,
               const std::string &stagingDirectory,
               const platform::SignalBlock &block, std::string &error);

  const PackageInfo &getInfo() const override { return info; }

  // The members, in the order in which Apple's pkgbuild writes them.
  void addTo(archive::XarWriter &writer, xml::Element &parent,
             uint64_t &nextId) const override;

private:
  struct Member {
    std::string name;
    archive::XarStored stored;
    std::shared_ptr<const std::vector<uint8_t> > bytes; // or else 'file'
    std::shared_ptr<const StagedFile> file;
  };

  bool addPayload(const ComponentSettings &settings,
                  const std::string &stagingDirectory,
                  const platform::SignalBlock &block, std::string &error);
  bool addScripts(const ComponentSettings &settings, std::string &error);
  bool addCompressed(const std::string &name,
                     const std::vector<uint8_t> &data, std::string &error);
  void addPlain(const std::string &name, std::vector<uint8_t> data);

  PackageInfo info;
  std::vector<Member> members;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PACKAGE_H
