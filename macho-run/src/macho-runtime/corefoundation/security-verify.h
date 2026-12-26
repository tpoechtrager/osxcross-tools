// The check of a trust behind SecTrustEvaluateWithError (security.c). build.sh links Security with
// security-verify-none.c; optlibs/security.sh links it again with security-verify.c and LibreSSL.
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>

// What a trust holds, as CoreFoundation objects. A member that the caller does not set is NULL.
typedef struct {
  CFArrayRef certificates; // CFData with the DER of each, the leaf first; NULL: never trusted
  CFArrayRef policies;     // CFDictionary as SecPolicyCopyProperties returns them; NULL: never trusted
  CFDateRef date;          // NULL: now
} EmuSecTrustInput;

// Returns true only if the trust is trusted, and every failure returns false. CHAIN and ERROR may be NULL. CHAIN gets
// an array of CFData, the leaf first, or NULL; the caller releases it. When the result is false, ERROR gets an error
// of kCFErrorDomainOSStatus, or NULL without memory; the caller releases it.
__attribute__((visibility("hidden"))) bool emu_sec_verify(const EmuSecTrustInput* input, CFArrayRef* chain,
                                                          CFErrorRef* error);

// The answer as long as nothing can be verified: errSecServiceNotAvailable.
static inline bool emu_sec_unverified(CFArrayRef* chain, CFErrorRef* error) {
  if (chain) {
    *chain = NULL;
  }

  if (error) {
    const void* key = kCFErrorLocalizedDescriptionKey;
    const void* text = CFSTR("macho-run cannot verify certificates");

    *error = CFErrorCreateWithUserInfoKeysAndValues(NULL, kCFErrorDomainOSStatus, -67585, &key, &text, 1);
  }

  return false;
}
