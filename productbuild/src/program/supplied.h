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

#ifndef PRODUCTBUILD_PROGRAM_SUPPLIED_H
#define PRODUCTBUILD_PROGRAM_SUPPLIED_H

// The product of --distribution: the Distribution that was written elsewhere,
// the packages that it names and the resources of --resources.

#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "common/formats/package/component-import.h"
#include "common/formats/package/distribution-edit.h"
#include "common/formats/package/product-archive.h"
#include "program/options.h"

namespace program {

class SuppliedProduct {
public:
  // Reads the Distribution and what it names, changes it and checks all of
  // it. Returns the message of a failure, or empty.
  // 'secrets' must not be among the resources.
  std::string read(const Options &options, const package::FileList &secrets,
                   std::ostream &err);

  const std::string &getDocument() const { return document; }
  std::vector<package::ProductComponent> getMembers() const;
  std::vector<package::Resource> getResources() const { return resources; }

  // The files that are read.
  package::FileList getIdentities() const {
    return identities;
  }

private:
  struct Member {
    std::string name;
    std::unique_ptr<package::ImportedComponent> component;
    std::pair<uint64_t, uint64_t> identity;
  };

  std::string addPackage(const Options &options, const std::string &id);
  std::string addResources(const Options &options,
                           const package::FileList &secrets);
  void addIdentity(const std::string &path);

  package::SuppliedDistribution distribution;
  std::vector<Member> members;
  std::vector<package::Resource> resources;
  package::FileList identities;
  std::string document;
};

} // namespace program

#endif // PRODUCTBUILD_PROGRAM_SUPPLIED_H
