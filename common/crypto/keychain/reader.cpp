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

#include "common/crypto/keychain/reader.h"

#include <algorithm>
#include <set>
#include <utility>

#include "common/base/util/file.h"

namespace keychain {

Status Reader::addFile(size_t keychain, const std::string &path) {
  if (keychain >= keychains.size())
    return Status(Status::BAD_INDEX, path, "no such keychain");

  File file;
  file.keychain = keychain;
  file.path = path;

  if (!util::readFile(path, file.data))
    return Status(Status::UNREADABLE, path, "cannot read the file");

  std::string error;
  const x509::PKCS12Status status =
      x509::readKeyFile(file.data, "", file.contents, error);

  if (status == x509::PKCS12_WRONG_PASSWORD) {
    file.locked = true;
    file.publicCertificates = x509::readPEMCertificates(file.data);
  } else if (status != x509::PKCS12_OK) {
    return Status(Status::INVALID, path, error);
  } else {
    file.available = nextAvailable++;
  }

  fileList.push_back(std::move(file));
  return Status();
}

Status Reader::unlock(size_t index, const std::string &password) {
  if (index >= fileList.size())
    return Status(Status::BAD_INDEX, std::string(), "no such file");

  File &file = fileList[index];

  if (!file.locked)
    return Status();

  x509::KeyFile contents;
  std::string error;
  const x509::PKCS12Status status =
      x509::readKeyFile(file.data, password, contents, error);

  if (status == x509::PKCS12_WRONG_PASSWORD)
    return Status(Status::WRONG_PASSWORD, file.path, error);

  if (status != x509::PKCS12_OK)
    return Status(Status::INVALID, file.path, error);

  file.contents = std::move(contents);
  file.locked = false;
  file.available = nextAvailable++;
  return Status();
}

std::vector<Entry> Reader::getIdentities() const {
  // The files of a keychain in the order of their contents, the keychains in
  // the order that they were given.
  std::vector<const File *> ordered;

  for (const File &file : fileList) {
    if (!file.locked)
      ordered.push_back(&file);
  }

  std::stable_sort(ordered.begin(), ordered.end(),
                   [](const File *a, const File *b) {
                     return a->keychain != b->keychain
                                ? a->keychain < b->keychain
                                : a->available < b->available;
                   });

  // The chains may go through certificates of every keychain.
  x509::KeyFile all;

  for (const File *file : ordered)
    all.certificates.insert(all.certificates.end(),
                            file->contents.certificates.begin(),
                            file->contents.certificates.end());

  std::vector<Entry> entries;
  std::set<util::Bytes> leaves;

  // The identities are built for the keys of one keychain at a time, in the
  // order of their files.
  for (size_t i = 0; i < ordered.size();) {
    const size_t keychain = ordered[i]->keychain;
    all.keys.clear();

    for (; i < ordered.size() && ordered[i]->keychain == keychain; ++i)
      all.keys.insert(all.keys.end(), ordered[i]->contents.keys.begin(),
                      ordered[i]->contents.keys.end());

    for (const x509::Identity &identity : x509::buildIdentities(all)) {
      if (leaves.insert(identity.chain.front().der).second)
        entries.push_back(Entry{identity, keychains[keychain]});
    }
  }

  return entries;
}

} // namespace keychain
