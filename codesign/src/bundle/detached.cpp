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
#include <cerrno>
#include <cstring>
#include <utility>
#include <vector>

#include "bundle/changes.h"
#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/codesign/signature/separate.h"

namespace bundle {

const char AttributePrefix[] = "com.apple.cs.";

namespace {

std::string getBlobPath(const Bundle &bundle, const std::string &name) {
  return util::joinPath(bundle.contentDir, "_CodeSignature/" + name);
}

} // unnamed namespace

bool isObjectOrArchive(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return false;

  for (const macho::Slice &entry : container.slices) {
    const uint8_t *start = data.data() + entry.offset;

    if (entry.size >= 8 && !memcmp(start, "!<arch>\n", 8))
      continue;

    bool is64, bigEndian;

    if (entry.size < 16 ||
        !macho::readThinMagic(start, entry.size, is64, bigEndian) ||
        macho::read32(start + 12, bigEndian) != macho::FileTypeObject)
      return false;
  }

  return true;
}

verify::Status readAttributeSignature(const std::string &path,
                                      signature::EmbeddedSignature &embedded,
                                      std::string &error) {
  util::Bytes data;

  if (!platform::getAttribute(path, std::string(AttributePrefix) +
                                        "CodeDirectory", data)) {
    if (errno == ENOENT || errno == ENOTSUP)
      return verify::NOT_SIGNED;

    error = platform::getErrorMessage(errno);
    return verify::INVALID;
  }

  const auto read = [&path](const std::string &name, util::Bytes &value) {
    return platform::getAttribute(path, AttributePrefix + name, value);
  };
  return signature::joinSignature(read, embedded, error) ? verify::VALID
                                                         : verify::INVALID;
}

void listDetachedFiles(const Bundle &bundle, std::vector<std::string> &paths) {
  // codesign lists alternate CodeDirectories but not CodeRequirements.
  for (const char *name : {"CodeDirectory", "CodeSignature", "CodeResources"}) {
    const std::string path = getBlobPath(bundle, name);

    if (util::isRegularFile(path))
      paths.push_back(path);
  }

  for (const std::string &name : signature::getSeparateNames()) {
    if (name.compare(0, 17, "CodeRequirements-"))
      continue;

    const std::string path = getBlobPath(bundle, name);

    if (util::isRegularFile(path))
      paths.push_back(path);
  }
}

bool hasDetachedSignature(const Bundle &bundle) {
  return util::isRegularFile(getBlobPath(bundle, "CodeDirectory"));
}

bool isDetachedFile(const std::string &name) {
  const std::vector<std::string> &names = signature::getSeparateNames();
  return std::find(names.begin(), names.end(), name) != names.end();
}

bool readDetachedSignature(const Bundle &bundle,
                           signature::EmbeddedSignature &embedded,
                           std::string &error) {
  if (!hasDetachedSignature(bundle)) {
    error = "code object is not signed at all";
    return false;
  }

  return signature::joinSignature(
      [&bundle](const std::string &name, util::Bytes &data) {
        return util::readRegularFile(getBlobPath(bundle, name), data);
      },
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
      changes.remove(getBlobPath(bundle, name));
    else
      changes.write(getBlobPath(bundle, name), std::move(found->data));
  }

  return true;
}

bool removeDetachedSignature(const Bundle &bundle, std::string &error) {
  Changes changes;

  for (const std::string &name : signature::getSeparateNames())
    changes.remove(getBlobPath(bundle, name));

  changes.remove(bundle.getCodeResourcesPath());
  return changes.apply(error);
}

} // namespace bundle
