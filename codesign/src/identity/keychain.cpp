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

#include "identity/keychain.h"

#include <cctype>
#include <cstdlib>
#include <ctime>

#include "common/platform/platform.h"
#include "common/util/file.h"

namespace identity {

namespace {

const char *const KeyFileExtensions[] = {".p12", ".pfx", ".pem", ".cer",
                                         ".crt", ".der", ".key"};

std::string toLower(std::string text) {
  for (char &c : text)
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

  return text;
}

bool hasKeyFileExtension(const std::string &name) {
  const std::string lower = toLower(name);

  for (const char *extension : KeyFileExtensions) {
    const std::string suffix = extension;

    if (lower.size() > suffix.size() &&
        lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) ==
            0)
      return true;
  }

  return false;
}

bool isSHA1(const std::string &name) {
  if (name.size() != 40)
    return false;

  for (char c : name) {
    if (!isxdigit(static_cast<unsigned char>(c)))
      return false;
  }

  return true;
}

// A file of a keychain that needs a password.
struct LockedFile {
  std::string path;
  size_t keychain;
  util::Bytes data;
};

// An identity and the keychain that has its private key.
struct Entry {
  x509::Identity identity;
  std::string keychain;
};

class Search {
public:
  explicit Search(const std::vector<std::string> &keychains)
      : keychains(keychains), contents(keychains.size()) {}

  bool readKeychains(bool requireKeychains, std::string &error);
  // The identities of all keychains, each certificate once.
  std::vector<Entry> getEntries() const;
  bool unlock(std::string &error);

private:
  bool readFile(const std::string &path, size_t keychain,
                std::string &error);

  std::vector<std::string> keychains;
  std::vector<x509::KeyFile> contents;
  std::vector<LockedFile> locked;
};

bool Search::readKeychains(bool requireKeychains, std::string &error) {
  for (size_t i = 0; i < keychains.size(); ++i) {
    const std::string &path = keychains[i];

    if (util::isDirectory(path)) {
      std::vector<std::string> names;

      if (!util::listDirectory(path, names)) {
        error = path + ": cannot read the keychain";
        return false;
      }

      for (const std::string &name : names) {
        const std::string file = util::joinPath(path, name);

        if (hasKeyFileExtension(name) && util::isRegularFile(file) &&
            !readFile(file, i, error))
          return false;
      }
    } else if (util::isRegularFile(path)) {
      if (!readFile(path, i, error))
        return false;
    } else if (requireKeychains) {
      error = path + ": cannot read the keychain";
      return false;
    }
  }

  return true;
}

bool Search::readFile(const std::string &path, size_t keychain,
                      std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = path + ": cannot read the file";
    return false;
  }

  const x509::PKCS12Status status =
      x509::readKeyFile(data, "", contents[keychain], error);

  if (status == x509::PKCS12_WRONG_PASSWORD) {
    locked.push_back(LockedFile{path, keychain, data});
    return true;
  }

  if (status != x509::PKCS12_OK) {
    error = path + ": " + error;
    return false;
  }

  return true;
}

std::vector<Entry> Search::getEntries() const {
  // The chains may go through certificates of every keychain.
  x509::KeyFile all;

  for (const x509::KeyFile &keyFile : contents)
    all.certificates.insert(all.certificates.end(),
                            keyFile.certificates.begin(),
                            keyFile.certificates.end());

  std::vector<Entry> entries;

  for (size_t i = 0; i < contents.size(); ++i) {
    all.keys = contents[i].keys;

    for (const x509::Identity &identity : x509::buildIdentities(all)) {
      bool duplicate = false;

      for (const Entry &entry : entries)
        duplicate = duplicate || entry.identity.chain.front().der ==
                                     identity.chain.front().der;

      if (!duplicate)
        entries.push_back(Entry{identity, keychains[i]});
    }
  }

  return entries;
}

