// Security.framework as far as command-line programs need it to load and to go on without a keychain: certificates and
// policies as objects that hold their data, the CA certificates of the host as the anchors of the system, and errors for
// the rest. There is no keychain. SecTrustEvaluateWithError asks emu_sec_verify (security-verify.h).
#include <CoreFoundation/CoreFoundation.h>
#include <CFRuntime.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "host-certificates.h"
#include "security-verify.h"

#define EXPORT __attribute__((visibility("default")))
#define STRING(name, value) EXPORT const CFStringRef name = CFSTR(value);

STRING(kSecClass, "class")
STRING(kSecClassCertificate, "cert")
STRING(kSecMatchLimit, "m_Limit")
STRING(kSecMatchLimitAll, "m_LimitAll")
STRING(kSecReturnRef, "r_Ref")
STRING(kSecPolicyAppleSSL, "1.2.840.113635.100.1.3")
STRING(kSecPolicyAppleRevocation, "1.2.840.113635.100.1.21")
STRING(kSecPolicyOid, "SecPolicyOid")
STRING(kSecPolicyName, "SecPolicyName")
STRING(kSecPolicyClient, "SecPolicyClient")

enum {
  Success = 0,
  Unimplemented = -4,
  Param = -50,
  NotAvailable = -25291,
  NoTrustSettings = -25263,
  ItemNotFound = -25300,
  NoDefaultKeychain = -25307,
  ServiceNotAvailable = -67585,
};

// The domains of the trust settings and the formats of SecItemExport.
enum { DomainSystem = 2 };
enum { FormatUnknown = 0, FormatX509 = 9 };

// A certificate holds its DER data, a policy its properties, a trust the certificates of the caller.
typedef struct {
  CFRuntimeBase base;
  CFTypeRef value;
} Object;

// The flags of a revocation policy. Apple does not give them out with the properties.
typedef struct {
  Object object;
  CFOptionFlags flags;
} Policy;

// The policies, NULL if the caller gave none, the date to verify at, NULL for the time of the evaluation, and the chain
// of the last evaluation, NULL without one. The lock is for the date and the chain. Whether the trust was trusted is
// not kept: every call evaluates again.
typedef struct {
  Object object;
  CFArrayRef policies;
  CFDateRef date;
  CFArrayRef chain;
} Trust;

static pthread_mutex_t trustLock = PTHREAD_MUTEX_INITIALIZER;

static CFTypeID certificateType, policyType, trustType;
static pthread_once_t once = PTHREAD_ONCE_INIT;

static void finalize(CFTypeRef object) {
  CFTypeRef value = ((const Object*)object)->value;

  if (value) {
    CFRelease(value);
  }
}

static Boolean equal(CFTypeRef a, CFTypeRef b) {
  return CFEqual(((const Object*)a)->value, ((const Object*)b)->value);
}

static Boolean policyEqual(CFTypeRef a, CFTypeRef b) {
  return ((const Policy*)a)->flags == ((const Policy*)b)->flags && equal(a, b);
}

static void trustFinalize(CFTypeRef object) {
  const Trust* t = object;

  if (t->policies) {
    CFRelease(t->policies);
  }

  if (t->date) {
    CFRelease(t->date);
  }

  if (t->chain) {
    CFRelease(t->chain);
  }

  finalize(object);
}

static CFHashCode hash(CFTypeRef object) {
  return CFHash(((const Object*)object)->value);
}

static const CFRuntimeClass certificateClass = {.className = "SecCertificate", .finalize = finalize, .equal = equal, .hash = hash};
static const CFRuntimeClass policyClass = {.className = "SecPolicy", .finalize = finalize, .equal = policyEqual, .hash = hash};
static const CFRuntimeClass trustClass = {.className = "SecTrust", .finalize = trustFinalize};

static void registerTypes(void) {
  certificateType = _CFRuntimeRegisterClass(&certificateClass);
  policyType = _CFRuntimeRegisterClass(&policyClass);
  trustType = _CFRuntimeRegisterClass(&trustClass);
}

static CFTypeID typeOf(const CFTypeID* type) {
  pthread_once(&once, registerTypes);
  return *type;
}

// Takes over the reference to VALUE. SIZE is that of the object's struct, whose other members start as zero.
static CFTypeRef create(const CFTypeID* type, size_t size, CFTypeRef value) {
  Object* o = value ? (Object*)_CFRuntimeCreateInstance(NULL, typeOf(type), size - sizeof(CFRuntimeBase), NULL) : NULL;

  if (o) {
    o->value = value;
  } else if (value) {
    CFRelease(value);
  }

  return o;
}

