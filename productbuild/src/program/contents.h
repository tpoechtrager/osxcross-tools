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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#ifndef PRODUCTBUILD_PROGRAM_CONTENTS_H
#define PRODUCTBUILD_PROGRAM_CONTENTS_H

// The packages of a product, from --package, --component, --content and
// --root, and what the Distribution says of them.

#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/formats/package/component-import.h"
#include "common/formats/package/component-package.h"
#include "common/formats/package/direct-component.h"
#include "common/formats/package/distribution.h"
#include "common/formats/package/product-archive.h"
#include "program/options.h"

namespace program {

class Contents {
public:
  // Reads and checks what the inputs name, and prints the components that are
  // added. The packages are then in the order of the product. Returns the
  // message of a failure, or empty.
  // 'secrets' as TreeRules has them.
  std::string read(const Options &options, const package::FileList &secrets,
                   std::ostream &out, std::ostream &err);

  // Compresses the components that are packed here into temporary files in
  // 'stagingDirectory'. 'block' lives as long as this object. Returns the
  // message of a failure, or empty.
  std::string pack(const Options &options, int64_t time,
                   const std::string &stagingDirectory,
                   const platform::SignalBlock &block);

  // What the Distribution says of the packages: all but the OS versions.
  void describe(const Options &options,
                package::DistributionSettings &settings) const;

  // LSMinimumSystemVersion of the first component, or empty.
  std::string getComponentMinimum() const;

  // The highest minimumSystemVersion of the packages of --package, or empty.
  // A large one needs 12.0.
  std::string getProvidedMinimum() const;

  // The same with 12.0 for what --large-payload packs here.
  std::string getPackageMinimum() const;

  // The members of the product archive, after pack().
  std::vector<package::ProductComponent> getMembers() const;

  // The files that are copied.
  package::FileList getIdentities() const;

private:
  struct Part {
    Input input;
    std::string name; // of the package in the product
    std::unique_ptr<package::ImportedComponent> imported; // --package
    std::unique_ptr<package::DirectComponent> direct; // --component, --root
    std::unique_ptr<package::ComponentPackage> packed; // of 'direct'

    const package::PackageInfo &getInfo() const;
  };

  std::string importPackage(Part &part) const;
  std::string readComponent(const Options &options,
                            const package::FileList &secrets, Part &part,
                            std::ostream &out) const;
  std::string readRoot(const Options &options,
                       const package::FileList &secrets, Part &part,
                       std::ostream &out) const;
  // The first --component, or null.
  const package::DirectComponent *findFirstComponent() const;

  std::vector<Part> parts;
  bool largePayload = false; // --large-payload
};

} // namespace program

#endif // PRODUCTBUILD_PROGRAM_CONTENTS_H
