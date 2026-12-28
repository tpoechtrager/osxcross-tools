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

#include "common/crypto/identity/lookup.h"

#include <cctype>
#include <cstdlib>
#include <ctime>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/keychain/reader.h"

namespace identity {

namespace {

const char *const KeyFileExtensions[] = {".p12", ".pfx", ".pem", ".cer",
                                         ".crt", ".der", ".key"};

// Names and fingerprints match ignoring case, with tolower() as Apple's
// codesign does for the names it compares.
std::string lowercaseForIdentityMatch(std::string text) {
  for (char &c : text)
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

  return text;
}

bool hasKeyFileExtension(const std::string &name) {
  const std::string lower = util::asciiLower(name);

  for (const char *extension : KeyFileExtensions) {
    const std::string suffix = extension;

    if (lower.size() > suffix.size() && util::endsWith(lower, suffix))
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

std::string describe(const keychain::Status &status) {
  return status.path + ": " + status.message;
}

// Reads the files of the keychains. A directory contributes its files with
// one of the extensions of KeyFileExtensions; with 'requireKeychains' a
// keychain that is neither a directory nor a file is an error.
bool readKeychains(keychain::Reader &reader,
                   const std::vector<std::string> &keychains,
                   bool requireKeychains, const LookupPolicy &policy,
                   std::string &error) {
  for (size_t i = 0; i < keychains.size(); ++i) {
    const std::string &path = keychains[i];
    std::vector<std::string> files;

    if (util::isDirectory(path)) {
      std::vector<std::string> names;

      if (!util::listDirectory(path, names)) {
        error = path + ": cannot read the keychain";
        return false;
      }

      for (const std::string &name : names) {
        const std::string file = util::joinPath(path, name);

        if (hasKeyFileExtension(name) && util::isRegularFile(file))
          files.push_back(file);
      }
    } else if (util::isRegularFile(path)) {
      files.push_back(path);
    } else if (requireKeychains) {
      error = path + ": cannot read the keychain";
      return false;
    }

    if (policy.filesRead) {
      if (util::isDirectory(path))
        policy.filesRead->push_back(path);

      policy.filesRead->insert(policy.filesRead->end(), files.begin(),
                               files.end());
    }

    for (const std::string &file : files) {
      const keychain::Status status = reader.addFile(i, file);

      if (!status.ok()) {
        error = describe(status);
        return false;
      }
    }
  }

  return true;
}

// Opens the files with a password among 'indices': the password of the file
// variable or of the password variable of the policy (one try per file), or
// else asked at the terminal for each file (three tries). A file that cannot
// be opened stays locked and the others are still tried; 'error' is the reason
// of the first one. False only if the variables cannot be used.
bool unlock(keychain::Reader &reader, const std::vector<size_t> &indices,
            const LookupPolicy &policy, std::string &error) {
  if (indices.empty())
    return true;

  std::string password, path;
  const bool fromFile =
      platform::getEnvironment(policy.passwordFileVariable, path);
  const bool fromEnv =
      platform::getEnvironment(policy.passwordVariable, password);

  if (fromFile && fromEnv) {
    error = "set only one of " + policy.passwordVariable + " and " +
            policy.passwordFileVariable;
    return false;
  }

  if (fromFile) {
    util::Bytes data;

    if (policy.filesRead)
      policy.filesRead->push_back(platform::normalizePath(path));

    if (!util::readFile(platform::normalizePath(path), data)) {
      error = "cannot read " + policy.passwordFileVariable;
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

  for (size_t index : indices) {
    const std::string file = reader.files()[index].path;
    std::string reason;

    if (prompt && (!platform::isTerminal(0) || !platform::isTerminal(2))) {
      const util::Bytes &data = reader.files()[index].data;
      const bool pem =
          util::toString(data).find("-----BEGIN ") != std::string::npos;
      reason = file +
               (pem ? ": the private key has a password; set "
                    : ": the PKCS#12 file has a password; set ") +
               policy.passwordFileVariable + " or use a terminal";

      if (error.empty())
        error = reason;

      continue;
    }

    keychain::Status status(keychain::Status::WRONG_PASSWORD, file, "");

    for (int i = 0;
         i < attempts && status.code == keychain::Status::WRONG_PASSWORD;
         ++i) {
      if (prompt && !platform::readPassword("Password for " + file + ": ",
                                            password)) {
        status = keychain::Status(keychain::Status::INVALID, file,
                                  "no password");
        break;
      }

      status = reader.unlock(index, password);
    }

    if (!status.ok() && error.empty())
      error = describe(status);
  }

  return true;
}

// What the certificates that a locked file has in the clear say about it, in
// the order in which the files are opened for a name.
enum LockedFile {
  SHOWS_THE_NAME,         // a certificate that 'name' selects
  SHOWS_NOTHING,          // PKCS#12, or a PEM file without certificates
  SHOWS_OTHER_CERTIFICATES
};

LockedFile classify(const keychain::File &file, const std::string &name) {
  const std::string lowerName = lowercaseForIdentityMatch(name);

  for (const x509::Certificate &certificate : file.publicCertificates) {
    const bool matches =
        isSHA1(name)
            ? lowercaseForIdentityMatch(x509::getFingerprint(certificate)) ==
                  lowerName
            : lowercaseForIdentityMatch(certificate.commonName)
                      .find(lowerName) != std::string::npos;

    if (matches)
      return SHOWS_THE_NAME;
  }

  return file.publicCertificates.empty() ? SHOWS_NOTHING
                                         : SHOWS_OTHER_CERTIFICATES;
}

// The indices of the locked files of this kind.
std::vector<size_t> getLockedFiles(const keychain::Reader &reader,
                                   const std::string &name, LockedFile kind) {
  std::vector<size_t> indices;

  for (size_t i = 0; i < reader.files().size(); ++i) {
    if (reader.files()[i].locked && classify(reader.files()[i], name) == kind)
      indices.push_back(i);
  }

  return indices;
}

// Keeps of 'found' those whose common name is 'name': written the same way, or
// else with another case. All of them stay if there is none.
void preferExactName(std::vector<keychain::Entry> &found,
                     const std::string &name) {
  for (bool ignoreCase : {false, true}) {
    std::vector<keychain::Entry> exact;

    for (const keychain::Entry &entry : found) {
      const std::string &commonName =
          entry.identity.chain.front().commonName;

      if (ignoreCase ? lowercaseForIdentityMatch(commonName) ==
                           lowercaseForIdentityMatch(name)
                     : commonName == name)
        exact.push_back(entry);
    }

    if (!exact.empty()) {
      found = exact;
      return;
    }
  }
}

// The identities that 'name' selects among 'entries'.
std::vector<keychain::Entry> select(
    const std::vector<keychain::Entry> &entries, const std::string &name,
    const LookupPolicy &policy) {
  const int64_t now = static_cast<int64_t>(time(nullptr));
  const std::string lowerName = lowercaseForIdentityMatch(name);
  std::vector<keychain::Entry> found;

  // Every name contains the empty one, which an unset variable gives.
  if (name.empty())
    return found;

  for (const keychain::Entry &entry : entries) {
    const x509::Certificate &leaf = entry.identity.chain.front();

    if (policy.isEligible && !policy.isEligible(leaf))
      continue;

    const bool matches =
        isSHA1(name)
            ? lowercaseForIdentityMatch(x509::getFingerprint(leaf)) ==
                  lowerName
            : lowercaseForIdentityMatch(leaf.commonName).find(lowerName) !=
                  std::string::npos;

    if (matches && leaf.notBefore <= now && now <= leaf.notAfter)
      found.push_back(entry);
  }

  preferExactName(found, name);
  return found;
}

// Adds to 'certificates', which are those of the files, the built-in ones
// that are issuers of the leaf or of one of them, and to 'anchors' the roots
// among those. The certificates of the files stay the only ones of their
// names. False if nothing was added.
bool addBuiltin(const LookupPolicy &policy, const x509::Certificate &leaf,
                std::vector<x509::Certificate> &certificates,
                std::vector<util::Bytes> &anchors) {
  const size_t fileCount = certificates.size();
  std::vector<x509::Certificate> builtin;
  std::vector<bool> isRoot;
  std::string ignored;

  for (const auto *list :
       {&policy.builtinIntermediates, &policy.builtinRoots}) {
    for (const util::Bytes &der : *list) {
      x509::Certificate certificate;

      if (x509::parseCertificate(der, certificate, ignored)) {
        builtin.push_back(certificate);
        isRoot.push_back(list == &policy.builtinRoots);
      }
    }
  }

  std::vector<x509::Certificate> pending(certificates);
  pending.push_back(leaf);

  while (!pending.empty()) {
    const x509::Certificate certificate = pending.back();
    pending.pop_back();

    if (certificate.issuer == certificate.subjectName ||
        certificate.authorityKeyIdentifier.empty())
      continue;

    bool supplied = false;

    for (size_t i = 0; i < fileCount; ++i) {
      supplied =
          supplied || certificates[i].subjectName == certificate.issuer;
    }

    if (supplied)
      continue;

    for (size_t i = 0; i < builtin.size(); ++i) {
      const x509::Certificate &issuer = builtin[i];
      bool added = false;

      for (size_t n = fileCount; n < certificates.size(); ++n)
        added = added || certificates[n].der == issuer.der;

      if (added || issuer.subjectName != certificate.issuer ||
          issuer.subjectKeyIdentifier != certificate.authorityKeyIdentifier ||
          !x509::isSignedBy(certificate, issuer, ignored))
        continue;

      certificates.push_back(issuer);
      pending.push_back(issuer);

      if (isRoot[i])
        anchors.push_back(issuer.der);
    }
  }

  return certificates.size() > fileCount;
}

// Replaces the chain of the identity by one from the certificates of all
// files, and if that is not enough also from the built-in ones, that leads to
// a self-signed certificate and satisfies the policy.
bool completeChain(const keychain::Reader &reader, const LookupPolicy &policy,
                   x509::Identity &identity, std::string &error) {
  std::vector<x509::Certificate> certificates;
  std::vector<util::Bytes> anchors;
  trust::Policy chainPolicy = policy.chain;
  chainPolicy.time = static_cast<int64_t>(time(nullptr));
  chainPolicy.ignoreValidity = false;

  for (const keychain::File &file : reader.files()) {
    for (const auto *list :
         {&file.contents.certificates, &file.publicCertificates}) {
      // unlock() fills 'contents' and leaves the other list.
      if (list == &file.publicCertificates && !file.locked)
        continue;

      for (const x509::Certificate &certificate : *list) {
        certificates.push_back(certificate);

        if (certificate.issuer == certificate.subjectName)
          anchors.push_back(certificate.der);
      }
    }
  }

  const x509::Certificate leaf = identity.chain.front();
  std::string reason;

  // Valid issuers first; then also expired ones.
  const auto verify = [&]() {
    for (bool ignoreValidity : {false, true}) {
      chainPolicy.ignoreValidity = ignoreValidity;

      if (trust::verifyChain(leaf, certificates, anchors, chainPolicy,
                             identity.chain, reason))
        return true;
    }

    return false;
  };

  if (verify())
    return true;

  // A chain that the built-in certificates do not complete either gets the
  // message about the files.
  const std::vector<x509::Certificate> fromFiles = certificates;
  const std::string filesReason = reason;

  if (addBuiltin(policy, leaf, certificates, anchors)) {
    if (verify())
      return true;

    certificates = fromFiles;
    reason = filesReason;
  }

  // The chain of buildIdentities() ends where an issuer is missing.
  const x509::Certificate &last = identity.chain.back();
  bool missing = last.issuer != last.subjectName;

  for (const x509::Certificate &certificate : certificates)
    missing = missing && certificate.subjectName != last.issuer;

  if (!missing) {
    error = reason;
    return false;
  }

  error = "the certificate of the issuer \"" +
          x509::getCommonName(last.issuer) + "\" of \"" + last.commonName +
          "\" is missing; put it into the file or the keychain directory";

  // The files with a password are only opened for an identity.
  std::string locked;

  for (const keychain::File &file : reader.files()) {
    if (file.locked)
      locked += (locked.empty() ? "" : ", ") + file.path;
  }

  if (!locked.empty())
    error += " (not opened, because another file has the identity, and with "
             "a password: " + locked + ")";

  return false;
}

// Why there is no identity for 'name' if the reason is a key of a type
// without support: a certificate that 'name' selects has such a key type and
// there is such a key. The file of the certificate is preferred. Empty if
// that is not the reason.
std::string getUnsupportedKeyError(const keychain::Reader &reader,
                                   const std::string &name) {
  const std::string lowerName = lowercaseForIdentityMatch(name);
  const keychain::File *keyFile = nullptr;
  bool selected = false;

  for (const keychain::File &file : reader.files()) {
    bool hasCertificate = false;

    for (const auto *list :
         {&file.contents.certificates, &file.publicCertificates}) {
      for (const x509::Certificate &certificate : *list) {
        if (certificate.keyType != x509::UNKNOWN_KEY_TYPE)
          continue;

        hasCertificate =
            hasCertificate ||
            (isSHA1(name)
                 ? lowercaseForIdentityMatch(
                       x509::getFingerprint(certificate)) == lowerName
                 : lowercaseForIdentityMatch(certificate.commonName)
                           .find(lowerName) != std::string::npos);
      }
    }

    selected = selected || hasCertificate;

    if (!file.contents.unsupportedKey.empty() &&
        (!keyFile || hasCertificate))
      keyFile = &file;
  }

  return selected && keyFile
             ? keyFile->path + ": " + keyFile->contents.unsupportedKey
             : std::string();
}

// The certificates of the files of 'reader' with the common name 'name'.
std::vector<x509::Certificate> selectCertificates(
    const keychain::Reader &reader, const std::string &name) {
  const std::string lowerName = lowercaseForIdentityMatch(name);
  std::vector<x509::Certificate> found;

  for (const keychain::File &file : reader.files()) {
    for (const auto *list :
         {&file.contents.certificates, &file.publicCertificates}) {
      for (const x509::Certificate &certificate : *list) {
        if (lowercaseForIdentityMatch(certificate.commonName) == lowerName)
          found.push_back(certificate);
      }
    }
  }

  return found;
}

} // unnamed namespace

std::string getDefaultKeychain() {
  const std::string config = platform::getConfigDirectory();
  return config.empty() ? config : config + "/osxcross/keychains";
}

bool findIdentity(const std::string &name,
                  const std::vector<std::string> &keychains,
                  const LookupPolicy &policy, x509::Identity &identity,
                  std::string &error, std::string *source) {
  error.clear();
  const std::string file = platform::normalizePath(name);

  if (util::isRegularFile(file)) {
    keychain::Reader reader(std::vector<std::string>(1, file));

    // The one file is locked or not; its index is 0.
    if (!readKeychains(reader, std::vector<std::string>(1, file),
                       /*requireKeychains=*/true, policy,
                       error) ||
        (reader.files().front().locked &&
         !unlock(reader, std::vector<size_t>(1, 0), policy, error)) ||
        !error.empty())
      return false;

    const std::vector<keychain::Entry> all = reader.getIdentities();
    const std::string &unsupported =
        reader.files().front().contents.unsupportedKey;

    if (all.empty() && !unsupported.empty()) {
      error = file + ": " + unsupported;
      return false;
    }

    if (all.size() != 1) {
      error = file + ": the file has " + std::to_string(all.size()) +
              " identities instead of one";
      return false;
    }

    if (policy.isEligible &&
        !policy.isEligible(all.front().identity.chain.front())) {
      error = file + ": " + policy.ineligibleMessage;
      return false;
    }

    const x509::Certificate &leaf = all.front().identity.chain.front();
    const int64_t now = static_cast<int64_t>(time(nullptr));

    if (now < leaf.notBefore || now > leaf.notAfter) {
      error = file + ": the certificate \"" + leaf.commonName + "\" " +
              (now < leaf.notBefore ? "is not valid yet" : "has expired");
      return false;
    }

    identity = all.front().identity;

    if (!completeChain(reader, policy, identity, error)) {
      error = file + ": " + error;
      return false;
    }

    if (source)
      *source = file;

    return true;
  }

  std::vector<std::string> list = keychains;

  if (list.empty() && !getDefaultKeychain().empty())
    list.push_back(getDefaultKeychain());

  keychain::Reader reader(list);

  if (!readKeychains(reader, list, /*requireKeychains=*/!keychains.empty(),
                     policy, error))
    return false;

  std::vector<keychain::Entry> found =
      select(reader.getIdentities(), name, policy);

  // Files with a password are opened only if the others have no match, and
  // only as many kinds of them as it takes to find one.
  std::string locked;

  for (LockedFile kind :
       {SHOWS_THE_NAME, SHOWS_NOTHING, SHOWS_OTHER_CERTIFICATES}) {
    if (!found.empty() || name.empty())
      break;

    if (!unlock(reader, getLockedFiles(reader, name, kind), policy, locked)) {
      error = locked;
      return false;
    }

    found = select(reader.getIdentities(), name, policy);
  }

  if (found.empty()) {
    error = name.empty() ? std::string() : getUnsupportedKeyError(reader, name);

    if (error.empty())
      error = locked.empty() ? name + ": no identity found" : locked;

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

  if (!completeChain(reader, policy, identity, error)) {
    error = name + ": " + error;
    return false;
  }

  if (source)
    *source = found.front().keychain;

  return true;
}

bool findCertificates(const std::string &name,
                      const std::vector<std::string> &keychains,
                      const LookupPolicy &policy,
                      std::vector<x509::Certificate> &found,
                      std::string &error) {
  std::vector<std::string> list = keychains;
  error.clear();

  if (list.empty() && !getDefaultKeychain().empty())
    list.push_back(getDefaultKeychain());

  keychain::Reader reader(list);

  if (!readKeychains(reader, list, /*requireKeychains=*/!keychains.empty(),
                     policy, error))
    return false;

  std::vector<x509::Certificate> matches = selectCertificates(reader, name);
  std::string locked;

  if (matches.empty()) {
    std::vector<size_t> indices;

    for (size_t i = 0; i < reader.files().size(); ++i) {
      if (reader.files()[i].locked)
        indices.push_back(i);
    }

    if (!unlock(reader, indices, policy, locked)) {
      error = locked;
      return false;
    }

    matches = selectCertificates(reader, name);
  }

  if (matches.empty()) {
    for (const auto *builtin :
         {&policy.builtinIntermediates, &policy.builtinRoots}) {
      for (const util::Bytes &der : *builtin) {
        x509::Certificate certificate;
        std::string ignored;

        if (x509::parseCertificate(der, certificate, ignored) &&
            lowercaseForIdentityMatch(certificate.commonName) ==
                lowercaseForIdentityMatch(name))
          matches.push_back(certificate);
      }
    }
  }

  if (matches.empty()) {
    error = locked.empty() ? name + ": no certificate found" : locked;
    return false;
  }

  const int64_t now = static_cast<int64_t>(time(nullptr));
  std::vector<x509::Certificate> valid;

  for (const x509::Certificate &certificate : matches) {
    if (certificate.notBefore <= now && now <= certificate.notAfter)
      valid.push_back(certificate);
  }

  const std::vector<x509::Certificate> &taken = valid.empty() ? matches : valid;
  found.insert(found.end(), taken.begin(), taken.end());
  return true;
}

} // namespace identity