static Boolean is(CFTypeRef object, const CFTypeID* type) {
  return object && CFGetTypeID(object) == typeOf(type);
}

EXPORT CFTypeID SecCertificateGetTypeID(void) {
  return typeOf(&certificateType);
}

EXPORT CFTypeID SecPolicyGetTypeID(void) {
  return typeOf(&policyType);
}

EXPORT CFTypeID SecTrustGetTypeID(void) {
  return typeOf(&trustType);
}

// Only the outer SEQUENCE of the DER data is checked: its length has to be that of the data.
static Boolean isSequence(CFDataRef data) {
  const uint8_t* p = CFDataGetBytePtr(data);
  CFIndex n = CFDataGetLength(data), length = 0, head = 2;

  if (n < 2 || p[0] != 0x30) {
    return 0;
  }

  if (p[1] < 0x80) {
    length = p[1];
  } else {
    int bytes = p[1] & 0x7f;

    if (!bytes || bytes > 4 || n < 2 + bytes) {
      return 0;
    }

    for (int i = 0; i < bytes; i++) {
      length = length << 8 | p[2 + i];
    }

    head += bytes;
  }

  return length == n - head;
}

EXPORT CFTypeRef SecCertificateCreateWithData(CFAllocatorRef allocator, CFDataRef data) {
  return data && isSequence(data) ? create(&certificateType, sizeof(Object), CFDataCreateCopy(allocator, data)) : NULL;
}

EXPORT CFDataRef SecCertificateCopyData(CFTypeRef certificate) {
  return is(certificate, &certificateType) ? CFRetain(((const Object*)certificate)->value) : NULL;
}

static CFMutableDictionaryRef properties(CFStringRef oid) {
  CFMutableDictionaryRef d =
      CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);

  if (d) {
    CFDictionarySetValue(d, kSecPolicyOid, oid);
  }

  return d;
}

EXPORT CFTypeRef SecPolicyCreateSSL(Boolean server, CFStringRef hostname) {
  CFMutableDictionaryRef d = properties(kSecPolicyAppleSSL);

  if (d && hostname) {
    CFDictionarySetValue(d, kSecPolicyName, hostname);
  }

  if (d && !server) {
    CFDictionarySetValue(d, kSecPolicyClient, kCFBooleanTrue);
  }

  return create(&policyType, sizeof(Policy), d);
}

EXPORT CFTypeRef SecPolicyCreateRevocation(CFOptionFlags flags) {
  CFTypeRef policy = create(&policyType, sizeof(Policy), properties(kSecPolicyAppleRevocation));

  if (policy) {
    ((Policy*)policy)->flags = flags;
  }

  return policy;
}

EXPORT CFDictionaryRef SecPolicyCopyProperties(CFTypeRef policy) {
  return is(policy, &policyType) ? CFDictionaryCreateCopy(NULL, ((const Object*)policy)->value) : NULL;
}

// A policy, or an array of at least one.
static Boolean isPolicyList(CFTypeRef policies) {
  if (is(policies, &policyType)) {
    return 1;
  }

  if (CFGetTypeID(policies) != CFArrayGetTypeID() || !CFArrayGetCount(policies)) {
    return 0;
  }

  for (CFIndex i = 0; i < CFArrayGetCount(policies); i++) {
    if (!is(CFArrayGetValueAtIndex(policies, i), &policyType)) {
      return 0;
    }
  }

  return 1;
}

EXPORT OSStatus SecTrustCreateWithCertificates(CFTypeRef certificates, CFTypeRef policies, CFTypeRef* trust) {
  CFArrayRef list = NULL, kept = NULL;

  if (!trust) {
    return Param;
  }

  *trust = NULL;

  if (policies && !isPolicyList(policies)) {
    return Param;
  }

  if (is(certificates, &certificateType)) {
    list = CFArrayCreate(NULL, &certificates, 1, &kCFTypeArrayCallBacks);
  } else if (certificates && CFGetTypeID(certificates) == CFArrayGetTypeID() && CFArrayGetCount(certificates) > 0) {
    for (CFIndex i = 0; i < CFArrayGetCount(certificates); i++) {
      if (!is(CFArrayGetValueAtIndex(certificates, i), &certificateType)) {
        return Param;
      }
    }

    list = CFArrayCreateCopy(NULL, certificates);
  }

  if (list && policies) {
    kept = is(policies, &policyType) ? CFArrayCreate(NULL, &policies, 1, &kCFTypeArrayCallBacks)
                                     : CFArrayCreateCopy(NULL, policies);

    if (!kept) {
      CFRelease(list);
      return Param;
    }
  }

  *trust = create(&trustType, sizeof(Trust), list);

  if (*trust) {
    ((Trust*)*trust)->policies = kept;
  } else if (kept) {
    CFRelease(kept);
  }

  return *trust ? Success : Param;
}

