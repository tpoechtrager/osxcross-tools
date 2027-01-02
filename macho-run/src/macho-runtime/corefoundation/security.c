/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Security.framework as far as command-line programs need it to load and to go on without a keychain: certificates and
// policies as objects that hold their data, the CA certificates of the host as the anchors of the system, and errors for
// the rest. There is no keychain. The calls that evaluate a trust ask mrun_sec_verify (security-verify.h).
#include <CoreFoundation/CoreFoundation.h>
#include <CFRuntime.h>
#include <dispatch/dispatch.h>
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
STRING(kSecPolicyAppleX509Basic, "1.2.840.113635.100.1.2")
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

// SecTrustResultType
enum { ResultInvalid = 0, ResultUnspecified = 4, ResultRecoverableTrustFailure = 5 };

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

// What a trust was created with and what the setters changed, and the chain of the last evaluation, NULL without one.
// Whether the trust was trusted is not kept: every call that needs it evaluates again.
typedef struct {
  Object object;          // the certificates of the caller
  CFArrayRef policies;    // NULL if the caller gave none
  CFDateRef date;         // to verify at, NULL for the time of the evaluation
  CFArrayRef anchors;     // of the caller, NULL if not set
  Boolean anchorsOnly;    // the anchors of the host do not count
  CFMutableArrayRef kept; // every certificate that was set as an anchor, see certificateWithData
  CFArrayRef chain;
  uint64_t generation; // counts the changes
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

  if (t->anchors) {
    CFRelease(t->anchors);
  }

  if (t->kept) {
    CFRelease(t->kept);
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

  // A copy, as the caller may write to a mutable string afterwards. Anything else is a name that no certificate
  // matches.
  if (d && hostname) {
    CFTypeRef name = CFGetTypeID(hostname) == CFStringGetTypeID() ? CFStringCreateCopy(NULL, hostname)
                                                                  : (CFTypeRef)CFRetain(kCFNull);

    if (name) {
      CFDictionarySetValue(d, kSecPolicyName, name);
      CFRelease(name);
    } else {
      CFRelease(d);
      d = NULL;
    }
  }

  if (d && !server) {
    CFDictionarySetValue(d, kSecPolicyClient, kCFBooleanTrue);
  }

  return create(&policyType, sizeof(Policy), d);
}

EXPORT CFTypeRef SecPolicyCreateBasicX509(void) {
  return create(&policyType, sizeof(Policy), properties(kSecPolicyAppleX509Basic));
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

// An array whose elements are all of TYPE.
static Boolean isArrayOf(CFTypeRef array, const CFTypeID* type) {
  if (!array || CFGetTypeID(array) != CFArrayGetTypeID()) {
    return 0;
  }

  for (CFIndex i = 0; i < CFArrayGetCount(array); i++) {
    if (!is(CFArrayGetValueAtIndex(array, i), type)) {
      return 0;
    }
  }

  return 1;
}

// A policy, or an array of at least one.
static Boolean isPolicyList(CFTypeRef policies) {
  return is(policies, &policyType) || (isArrayOf(policies, &policyType) && CFArrayGetCount(policies));
}

// An array that holds its own references: that of the caller may have no callbacks.
static CFArrayRef copyList(CFArrayRef list) {
  CFMutableArrayRef copy = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);

  for (CFIndex i = 0; copy && i < CFArrayGetCount(list); i++) {
    CFArrayAppendValue(copy, CFArrayGetValueAtIndex(list, i));
  }

  return copy;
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

    list = copyList(certificates);
  }

  if (list && policies) {
    kept = is(policies, &policyType) ? CFArrayCreate(NULL, &policies, 1, &kCFTypeArrayCallBacks) : copyList(policies);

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
    mrun_host_certificates(addAnchor, NULL);
    anchorData = copyValues(anchors);
  }
}

// The certificate with that data in LIST, which may be NULL.
static CFTypeRef findData(CFArrayRef list, CFDataRef data) {
  for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
    CFTypeRef certificate = CFArrayGetValueAtIndex(list, i);

    if (CFEqual(((const Object*)certificate)->value, data)) {
      return certificate;
    }
  }

  return NULL;
}

