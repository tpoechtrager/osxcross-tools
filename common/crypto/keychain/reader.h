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

#ifndef OSXCROSS_COMMON_CRYPTO_KEYCHAIN_READER_H
#define OSXCROSS_COMMON_CRYPTO_KEYCHAIN_READER_H

// The files of keychains and the identities in them. A keychain is what the
// caller names: a file or a directory of files. The reader knows only files.
// Which files a directory contributes, which keychain may be missing, where
// passwords come from and which identity is wanted are the decisions of the
// caller.
//
// Each file is read into one record. The record has the keychain that the
// file came from (the one that was given, which may be a directory), its
// path, its data and its keys and certificates. A PKCS#12 file that needs a
// password, or a PEM file with encrypted keys, is locked: its record has no
// keys and no contents, so it gives no identity, until unlock() opens it.
//
// The identities are separate from the records. An identity is a private
// key with a certificate of its public key and the chain to the root. The
// chains are built from the certificates of all records of all keychains, so
// the key, its certificate and the issuers may be in separate files, also in
// separate keychains. An identity keeps the keychain of its private key.

#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/x509/x509.h"

namespace keychain {

// The result of reading or opening a file: OK, or what failed, for which
// file, with the message of the step that failed (a lower case message
// without a trailing period, as elsewhere in common/).
struct Status {
  enum Code {
    OK,
    UNREADABLE,    // the file cannot be read
    INVALID,       // not PEM, DER or PKCS#12, or damaged
    WRONG_PASSWORD, // unlock(): the file stays locked
    BAD_INDEX       // a keychain or file index out of range (a caller error)
  };

  Status() : code(OK) {}
  Status(Code code, const std::string &path, const std::string &message)
      : code(code), path(path), message(message) {}

  bool ok() const { return code == OK; }

  Code code;
  std::string path;
  std::string message;
};

// One file of a keychain.
struct File {
  File() : keychain(0), locked(false), available(0) {}

  size_t keychain; // the index in the list that the reader was given
  std::string path;
  util::Bytes data;
  bool locked;
  // Empty while the file is locked.
  x509::KeyFile contents;
  // The certificates that a locked PEM file has in the clear.
  std::vector<x509::Certificate> publicCertificates;
  // The order in which the contents became available: that of the files
  // that needed no password is the order of addFile(), and then come those
  // that unlock() opened, in the order of the calls.
  size_t available;
};

// An identity and the keychain that has its private key.
struct Entry {
  x509::Identity identity;
  std::string keychain;
};

class Reader {
public:
  // 'keychains' are the keychains as they were given, in order. They are
  // only names here; the files of a keychain are added one by one.
  explicit Reader(const std::vector<std::string> &keychains)
      : keychains(keychains), nextAvailable(0) {}

  // Reads the file 'path' of the keychain with the index 'keychain' in the
  // list of the constructor. A file that needs a password is added as
  // a locked record and is not an error. For any other failure the status
  // says what failed and no record is added. BAD_INDEX: 'keychain' is not an
  // index of the list.
  Status addFile(size_t keychain, const std::string &path);

  // The records, in the order of addFile().
  const std::vector<File> &files() const { return fileList; }

  // Opens the locked file with the index 'file' (in files()) with the
  // password. WRONG_PASSWORD leaves the file locked, so that the caller can
  // try again. INVALID is a PKCS#12 file with content that cannot be used.
  // BAD_INDEX: 'file' is not an index of files().
  Status unlock(size_t file, const std::string &password);

  // The identities of all keychains, in the order of the keychains and, in
  // a keychain, of the 'available' order of its files, then of the keys of a
  // file and of the certificates of each key. An identity whose leaf
  // certificate (its DER) was seen before is left out, so the first one
  // stays.
  std::vector<Entry> getIdentities() const;

private:
  std::vector<std::string> keychains;
  std::vector<File> fileList;
  size_t nextAvailable;
};

} // namespace keychain

#endif // OSXCROSS_COMMON_CRYPTO_KEYCHAIN_READER_H