EXPORT CFStringRef SecCopyErrorMessageString(OSStatus status, void* reserved) {
  static const struct {
    OSStatus status;
    CFStringRef text;
  } known[] = {
      {Success, CFSTR("No error.")},
      {Unimplemented, CFSTR("Function or operation not implemented.")},
      {Param, CFSTR("One or more parameters passed to a function were not valid.")},
      {NoTrustSettings, CFSTR("No Trust Settings were found.")},
      {NotAvailable, CFSTR("No keychain is available. You may need to restart your computer.")},
      {ItemNotFound, CFSTR("The specified item could not be found in the keychain.")},
      {NoDefaultKeychain, CFSTR("A default keychain could not be found.")},
      {ServiceNotAvailable, CFSTR("The required service is not available.")},
  };

  (void)reserved;

  for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
    if (known[i].status == status) {
      return CFRetain(known[i].text);
    }
  }

  return CFStringCreateWithFormat(NULL, NULL, CFSTR("OSStatus %d"), (int)status);
}

// What certificates and policies hold, in an array.
static CFArrayRef copyValues(CFArrayRef objects) {
  CFMutableArrayRef values = objects ? CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks) : NULL;

  for (CFIndex i = 0; values && i < CFArrayGetCount(objects); i++) {
    CFArrayAppendValue(values, ((const Object*)CFArrayGetValueAtIndex(objects, i))->value);
  }

  return values;
}

// The CA certificates of the host (host-certificates.c) are the anchors of the system domain and of every trust. They
// are read once; the array and the set hold the same certificates, and are empty on a host without any. anchorData has
// their DER data.
static CFMutableArrayRef anchors;
static CFMutableSetRef anchorSet;
static CFArrayRef anchorData;
static pthread_once_t anchorsOnce = PTHREAD_ONCE_INIT;

static void addAnchor(void* context, const uint8_t* der, size_t size) {
  CFDataRef data = CFDataCreate(NULL, der, (CFIndex)size);
  CFTypeRef certificate = data ? SecCertificateCreateWithData(NULL, data) : NULL;

  (void)context;

  if (certificate && !CFSetContainsValue(anchorSet, certificate)) {
    CFSetAddValue(anchorSet, certificate);
    CFArrayAppendValue(anchors, certificate);
  }

  if (certificate) {
    CFRelease(certificate);
  }

  if (data) {
    CFRelease(data);
  }
}

static void loadAnchors(void) {
  anchors = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  anchorSet = CFSetCreateMutable(NULL, 0, &kCFTypeSetCallBacks);

  if (anchors && anchorSet) {
    emu_host_certificates(addAnchor, NULL);
    anchorData = copyValues(anchors);
  }
}

// The certificate with that data among those of the trust and the anchors. A chain has no others, so that the
// certificates that SecTrustGetCertificateAtIndex returns live on when the chain of the trust is replaced.
static CFTypeRef certificateWithData(CFArrayRef certificates, CFDataRef data) {
  for (CFIndex i = 0; i < CFArrayGetCount(certificates); i++) {
    CFTypeRef certificate = CFArrayGetValueAtIndex(certificates, i);

    if (CFEqual(((const Object*)certificate)->value, data)) {
      return certificate;
    }
  }

  for (CFIndex i = 0; anchors && i < CFArrayGetCount(anchors); i++) {
    CFTypeRef certificate = CFArrayGetValueAtIndex(anchors, i);

    if (CFEqual(((const Object*)certificate)->value, data)) {
      return certificate;
    }
  }

  return NULL;
}

// The chain of emu_sec_verify as certificates, or the leaf of the trust if there is none.
static CFArrayRef createChain(CFArrayRef certificates, CFArrayRef data) {
  CFMutableArrayRef chain = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);

  for (CFIndex i = 0; chain && data && i < CFArrayGetCount(data); i++) {
    CFTypeRef certificate = certificateWithData(certificates, CFArrayGetValueAtIndex(data, i));

    if (certificate) {
      CFArrayAppendValue(chain, certificate);
    }
  }

  if (chain && !CFArrayGetCount(chain)) {
    CFArrayAppendValue(chain, CFArrayGetValueAtIndex(certificates, 0));
  }

  return chain;
}