// A chain has only certificates of the trust and anchors, which live as long as the trust, so that those
// that SecTrustGetCertificateAtIndex returns live on when the chain is replaced. Anchors of the caller stay in kept
// when others are set. The caller holds trustLock.
static CFTypeRef certificateWithData(const Trust* t, CFDataRef data) {
  CFTypeRef certificate = findData(t->object.value, data);

  if (!certificate) {
    certificate = findData(t->kept, data);
  }

  return certificate ? certificate : findData(anchors, data);
}

// The chain of mrun_sec_verify as certificates, or the leaf of the trust if there is none.
static CFArrayRef createChain(const Trust* t, CFArrayRef data) {
  CFMutableArrayRef chain = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);

  for (CFIndex i = 0; chain && data && i < CFArrayGetCount(data); i++) {
    CFTypeRef certificate = certificateWithData(t, CFArrayGetValueAtIndex(data, i));

    if (certificate) {
      CFArrayAppendValue(chain, certificate);
    }
  }

  if (chain && !CFArrayGetCount(chain)) {
    CFArrayAppendValue(chain, CFArrayGetValueAtIndex(t->object.value, 0));
  }

  return chain;
}

static bool evaluate(Trust* t, CFErrorRef* error) {
  CFArrayRef data = NULL;
  CFOptionFlags flags = 0;

  pthread_once(&anchorsOnce, loadAnchors);
  pthread_mutex_lock(&trustLock);

  CFDateRef date = t->date ? CFRetain(t->date) : NULL;
  CFArrayRef policies = t->policies ? CFRetain(t->policies) : NULL;
  CFArrayRef custom = t->anchors ? CFRetain(t->anchors) : NULL;
  Boolean only = t->anchorsOnly;
  uint64_t generation = t->generation;

  pthread_mutex_unlock(&trustLock);

  for (CFIndex i = 0; policies && i < CFArrayGetCount(policies); i++) {
    flags |= ((const Policy*)CFArrayGetValueAtIndex(policies, i))->flags;
  }

  const MrunSecTrustInput input = {
      .certificates = copyValues(t->object.value),
      .policies = copyValues(policies),
      .revocationFlags = flags,
      .date = date,
      .hostAnchors = anchorData,
      .anchors = copyValues(custom),
      .anchorsOnly = only,
  };
  bool trusted = mrun_sec_verify(&input, &data, error);

  pthread_mutex_lock(&trustLock);

  CFArrayRef chain = createChain(t, data), old = chain;

  // Not if a setter was called meanwhile: the chain is that of the old settings.
  if (t->generation == generation) {
    old = t->chain;
    t->chain = chain;
  }

  pthread_mutex_unlock(&trustLock);

  const CFTypeRef owned[] = {input.certificates, input.policies, input.anchors, date, policies, custom, data, old};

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

static uint32_t resultOf(Trust* t) {
  return evaluate(t, NULL) ? ResultUnspecified : ResultRecoverableTrustFailure;
}

// The older call. As on macOS, it succeeds also for a trust that is not trusted: the result says so.
EXPORT OSStatus SecTrustEvaluate(CFTypeRef trust, uint32_t* result) {
  if (result) {
    *result = ResultInvalid;
  }

  if (!is(trust, &trustType)) {
    return Param;
  }

  if (result) {
    *result = resultOf((Trust*)trust);
  }

  return Success;
}

// As on macOS, a trust that was not evaluated is evaluated now.
EXPORT OSStatus SecTrustGetTrustResult(CFTypeRef trust, uint32_t* result) {
  if (!is(trust, &trustType) || !result) {
    return Param;
  }

  *result = resultOf((Trust*)trust);
  return Success;
}

// The callback runs on the queue after the call has returned. Unlike macOS, the caller does not have to be on it.
EXPORT OSStatus SecTrustEvaluateAsyncWithError(CFTypeRef trust, dispatch_queue_t queue,
                                               void (^callback)(CFTypeRef, bool, CFErrorRef)) {
  if (!is(trust, &trustType) || !queue || !callback) {
    return Param;
  }

  CFRetain(trust);
  dispatch_async(queue, ^{
    CFErrorRef error = NULL;
    bool trusted = evaluate((Trust*)trust, &error);

    callback(trust, trusted, error);

    if (error) {
      CFRelease(error);
    }

    CFRelease(trust);
  });
  return Success;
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

// The setters take trustLock and end with changed, which releases it: the chain of the last evaluation does not count
// any more.
static OSStatus changed(Trust* t) {
  CFArrayRef chain = t->chain;

  t->chain = NULL;
  t->generation++;
  pthread_mutex_unlock(&trustLock);

  if (chain) {
    CFRelease(chain);
  }

  return Success;
}

EXPORT OSStatus SecTrustSetVerifyDate(CFTypeRef trust, CFDateRef date) {
  if (!is(trust, &trustType) || !date || CFGetTypeID(date) != CFDateGetTypeID()) {
    return Param;
  }

  Trust* t = (Trust*)trust;

  pthread_mutex_lock(&trustLock);

  CFDateRef old = t->date;

  t->date = CFRetain(date);

  OSStatus status = changed(t);

  if (old) {
    CFRelease(old);
  }

  return status;
}

EXPORT OSStatus SecTrustSetPolicies(CFTypeRef trust, CFTypeRef policies) {
  if (!is(trust, &trustType) || !policies || !isPolicyList(policies)) {
    return Param;
  }

  CFArrayRef list = is(policies, &policyType) ? CFArrayCreate(NULL, &policies, 1, &kCFTypeArrayCallBacks)
                                              : copyList(policies);

  if (!list) {
    return Param;
  }

  Trust* t = (Trust*)trust;

  pthread_mutex_lock(&trustLock);

  CFArrayRef old = t->policies;

  t->policies = list;

  OSStatus status = changed(t);

  if (old) {
    CFRelease(old);
  }

  return status;
}

// As measured on macOS 27.3: a list, also an empty one, replaces the anchors of the host until
// SecTrustSetAnchorCertificatesOnly(false) is called after it, and NULL returns to those of the host alone.
EXPORT OSStatus SecTrustSetAnchorCertificates(CFTypeRef trust, CFArrayRef certificates) {
  if (!is(trust, &trustType) || (certificates && !isArrayOf(certificates, &certificateType))) {
    return Param;
  }

  CFArrayRef list = certificates ? copyList(certificates) : NULL;

  if (certificates && !list) {
    return Param;
  }

  Trust* t = (Trust*)trust;

  pthread_mutex_lock(&trustLock);

  if (list && !t->kept) {
    t->kept = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  }

  if (list && !t->kept) {
    pthread_mutex_unlock(&trustLock);
    CFRelease(list);
    return Param;
  }

  // Each certificate once, so that setting the same anchors again takes no memory.
  for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
    CFTypeRef certificate = CFArrayGetValueAtIndex(list, i);

    if (!findData(t->kept, ((const Object*)certificate)->value)) {
      CFArrayAppendValue(t->kept, certificate);
    }
  }

  CFArrayRef old = t->anchors;

  t->anchors = list;
  t->anchorsOnly = list != NULL;

  OSStatus status = changed(t);

  if (old) {
    CFRelease(old);
  }

  return status;
}

EXPORT OSStatus SecTrustSetAnchorCertificatesOnly(CFTypeRef trust, Boolean only) {
  if (!is(trust, &trustType)) {
    return Param;
  }

  Trust* t = (Trust*)trust;

  pthread_mutex_lock(&trustLock);
  t->anchorsOnly = only != 0;
  return changed(t);
}

// Nothing is fetched, whether it is allowed or not.
EXPORT OSStatus SecTrustSetNetworkFetchAllowed(CFTypeRef trust, Boolean allowed) {
  (void)allowed;
  return is(trust, &trustType) ? Success : Param;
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
