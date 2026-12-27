/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// Replaces src/signing/trust.cpp in the tests: the profiles must chain to the
// root in the DER file that XB_TEST_PROFILE_ROOT names.

#include "signing/provider.h"

#include <cstdlib>

#include "common/base/util/file.h"

namespace signing {

profile::TrustSettings getProfileTrust() {
  profile::TrustSettings trust;
  const char *file = getenv("XB_TEST_PROFILE_ROOT");
  util::Bytes root;

  if (file && util::readFile(file, root))
    trust.roots.push_back(root);

  return trust;
}

} // namespace signing
