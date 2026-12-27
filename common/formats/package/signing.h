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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_SIGNING_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_SIGNING_H

// Prepares the signature of an installer package: the identity and the time
// stamp, as XarWriter and signXar() take them.

#include <cstdint>
#include <string>

#include "common/base/http/stream.h"
#include "common/crypto/identity/installer.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/file-list.h"

namespace package {

struct SigningRequest {
  SigningRequest()
      : timestamp(true), timestampVariable(nullptr), connector(nullptr),
        signingTime(0) {}

  identity::InstallerRequest identity;
  bool timestamp; // false: --timestamp=none
  // The URL of --timestamp=<url>, or empty: that of the environment variable
  // of the program, else Apple's authority.
  std::string timestampURL;
  const char *timestampVariable;
  // For https URLs; the program passes its TLS layer.
  http::Connector *connector;
  int64_t signingTime; // seconds since 1970
};

// Applies --timestamp, --timestamp=none or --timestamp=<url> (extension).
void applyTimestampOption(const std::string &value, bool hasValue,
                          SigningRequest &request);

class InstallerSigning {
public:
  InstallerSigning() {}
  InstallerSigning(const InstallerSigning &) = delete;
  InstallerSigning &operator=(const InstallerSigning &) = delete;

  // Finds the identity and sets up the time stamp, which is asked for while
  // the archive is signed. False with the message for the user.
  bool prepare(const SigningRequest &request, std::string &error);

  // Of the prepared signature; it refers to this object.
  const archive::XarSignSettings &getSettings() const { return settings; }
  const identity::InstallerIdentity &getSigner() const { return signer; }
  // The identity, keychain and password files that were read, and the
  // keychain directories.
  const FileList &getInputs() const { return inputs; }

private:
  identity::InstallerIdentity signer;
  archive::XarSignSettings settings;
  FileList inputs;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_SIGNING_H
