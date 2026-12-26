// emu_sec_verify with LibreSSL. The checks and the trust anchors are not there yet, so nothing is trusted: the
// certificates are parsed and the path check of LibreSSL runs on an empty store, and its result is not used.
#include <openssl/x509.h>

#include "security-verify.h"

bool emu_sec_verify(const EmuSecTrustInput* input, CFArrayRef* chain, CFErrorRef* error) {
  X509_STORE* store = X509_STORE_new();
  X509_STORE_CTX* context = X509_STORE_CTX_new();
  STACK_OF(X509)* certificates = sk_X509_new_null();
  CFIndex count = input->certificates ? CFArrayGetCount(input->certificates) : 0;

  for (CFIndex i = 0; certificates && i < count; i++) {
    CFDataRef data = CFArrayGetValueAtIndex(input->certificates, i);
    const unsigned char* p = CFDataGetBytePtr(data);
    X509* certificate = d2i_X509(NULL, &p, CFDataGetLength(data));

    if (!certificate || !sk_X509_push(certificates, certificate)) {
      X509_free(certificate);
      break;
    }
  }

  if (store && context && certificates && count && sk_X509_num(certificates) == count &&
      X509_STORE_CTX_init(context, store, sk_X509_value(certificates, 0), certificates)) {
    (void)X509_verify_cert(context);
  }

  X509_STORE_CTX_free(context);
  X509_STORE_free(store);
  sk_X509_pop_free(certificates, X509_free);
  return emu_sec_unverified(chain, error);
}