static bool evaluate(Trust* t, CFErrorRef* error) {
  CFArrayRef certificates = t->object.value, data = NULL;
  CFOptionFlags flags = 0;

  pthread_once(&anchorsOnce, loadAnchors);
  pthread_mutex_lock(&trustLock);

  CFDateRef date = t->date ? CFRetain(t->date) : NULL;

  pthread_mutex_unlock(&trustLock);

  for (CFIndex i = 0; t->policies && i < CFArrayGetCount(t->policies); i++) {
    flags |= ((const Policy*)CFArrayGetValueAtIndex(t->policies, i))->flags;
  }

  const EmuSecTrustInput input = {
      .certificates = copyValues(certificates),
      .policies = copyValues(t->policies),
      .revocationFlags = flags,
      .date = date,
      .hostAnchors = anchorData,
  };
  bool trusted = emu_sec_verify(&input, &data, error);
  CFArrayRef chain = createChain(certificates, data), old = chain;

  pthread_mutex_lock(&trustLock);

  // Not if another thread has set a date meanwhile: the chain is that of the old one.
  if (t->date == date) {
    old = t->chain;
    t->chain = chain;
  }

  pthread_mutex_unlock(&trustLock);

  const CFTypeRef owned[] = {input.certificates, input.policies, date, data, old};

  for (size_t i = 0; i < sizeof owned / sizeof *owned; i++) {
    if (owned[i]) {
      CFRelease(owned[i]);
    }
  }

  return trusted;
}

EXPORT bool SecTrustEvaluateWithError(CFTypeRef trust, CFErrorRef* error) {
  if (error) {
    *error = NULL;
  }

  if (!is(trust, &trustType)) {
    if (error) {
      *error = CFErrorCreate(NULL, kCFErrorDomainOSStatus, Param, NULL);
    }

    return false;
  }

  return evaluate((Trust*)trust, error);
}

// The older call. The result of a trust that was not evaluated is kSecTrustResultInvalid (0).
EXPORT OSStatus SecTrustEvaluate(CFTypeRef trust, uint32_t* result) {
  (void)trust;

  if (result) {
    *result = 0;
  }

  return ServiceNotAvailable;
}

// The chain of the last evaluation, whatever its result was. As on macOS, a trust without one is evaluated first.
EXPORT CFArrayRef SecTrustCopyCertificateChain(CFTypeRef trust) {
  if (!is(trust, &trustType)) {
    return NULL;
  }

  Trust* t = (Trust*)trust;

  for (int i = 0; i < 2; i++) {
    pthread_mutex_lock(&trustLock);

    CFArrayRef chain = t->chain ? CFRetain(t->chain) : NULL;

    pthread_mutex_unlock(&trustLock);

    if (chain) {
      return chain;
    }

    if (!i) {
      evaluate(t, NULL);
    }
  }

  return NULL;
}

// The calls for one certificate of that chain, for Go 1.18 to 1.24.
EXPORT CFIndex SecTrustGetCertificateCount(CFTypeRef trust) {
  CFArrayRef chain = SecTrustCopyCertificateChain(trust);
  CFIndex count = chain ? CFArrayGetCount(chain) : 0;

  if (chain) {
    CFRelease(chain);
  }

  return count;
}

EXPORT CFTypeRef SecTrustGetCertificateAtIndex(CFTypeRef trust, CFIndex index) {
  CFArrayRef chain = SecTrustCopyCertificateChain(trust);
  CFTypeRef certificate = chain && index >= 0 && index < CFArrayGetCount(chain) ? CFArrayGetValueAtIndex(chain, index) : NULL;

  if (chain) {
    CFRelease(chain);
  }

  return certificate;
}

// The chain of the last evaluation does not count any more.
EXPORT OSStatus SecTrustSetVerifyDate(CFTypeRef trust, CFDateRef date) {
  if (!is(trust, &trustType) || !date || CFGetTypeID(date) != CFDateGetTypeID()) {
    return Param;
  }

  Trust* t = (Trust*)trust;

  pthread_mutex_lock(&trustLock);

  CFDateRef oldDate = t->date;
  CFArrayRef oldChain = t->chain;

  t->date = CFRetain(date);
  t->chain = NULL;
  pthread_mutex_unlock(&trustLock);

  if (oldDate) {
    CFRelease(oldDate);
  }

  if (oldChain) {
    CFRelease(oldChain);
  }

  return Success;
}

