//--- security-stand-in.c
/* Security, IOKit and CoreServices of the runtime: certificates and policies hold their data, and nothing is ever trusted.
   The lines up to "macho-run" print the same on macOS 27. */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <Security/Security.h>
#include <stdio.h>
#include <string.h>

extern OSStatus LSOpenCFURLRef(CFURLRef, CFURLRef*); /* CoreServices; the open SDK lacks the header */

static void message(OSStatus status) {
  CFStringRef s = SecCopyErrorMessageString(status, NULL);
  char text[200] = "-";

  if (s)
    CFStringGetCString(s, text, sizeof text, kCFStringEncodingUTF8);
  printf("%d: %s\n", (int)status, text);
}

int main(void) {
  static const UInt8 bad[] = {1, 2, 3}, der[] = {0x30, 0x03, 0x02, 0x01, 0x00};
  CFDataRef junk = CFDataCreate(NULL, bad, sizeof bad), data = CFDataCreate(NULL, der, sizeof der), copy;
  SecPolicyRef policy = SecPolicyCreateSSL(true, CFSTR("example.org"));
  CFDictionaryRef properties = SecPolicyCopyProperties(policy);
  SecCertificateRef certificate;
  SecTrustRef trust = NULL;
  CFErrorRef error = NULL;
  CFTypeRef found = NULL;
  io_iterator_t iterator = 7;
  CFMutableDictionaryRef matching = IOServiceMatching("NoSuchClass");
  const void* key = kSecClass;
  const void* value = kSecClassCertificate;
  CFDictionaryRef query;
  CFURLRef url = CFURLCreateWithString(NULL, CFSTR("no-such-scheme://x"), NULL);
  OSStatus r;

  setvbuf(stdout, NULL, _IONBF, 0);
  message(errSecItemNotFound);
  message(-12345);
  printf("junk: %d\n", SecCertificateCreateWithData(NULL, junk) == NULL);
  printf("policy: %d %d %ld\n", CFEqual(CFDictionaryGetValue(properties, kSecPolicyOid), kSecPolicyAppleSSL),
         CFEqual(CFDictionaryGetValue(properties, kSecPolicyName), CFSTR("example.org")), CFDictionaryGetCount(properties));
  r = SecTrustCreateWithCertificates(junk, policy, &trust);
  printf("trust of no certificate: %d\n", (int)r);
  printf("services: %d %d\n", IOServiceGetMatchingServices(0, matching, &iterator), iterator);
  printf("next: %d release: %d\n", IOIteratorNext(0), IOObjectRelease(0));
  printf("open: %d\n", (int)LSOpenCFURLRef(url, NULL));

  printf("macho-run\n");
  certificate = SecCertificateCreateWithData(NULL, data);
  copy = certificate ? SecCertificateCopyData(certificate) : NULL;
  printf("certificate: %d %d\n", copy && CFEqual(copy, data), certificate && CFGetTypeID(certificate) == SecCertificateGetTypeID());
  r = SecTrustCreateWithCertificates(certificate, policy, &trust);
  printf("trust: %d\n", (int)r);
  r = SecTrustEvaluateWithError(trust, &error);
  printf("trusted: %d, error: %d\n", (int)r, error != NULL);
  query = CFDictionaryCreate(NULL, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  r = SecItemCopyMatching(query, &found);
  printf("keychain: %d %d\n", (int)r, found == NULL);
  CFRelease(trust);
  CFRelease(certificate);
  CFRelease(policy);
  CFRelease(properties);
  return 0;
}
//--- security-stand-in.expected
-25300: The specified item could not be found in the keychain.
-12345: OSStatus -12345
junk: 1
policy: 1 1 2
trust of no certificate: -50
services: 0 0
next: 0 release: 0
open: -10814
macho-run
certificate: 1 1
trust: 0
trusted: 0, error: 1
keychain: -25300 1
