// emu_sec_verify of a Security without LibreSSL (CORE=1, or the library security was left out).
#include "security-verify.h"

bool emu_sec_verify(const EmuSecTrustInput* input, CFArrayRef* chain, CFErrorRef* error) {
  (void)input;
  return emu_sec_unverified(chain, error);
}