EXPORT OSStatus SecTrustSetOCSPResponse(CFTypeRef trust, CFTypeRef response) {
  (void)response;
  return is(trust, &trustType) ? Success : Param;
}

EXPORT OSStatus SecTrustSettingsCopyCertificates(uint32_t domain, CFArrayRef* certificates) {
  if (certificates) {
    *certificates = NULL;
  }

  if (!certificates || domain > DomainSystem) {
    return Param;
  }

  if (domain != DomainSystem) {
    return NoTrustSettings;
  }

  pthread_once(&anchorsOnce, loadAnchors);

  if (!anchors || !anchorSet || !CFArrayGetCount(anchors)) {
    return NoTrustSettings;
  }

  *certificates = CFArrayCreateCopy(NULL, anchors);
  return *certificates ? Success : NoTrustSettings;
}

// An anchor of the system has empty settings, as on macOS: it is trusted for everything.
EXPORT OSStatus SecTrustSettingsCopyTrustSettings(CFTypeRef certificate, uint32_t domain, CFArrayRef* settings) {
  if (settings) {
    *settings = NULL;
  }

  if (!is(certificate, &certificateType) || !settings) {
    return Param;
  }

  if (domain == DomainSystem) {
    pthread_once(&anchorsOnce, loadAnchors);

    if (anchorSet && CFSetContainsValue(anchorSet, certificate)) {
      *settings = CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
    }
  }

  return *settings ? Success : ItemNotFound;
}

// The DER data of a certificate, without PEM armour. There are no other items or formats.
EXPORT OSStatus SecItemExport(CFTypeRef item, uint32_t format, uint32_t flags, const void* parameters, CFDataRef* data) {
  (void)parameters;

  if (data) {
    *data = NULL;
  }

  if (!is(item, &certificateType) || !data) {
    return Param;
  }

  if ((format != FormatUnknown && format != FormatX509) || flags) {
    return Unimplemented;
  }

  *data = SecCertificateCopyData(item);
  return Success;
}

EXPORT OSStatus SecItemCopyMatching(CFDictionaryRef query, CFTypeRef* result) {
  if (result) {
    *result = NULL;
  }

  return query ? ItemNotFound : Param;
}

EXPORT int SecRandomCopyBytes(const void* random, size_t count, void* bytes) {
  (void)random;
  arc4random_buf(bytes, count);
  return 0;
}

// The keychain calls. None of them has a keychain to work on.
EXPORT OSStatus SecKeychainCopyDomainDefault(int domain, CFTypeRef* keychain) {
  (void)domain;

  if (keychain) {
    *keychain = NULL;
  }

  return NoDefaultKeychain;
}

EXPORT OSStatus SecKeychainAddGenericPassword(CFTypeRef keychain, uint32_t serviceSize, const char* service,
                                              uint32_t accountSize, const char* account, uint32_t size, const void* data,
                                              CFTypeRef* item) {
  (void)keychain;
  (void)serviceSize;
  (void)service;
  (void)accountSize;
  (void)account;
  (void)size;
  (void)data;

  if (item) {
    *item = NULL;
  }

  return NotAvailable;
}

EXPORT OSStatus SecKeychainFindGenericPassword(CFTypeRef keychain, uint32_t serviceSize, const char* service,
                                               uint32_t accountSize, const char* account, uint32_t* size, void** data,
                                               CFTypeRef* item) {
  (void)keychain;
  (void)serviceSize;
  (void)service;
  (void)accountSize;
  (void)account;

  if (size) {
    *size = 0;
  }

  if (data) {
    *data = NULL;
  }

  if (item) {
    *item = NULL;
  }

  return ItemNotFound;
}

EXPORT OSStatus SecKeychainItemModifyAttributesAndData(CFTypeRef item, const void* attributes, uint32_t size,
                                                       const void* data) {
  (void)item;
  (void)attributes;
  (void)size;
  (void)data;
  return NotAvailable;
}

EXPORT OSStatus SecKeychainItemDelete(CFTypeRef item) {
  (void)item;
  return NotAvailable;
}

// No call here returns data that would have to be freed.
EXPORT OSStatus SecKeychainItemFreeContent(void* attributes, void* data) {
  (void)attributes;
  (void)data;
  return Success;
}
