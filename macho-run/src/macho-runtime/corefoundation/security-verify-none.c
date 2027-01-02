/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// mrun_sec_verify of a Security without LibreSSL (CORE=1, or the library security was left out): nothing is trusted.
#include "security-verify.h"

bool mrun_sec_verify(const MrunSecTrustInput* input, CFArrayRef* chain, CFErrorRef* error) {
  (void)input;

  if (chain) {
    *chain = NULL;
  }

  if (error) {
    const void* key = kCFErrorLocalizedDescriptionKey;
    const void* text = CFSTR("macho-run cannot verify certificates");

    // errSecServiceNotAvailable
    *error = CFErrorCreateWithUserInfoKeysAndValues(NULL, kCFErrorDomainOSStatus, -67585, &key, &text, 1);
  }

  return false;
}