// The identities that -s 'name' selects among 'entries'.
std::vector<Entry> select(const std::vector<Entry> &entries,
                          const std::string &name) {
  const int64_t now = static_cast<int64_t>(time(nullptr));
  const std::string lowerName = toLower(name);
  std::vector<Entry> found;

  for (const Entry &entry : entries) {
    const x509::Certificate &leaf = entry.identity.chain.front();
    const bool matches =
        isSHA1(name)
            ? toLower(x509::getFingerprint(leaf)) == lowerName
            : toLower(leaf.commonName).find(lowerName) != std::string::npos;

    if (matches && leaf.notBefore <= now && now <= leaf.notAfter)
      found.push_back(entry);
  }

  return found;
}

bool Search::unlock(std::string &error) {
  if (locked.empty())
    return true;

  std::string password, path;
  const bool fromFile =
      platform::getEnvironment("OSXCROSS_CODESIGN_PASSWORD_FILE", path);
  const bool fromEnv =
      platform::getEnvironment("OSXCROSS_CODESIGN_PASSWORD", password);

  if (fromFile && fromEnv) {
    error = "set only one of OSXCROSS_CODESIGN_PASSWORD and "
            "OSXCROSS_CODESIGN_PASSWORD_FILE";
    return false;
  }

  if (fromFile) {
    util::Bytes data;

    if (!util::readFile(platform::normalizePath(path), data)) {
      error = "cannot read OSXCROSS_CODESIGN_PASSWORD_FILE";
      return false;
    }

    password = util::toString(data);

    if (!password.empty() && password.back() == '\n') {
      password.pop_back();

      if (!password.empty() && password.back() == '\r')
        password.pop_back();
    }
  }

  const bool prompt = !fromFile && !fromEnv;
  const int attempts = prompt ? 3 : 1;

  for (const LockedFile &file : locked) {
    if (prompt && (!platform::isTerminal(0) || !platform::isTerminal(2))) {
      error = file.path +
              ": the PKCS#12 file has a password; set "
              "OSXCROSS_CODESIGN_PASSWORD_FILE or use a terminal";
      return false;
    }

    x509::PKCS12Status status = x509::PKCS12_WRONG_PASSWORD;

    for (int i = 0; i < attempts && status == x509::PKCS12_WRONG_PASSWORD;
         ++i) {
      if (prompt && !platform::readPassword("Password for " + file.path +
                                            ": ", password)) {
        error = file.path + ": no password";
        return false;
      }

      status = x509::readKeyFile(file.data, password, contents[file.keychain],
                                 error);
    }

    if (status != x509::PKCS12_OK) {
      error = file.path + ": " + error;
      return false;
    }
  }

  locked.clear();
  return true;
}

} // unnamed namespace

std::string getDefaultKeychain() {
  const std::string config = platform::getConfigDirectory();
  return config.empty() ? config : config + "/osxcross/keychains";
}

bool findIdentity(const std::string &name,
                  const std::vector<std::string> &keychains,
                  x509::Identity &identity, std::string &error) {
  const std::string file = platform::normalizePath(name);

  if (util::isRegularFile(file)) {
    Search search(std::vector<std::string>(1, file));

    if (!search.readKeychains(/*requireKeychains=*/true, error) ||
        !search.unlock(error))
      return false;

    const std::vector<Entry> all = search.getEntries();

    if (all.size() != 1) {
      error = file + ": the file has " + std::to_string(all.size()) +
              " identities instead of one";
      return false;
    }

    identity = all.front().identity;
    return true;
  }

  std::vector<std::string> list = keychains;

  if (list.empty() && !getDefaultKeychain().empty())
    list.push_back(getDefaultKeychain());

  Search search(list);

  if (!search.readKeychains(/*requireKeychains=*/!keychains.empty(), error))
    return false;

  std::vector<Entry> found = select(search.getEntries(), name);

  // Files with a password are opened only if the others have no match.
  if (found.empty()) {
    if (!search.unlock(error))
      return false;

    found = select(search.getEntries(), name);
  }

  if (found.empty()) {
    error = name + ": no identity found";
    return false;
  }

  if (found.size() > 1) {
    error = name + ": ambiguous (matches \"" +
            found[0].identity.chain.front().commonName + "\" and \"" +
            found[1].identity.chain.front().commonName + "\" in " +
            found[0].keychain + ")";
    return false;
  }

  identity = found.front().identity;
  return true;
}

} // namespace identity
