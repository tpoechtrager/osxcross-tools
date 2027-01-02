/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The check of a trust behind SecTrustEvaluateWithError (security.c). build.sh links Security with
// security-verify-none.c; optlibs/security.sh links it again with security-verify.c and LibreSSL.
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>

// The identifiers and properties of the policies, in security.c.
extern const CFStringRef kSecPolicyAppleX509Basic, kSecPolicyAppleSSL, kSecPolicyAppleRevocation, kSecPolicyOid,
    kSecPolicyName, kSecPolicyClient;

// kSecRevocationRequirePositiveResponse
enum { MrunSecRequireRevocation = 1 << 3 };

// What a trust holds, as CoreFoundation objects. A member that the caller does not set is NULL.
typedef struct {
  CFArrayRef certificates;       // CFData with the DER of each, the leaf first; NULL: never trusted
  CFArrayRef policies;           // CFDictionary as SecPolicyCopyProperties returns them; NULL: never trusted
  CFOptionFlags revocationFlags; // those of all revocation policies together
  CFDateRef date;                // NULL: now
  CFArrayRef hostAnchors;        // CFData with the CA certificates of the host. It is decoded once, in the first call
                                 // that has it, so it has to be the same in every call; NULL: none
  CFArrayRef anchors;            // CFData with the anchors of the caller; NULL: none
  bool anchorsOnly;              // hostAnchors do not count
} MrunSecTrustInput;

// Returns true only if the trust is trusted, and every failure returns false. CHAIN and ERROR may be NULL. CHAIN gets
// an array of CFData, the leaf first, as far as the chain was built, or NULL; the caller releases it. When the result
// is false, ERROR gets an error of kCFErrorDomainOSStatus, or NULL without memory; the caller releases it.
__attribute__((visibility("hidden"))) bool mrun_sec_verify(const MrunSecTrustInput* input, CFArrayRef* chain,
                                                           CFErrorRef* error);
