/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// mrun_sec_verify with LibreSSL, for the policies of TLS servers and clients and the basic X.509 policy. LibreSSL
// builds the path to an anchor and checks signatures, dates, name constraints and the certificates below the anchor.
// The checks here add what it leaves out, mostly for the anchor, and the rules of macOS for servers that need no
// other data. Not checked: Certificate Transparency, revocation, the public suffix list and the 398 days that macOS
// allows below its own anchors.
//
// Each step returns false and says why with fail(). mrun_sec_verify trusts only when all of them returned true.
#include <arpa/inet.h>
#include <math.h>
#include <openssl/err.h>
#include <openssl/objects.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>
#include <pthread.h>
#include <string.h>
#include <strings.h>

#include "security-verify.h"

// The codes of SecBase.h that macOS returns for the same failures.
enum {
  Param = -50,
  CreateChainFailed = -25318,
  ServiceNotAvailable = -67585,
  HostNameMismatch = -67602,
  UnknownCriticalExtension = -67603,
  NoBasicConstraints = -67604,
  NoBasicConstraintsCA = -67605,
  InvalidKeyUsage = -67608,
  InvalidExtendedKeyUsage = -67609,
  PathLengthExceeded = -67611,
  UnknownCertExtension = -67618,
  IncompleteRevocationCheck = -67635,
  InvalidSubjectName = -67655,
  InvalidName = -67689,
  UnsupportedKeySize = -67735,
  InvalidDigestAlgorithm = -67815,
  CertificateExpired = -67818,
  NotTrusted = -67843,
  ValidityPeriodTooLong = -67901,
  DuplicateExtension = -67903,
};

// macOS asks for an extended key usage and limits the validity only if the leaf is valid from this time on or later:
// 2019-06-30 23:00:00 UTC. The limit is 825 days and an hour. Both were measured on macOS 27.3.
enum { LeafRulesStart = 1561935600, MaxDays = 825, MaxSeconds = 3600 };

enum { MaxHostName = 253 };

// What the policies ask for: with neither server nor client, the basic policy.
typedef struct {
  bool server;
  bool client;
} Purposes;

typedef struct {
  STACK_OF(X509) * certificates; // of the caller, the leaf first
  const STACK_OF(X509) * host;   // the anchors of the host, NULL if they do not count
  STACK_OF(X509) * own;          // the anchors of the caller, NULL without any
  int purpose;                   // X509_PURPOSE_SSL_SERVER or _CLIENT, 0 for the basic policy
  X509_STORE* anchors;
  X509_STORE_CTX* context;
  STACK_OF(X509) * chain; // belongs to the context
  int code;               // why it is not trusted
  X509* culprit;          // the certificate at fault, or NULL
  const char* text;       // the end of the description, or NULL for that of the code
} Evaluation;

static bool fail(Evaluation* e, int code, X509* culprit) {
  e->code = code;
  e->culprit = culprit;
  return false;
}

static X509* leaf(const Evaluation* e) {
  return sk_X509_value(e->certificates, 0);
}

// Deeper than any certificate nests outside of what isDER does not look into.
enum { MaxDERDepth = 16 };

// LibreSSL reads BER, which another parser may read differently. Checks what DER asks of the element at P and, as far
// as LEVELS deep, of those inside it: definite lengths in their shortest form, a BOOLEAN of 0x00 or 0xff, and strings
// in one piece. Returns the size of the element, or 0 if it breaks a rule or does not fit into SIZE bytes. Like
// macOS 27.3, it does not look into a Name, the value of an otherName or a directoryName in an extension.
static size_t isDER(const uint8_t* p, size_t size, int levels) {
  // No tag of a certificate takes more than a byte.
  if (size < 2 || (p[0] & 0x1f) == 0x1f) {
    return 0;
  }

  size_t head = 2, length = p[1];

  if (length & 0x80) {
    size_t count = length & 0x7f;

    // No bytes: an indefinite length
    if (!count || count > 4 || count > size - 2 || !p[2]) {
      return 0;
    }

    length = 0;

    for (size_t i = 0; i < count; i++) {
      length = length << 8 | p[2 + i];
    }

    if (length < 0x80) {
      return 0;
    }

    head += count;
  }

  if (length > size - head) {
    return 0;
  }

  const uint8_t* content = p + head;
  bool universal = !(p[0] & 0xc0), constructed = p[0] & 0x20;
  int number = p[0] & 0x1f;

  // Of the universal types, SEQUENCE and SET are the constructed ones.
  if (universal && constructed != (number == V_ASN1_SEQUENCE || number == V_ASN1_SET)) {
    return 0;
  }

  if (p[0] == V_ASN1_BOOLEAN && (length != 1 || (content[0] != 0x00 && content[0] != 0xff))) {
    return 0;
  }

  // A string with a tag of the context, as a dNSName, that is made of strings
  if ((p[0] & 0xe0) == 0xa0 && length && content[0] < 0x20 && content[0] != V_ASN1_INTEGER &&
      content[0] != V_ASN1_OBJECT) {
    return 0;
  }

  bool isName = p[0] == 0x30 && length && content[0] == 0x31;                // a SEQUENCE of SETs
  bool isOtherName = p[0] == 0xa0 && length && content[0] == V_ASN1_OBJECT;
  bool isDirectoryName = p[0] == 0xa4;

  if (constructed && levels > 1 && !isName && !isOtherName && !isDirectoryName) {
    for (size_t at = 0; at < length;) {
      size_t n = isDER(content + at, length - at, levels - 1);

      if (!n) {
        return 0;
      }

      at += n;
    }
  }

  return head + length;
}

// The same for the values of the extensions that macOS reads; it takes anything in the others, and bytes after a
// value. LEVELS is as deep as it looks.
static bool hasDERValues(X509* certificate) {
  for (int i = 0; i < X509_get_ext_count(certificate); i++) {
    X509_EXTENSION* extension = X509_get_ext(certificate, i);
    const ASN1_OCTET_STRING* value = X509_EXTENSION_get_data(extension);
    int levels = MaxDERDepth;

    switch (OBJ_obj2nid(X509_EXTENSION_get_object(extension))) {
      case NID_authority_key_identifier:
        levels = 2;
        break;

      case NID_certificate_policies: // not the qualifiers
        levels = 3;
        break;

      case NID_basic_constraints:
      case NID_crl_distribution_points:
      case NID_ext_key_usage:
      case NID_info_access:
      case NID_inhibit_any_policy:
      case NID_key_usage:
      case NID_name_constraints:
      case NID_policy_constraints:
      case NID_policy_mappings:
      case NID_subject_alt_name:
      case NID_subject_key_identifier:
        break;

      default:
        continue;
    }

    if (!isDER(ASN1_STRING_get0_data(value), (size_t)ASN1_STRING_length(value), levels)) {
      return false;
    }
  }

  return true;
}

// Decodes a certificate. NULL if it is not DER as far as isDER and the outer part go.
static X509* decode(CFDataRef data) {
  const unsigned char* bytes = CFDataGetBytePtr(data);
  const unsigned char* p = bytes;
  unsigned char* again = NULL;
  long size = CFDataGetLength(data);

  if (isDER(bytes, (size_t)size, MaxDERDepth) != (size_t)size) {
    return NULL;
  }

  X509* certificate = d2i_X509(NULL, &p, size);

  if (certificate && (i2d_X509(certificate, &again) != size || memcmp(again, bytes, (size_t)size))) {
    X509_free(certificate);
    certificate = NULL;
  }

  free(again);
  return certificate;
}

// The anchors of the host, NULL without memory. A certificate that cannot be decoded is no anchor.
static const STACK_OF(X509) * decodeHost(CFArrayRef list) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  static STACK_OF(X509) * host;

  if (!list) {
    return NULL;
  }

  pthread_mutex_lock(&lock);

  if (!host) {
    STACK_OF(X509)* all = sk_X509_new_null();

    for (CFIndex i = 0; all && i < CFArrayGetCount(list); i++) {
      X509* certificate = decode(CFArrayGetValueAtIndex(list, i));

      if (!certificate) {
        continue;
      }

      // LibreSSL caches the extensions in the certificate, here and not in several threads at once.
      (void)X509_get_extension_flags(certificate);

      if (!sk_X509_push(all, certificate)) {
        X509_free(certificate);
        sk_X509_pop_free(all, X509_free);
        all = NULL;
      }
    }

    host = all;
  }

  pthread_mutex_unlock(&lock);
  return host;
}

// Every policy has to be one that is checked here, and one of them more than a revocation policy.
static bool checkPolicies(Evaluation* e, const MrunSecTrustInput* input, Purposes* purposes) {
  bool basic = false;

  e->text = "macho-run cannot verify certificates for this policy";

  for (CFIndex i = 0; input->policies && i < CFArrayGetCount(input->policies); i++) {
    CFDictionaryRef policy = CFArrayGetValueAtIndex(input->policies, i);
    CFTypeRef oid = CFDictionaryGetValue(policy, kSecPolicyOid);

    if (CFEqual(oid, kSecPolicyAppleSSL)) {
      if (CFDictionaryContainsKey(policy, kSecPolicyClient)) {
        purposes->client = true;
      } else {
        purposes->server = true;
      }
    } else if (CFEqual(oid, kSecPolicyAppleX509Basic)) {
      basic = true;
    } else if (!CFEqual(oid, kSecPolicyAppleRevocation)) {
      return fail(e, ServiceNotAvailable, NULL);
    }
  }

  if (!purposes->server && !purposes->client && !basic) {
    return fail(e, ServiceNotAvailable, NULL);
  }

  if (input->revocationFlags & MrunSecRequireRevocation) {
    e->text = "macho-run cannot check whether certificates were revoked";
    return fail(e, IncompleteRevocationCheck, NULL);
  }

  e->text = NULL;
  return true;
}

static bool readCertificates(Evaluation* e, CFArrayRef list) {
  CFIndex count = list ? CFArrayGetCount(list) : 0;

  e->certificates = sk_X509_new_null();

  if (!e->certificates || !count) {
    return fail(e, NotTrusted, NULL);
  }

  for (CFIndex i = 0; i < count; i++) {
    X509* certificate = decode(CFArrayGetValueAtIndex(list, i));

    if (!certificate || !sk_X509_push(e->certificates, certificate)) {
      X509_free(certificate);
      return fail(e, NotTrusted, leaf(e));
    }
  }

  return true;
}

static bool addAnchors(Evaluation* e, const STACK_OF(X509) * list) {
  for (int i = 0; i < sk_X509_num(list); i++) {
    if (!X509_STORE_add_cert(e->anchors, sk_X509_value(list, i))) {
      return fail(e, NotTrusted, leaf(e));
    }
  }

  return true;
}

// The anchors of the caller, and those of the host unless they do not count. A certificate that cannot be decoded is no
// anchor.
static bool readAnchors(Evaluation* e, const MrunSecTrustInput* input) {
  e->anchors = X509_STORE_new();

  if (!e->anchors) {
    return fail(e, NotTrusted, leaf(e));
  }

  if (!input->anchorsOnly) {
    e->host = decodeHost(input->hostAnchors);

    if (sk_X509_num(e->host) < 1 && !input->anchors) {
      e->text = "certificate is not trusted: macho-run found no CA certificates on the host";
      return fail(e, NotTrusted, leaf(e));
    }
  }

  if (input->anchors) {
    e->own = sk_X509_new_null();

    for (CFIndex i = 0; e->own && i < CFArrayGetCount(input->anchors); i++) {
      X509* certificate = decode(CFArrayGetValueAtIndex(input->anchors, i));

      if (certificate && !sk_X509_push(e->own, certificate)) {
        X509_free(certificate);
        return fail(e, NotTrusted, leaf(e));
      }
    }

    if (!e->own) {
      return fail(e, NotTrusted, leaf(e));
    }
  }

  return addAnchors(e, e->host) && addAnchors(e, e->own);
}

// The code for a certificate with extensions that LibreSSL calls invalid.
static int invalidExtension(X509* certificate) {
  for (int i = 0; i < X509_get_ext_count(certificate); i++) {
    if (X509_get_ext_by_OBJ(certificate, X509_EXTENSION_get_object(X509_get_ext(certificate, i)), i) >= 0) {
      return DuplicateExtension;
    }
  }

  return UnknownCertExtension;
}

// The code for a certificate that is no CA for TLS servers.
static int invalidCA(X509* certificate) {
  uint32_t flags = X509_get_extension_flags(certificate);

  if (!(flags & EXFLAG_BCONS)) {
    return NoBasicConstraints;
  }

  if (!(flags & EXFLAG_CA)) {
    return NoBasicConstraintsCA;
  }

  return X509_get_key_usage(certificate) & KU_KEY_CERT_SIGN ? InvalidExtendedKeyUsage : InvalidKeyUsage;
}

// LibreSSL passes over an issuer that it cannot use. Tells whether there is one among the candidates, and sets the
// code for it.
static bool explainIssuer(Evaluation* e, const STACK_OF(X509) * candidates, X509* subject) {
  for (int i = 0; i < sk_X509_num(candidates); i++) {
    X509* issuer = sk_X509_value(candidates, i);

    if (issuer == subject || X509_NAME_cmp(X509_get_subject_name(issuer), X509_get_issuer_name(subject))) {
      continue;
    }

    if (X509_get_extension_flags(issuer) & EXFLAG_INVALID) {
      fail(e, invalidExtension(issuer), issuer);
      return true;
    }

    if (!(X509_get_key_usage(issuer) & KU_KEY_CERT_SIGN)) {
      fail(e, invalidCA(issuer), issuer);
      return true;
    }
  }

  return false;
}

// Whether the extended key usage of the certificate includes the purpose of the evaluation.
static bool allowsPurpose(const Evaluation* e, X509* certificate) {
  uint32_t usage = e->purpose == X509_PURPOSE_SSL_CLIENT ? XKU_SSL_CLIENT : XKU_SSL_SERVER;

  return X509_get_extended_key_usage(certificate) & usage;
}

// Sets the code for the error of LibreSSL.
static bool explain(Evaluation* e) {
  int count = sk_X509_num(e->chain);
  X509* last = count > 0 ? sk_X509_value(e->chain, count - 1) : leaf(e);
  X509* current = X509_STORE_CTX_get_current_cert(e->context);

  if (!current) {
    current = leaf(e);
  }

  if (X509_get_extension_flags(leaf(e)) & EXFLAG_INVALID) {
    return fail(e, invalidExtension(leaf(e)), leaf(e));
  }

  switch (X509_STORE_CTX_get_error(e->context)) {
    case X509_V_ERR_CERT_NOT_YET_VALID:
    case X509_V_ERR_CERT_HAS_EXPIRED:
      return fail(e, CertificateExpired, current);

    case X509_V_ERR_EE_KEY_TOO_SMALL:
    case X509_V_ERR_CA_KEY_TOO_SMALL:
      return fail(e, UnsupportedKeySize, current);

    case X509_V_ERR_CA_MD_TOO_WEAK:
      return fail(e, InvalidDigestAlgorithm, current);

    case X509_V_ERR_INVALID_CA:
      return fail(e, invalidCA(current), current);

    case X509_V_ERR_INVALID_PURPOSE:
      return fail(e, allowsPurpose(e, current) ? InvalidKeyUsage : InvalidExtendedKeyUsage, current);

    case X509_V_ERR_UNHANDLED_CRITICAL_EXTENSION:
      return fail(e, UnknownCriticalExtension, current);

    case X509_V_ERR_PERMITTED_VIOLATION:
    case X509_V_ERR_EXCLUDED_VIOLATION:
    case X509_V_ERR_SUBTREE_MINMAX:
    case X509_V_ERR_UNSUPPORTED_CONSTRAINT_TYPE:
    case X509_V_ERR_UNSUPPORTED_CONSTRAINT_SYNTAX:
    case X509_V_ERR_UNSUPPORTED_NAME_SYNTAX:
      return fail(e, InvalidName, leaf(e));

    case X509_V_ERR_PATH_LENGTH_EXCEEDED:
      return fail(e, PathLengthExceeded, sk_X509_value(e->chain, X509_STORE_CTX_get_error_depth(e->context) - 1));

    case X509_V_ERR_INVALID_POLICY_EXTENSION:
      return fail(e, UnknownCertExtension, current);

    case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT:
    case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
      return fail(e, NotTrusted, last);

    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT:
    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
      if (explainIssuer(e, e->certificates, last) || explainIssuer(e, e->host, last) ||
          explainIssuer(e, e->own, last)) {
        return false;
      }

      return fail(e, X509_get_extension_flags(last) & EXFLAG_SI ? NotTrusted : CreateChainFailed, last);

    case X509_V_ERR_CERT_SIGNATURE_FAILURE:
      return fail(e, CreateChainFailed, last);

    default:
      return fail(e, NotTrusted, leaf(e));
  }
}

// Has LibreSSL find a path from the leaf to an anchor, which may also be an intermediate or the leaf itself.
static bool buildChain(Evaluation* e, CFDateRef date) {
  CFAbsoluteTime time = date ? CFDateGetAbsoluteTime(date) : CFAbsoluteTimeGetCurrent();

  // Not a number, or more than 3000 years from now
  if (!(fabs(time) < 1e11)) {
    return fail(e, Param, NULL);
  }

  X509_STORE_CTX_free(e->context);
  e->chain = NULL;
  e->context = X509_STORE_CTX_new();

  if (!e->context || !X509_STORE_CTX_init(e->context, e->anchors, leaf(e), e->certificates)) {
    return fail(e, NotTrusted, leaf(e));
  }

  X509_VERIFY_PARAM* param = X509_STORE_CTX_get0_param(e->context);

  // Strict: a CA needs basicConstraints. Level 2: at least 112 bits, so RSA from 2048 bits and no SHA-1. Without a
  // purpose, LibreSSL still checks that the certificates above the leaf are CAs.
  if (!X509_VERIFY_PARAM_set_flags(param, X509_V_FLAG_PARTIAL_CHAIN | X509_V_FLAG_X509_STRICT) ||
      (e->purpose && !X509_VERIFY_PARAM_set_purpose(param, e->purpose))) {
    return fail(e, NotTrusted, leaf(e));
  }

  X509_VERIFY_PARAM_set_auth_level(param, 2);
  X509_VERIFY_PARAM_set_time(param, (time_t)floor(time + kCFAbsoluteTimeIntervalSince1970));

  int result = X509_verify_cert(e->context);

  e->chain = X509_STORE_CTX_get0_chain(e->context);

  if (result != 1 || X509_STORE_CTX_get_error(e->context) != X509_V_OK || sk_X509_num(e->chain) < 1) {
    return explain(e);
  }

  return true;
}

// LibreSSL checks these for the certificates below the anchor only.
static bool checkAnchor(Evaluation* e) {
  int last = sk_X509_num(e->chain) - 1;
  X509* anchor = sk_X509_value(e->chain, last);

  if (X509_get_extension_flags(anchor) & EXFLAG_CRITICAL) {
    return fail(e, UnknownCriticalExtension, anchor);
  }

  // 1: a CA by its basicConstraints. Larger numbers are other signs of a CA. A leaf that is an anchor has nothing to
  // be checked here under the basic policy.
  int result = e->purpose ? X509_check_purpose(anchor, e->purpose, last > 0) : last > 0 ? X509_check_ca(anchor) : 1;

  if (result != 1) {
    bool allowed = allowsPurpose(e, anchor);

    return fail(e, last > 0 ? invalidCA(anchor) : allowed ? InvalidKeyUsage : InvalidExtendedKeyUsage, anchor);
  }

  return true;
}

// RSA, whose size LibreSSL checks, or one of three curves, by name and not as parameters.
static bool hasAllowedKey(X509* certificate) {
  EVP_PKEY* key = X509_get0_pubkey(certificate);
  X509_ALGOR* algorithm = NULL;
  const void* value = NULL;
  int type = V_ASN1_UNDEF;

  if (!key || !X509_PUBKEY_get0_param(NULL, NULL, NULL, &algorithm, X509_get_X509_PUBKEY(certificate))) {
    return false;
  }

  if (EVP_PKEY_id(key) == EVP_PKEY_RSA) {
    return true;
  }

  X509_ALGOR_get0(NULL, &type, &value, algorithm);

  if (EVP_PKEY_id(key) != EVP_PKEY_EC || type != V_ASN1_OBJECT) {
    return false;
  }

  int curve = OBJ_obj2nid(value);

  return curve == NID_X9_62_prime256v1 || curve == NID_secp384r1 || curve == NID_secp521r1;
}

// With this exponent, anyone can make a signature that the key accepts. LibreSSL takes such a key.
static bool hasExponentOne(X509* certificate) {
  EVP_PKEY* key = X509_get0_pubkey(certificate);
  const BIGNUM* exponent = NULL;

  if (!key || EVP_PKEY_id(key) != EVP_PKEY_RSA) {
    return false;
  }

  RSA_get0_key(EVP_PKEY_get0_RSA(key), NULL, &exponent, NULL);
  return !exponent || BN_is_one(exponent);
}

// macOS accepts nothing but URIs there.
static bool hasValidInfoAccess(X509* certificate) {
  int critical = 0;
  AUTHORITY_INFO_ACCESS* access = X509_get_ext_d2i(certificate, NID_info_access, &critical, NULL);
  bool valid = access || critical == -1; // -1: there is none

  for (int i = 0; i < sk_ACCESS_DESCRIPTION_num(access); i++) {
    valid = valid && sk_ACCESS_DESCRIPTION_value(access, i)->location->type == GEN_URI;
  }

  AUTHORITY_INFO_ACCESS_free(access);
  return valid;
}

// The issuer and serial number of the issuer's certificate belong together.
static bool hasValidAuthorityKey(X509* certificate) {
  int critical = 0;
  AUTHORITY_KEYID* key = X509_get_ext_d2i(certificate, NID_authority_key_identifier, &critical, NULL);
  bool valid = key ? !key->issuer == !key->serial : critical == -1;

  AUTHORITY_KEYID_free(key);
  return valid;
}

// Only a leaf may have an empty subject, and then has to say that its other names are what counts.
static bool hasValidSubject(X509* certificate, bool isLeaf) {
  if (X509_NAME_entry_count(X509_get_subject_name(certificate)) > 0) {
    return true;
  }

  int names = isLeaf ? X509_get_ext_by_NID(certificate, NID_subject_alt_name, -1) : -1;

  return names >= 0 && X509_EXTENSION_get_critical(X509_get_ext(certificate, names));
}

static bool areKnownNames(const STACK_OF(GENERAL_SUBTREE) * list) {
  for (int i = 0; i < sk_GENERAL_SUBTREE_num(list); i++) {
    switch (sk_GENERAL_SUBTREE_value(list, i)->base->type) {
      case GEN_DNS:
      case GEN_IPADD:
      case GEN_DIRNAME:
      case GEN_EMAIL:
      case GEN_URI:
        break;

      default:
        return false;
    }
  }

  return true;
}

// LibreSSL passes over name constraints of other kinds.
static bool hasKnownConstraints(X509* certificate) {
  int critical = 0;
  NAME_CONSTRAINTS* constraints = X509_get_ext_d2i(certificate, NID_name_constraints, &critical, NULL);
  bool known = constraints ? areKnownNames(constraints->permittedSubtrees) && areKnownNames(constraints->excludedSubtrees)
                           : critical == -1;

  NAME_CONSTRAINTS_free(constraints);
  return known;
}

static size_t lengthWithoutDot(const ASN1_STRING* name) {
  size_t length = (size_t)ASN1_STRING_length(name);

  return length && ASN1_STRING_get0_data(name)[length - 1] == '.' ? length - 1 : length;
}

// Whether NAME is one label below BASE, which starts with its dot.
static bool isOneLabelBelow(const ASN1_STRING* name, const unsigned char* base, size_t size) {
  const unsigned char* data = ASN1_STRING_get0_data(name);
  size_t length = lengthWithoutDot(name);
  const unsigned char* dot = memchr(data, '.', length);

  return dot && (size_t)(data + length - dot) == size && !strncasecmp((const char*)dot, (const char*)base, size);
}

// CVE-2025-61727: LibreSSL and macOS 27.3 compare the excluded DNS names of a CA with a name like *.example.com as it
// is written only, so that an excluded foo.example.com does not keep the leaf from being valid for that name. Refusing
// it is stricter than macOS on purpose.
static bool keepsExcludedNames(X509* ca, X509* certificate) {
  int caCritical = 0, critical = 0;
  NAME_CONSTRAINTS* constraints = X509_get_ext_d2i(ca, NID_name_constraints, &caCritical, NULL);
  GENERAL_NAMES* names = X509_get_ext_d2i(certificate, NID_subject_alt_name, &critical, NULL);
  bool keeps = (constraints || caCritical == -1) && (names || critical == -1); // -1: there is none

  for (int i = 0; keeps && constraints && i < sk_GENERAL_NAME_num(names); i++) {
    GENERAL_NAME* name = sk_GENERAL_NAME_value(names, i);

    if (name->type != GEN_DNS) {
      continue;
    }

    const unsigned char* data = ASN1_STRING_get0_data(name->d.dNSName);
    size_t length = lengthWithoutDot(name->d.dNSName);

    if (length < 2 || data[0] != '*' || data[1] != '.') {
      continue;
    }

    for (int j = 0; keeps && j < sk_GENERAL_SUBTREE_num(constraints->excludedSubtrees); j++) {
      GENERAL_NAME* excluded = sk_GENERAL_SUBTREE_value(constraints->excludedSubtrees, j)->base;

      keeps = excluded->type != GEN_DNS || !isOneLabelBelow(excluded->d.dNSName, data + 1, length - 1);
    }
  }

  NAME_CONSTRAINTS_free(constraints);
  GENERAL_NAMES_free(names);
  return keeps;
}

// LibreSSL does not check the path length of the anchor, and allows one CA too many above a leaf whose subject is that
// of its issuer.
static bool checkPathLength(Evaluation* e, int index) {
  X509* ca = sk_X509_value(e->chain, index);
  BASIC_CONSTRAINTS* constraints = X509_get_ext_d2i(ca, NID_basic_constraints, NULL, NULL);
  int below = 0;

  if (!constraints) {
    return fail(e, NoBasicConstraints, ca);
  }

  for (int i = 1; i < index; i++) {
    below += !(X509_get_extension_flags(sk_X509_value(e->chain, i)) & EXFLAG_SI);
  }

  // ASN1_INTEGER_get returns -1 for a number that is too large.
  bool exceeded = constraints->pathlen && below > ASN1_INTEGER_get(constraints->pathlen);

  BASIC_CONSTRAINTS_free(constraints);
  return exceeded ? fail(e, PathLengthExceeded, sk_X509_value(e->chain, index - 1)) : true;
}

static bool checkCertificates(Evaluation* e) {
  for (int i = 0; i < sk_X509_num(e->chain); i++) {
    X509* certificate = sk_X509_value(e->chain, i);

    if (!hasAllowedKey(certificate)) {
      return fail(e, UnsupportedKeySize, certificate);
    }

    // As on macOS, the leaf may have it: its key signs no certificate.
    if (i > 0 && hasExponentOne(certificate)) {
      return fail(e, CreateChainFailed, leaf(e));
    }

    if (!hasDERValues(certificate) || !hasValidInfoAccess(certificate) || !hasValidAuthorityKey(certificate)) {
      return fail(e, UnknownCertExtension, certificate);
    }

    if (!hasKnownConstraints(certificate)) {
      return fail(e, InvalidName, certificate);
    }

    if (i > 0 && !keepsExcludedNames(certificate, leaf(e))) {
      return fail(e, InvalidName, leaf(e));
    }

    if (!hasValidSubject(certificate, i == 0)) {
      return fail(e, InvalidSubjectName, certificate);
    }

    if (i > 0 && !checkPathLength(e, i)) {
      return false;
    }
  }

  return true;
}

static bool checkLeaf(Evaluation* e) {
  const ASN1_TIME* start = X509_get0_notBefore(leaf(e));
  time_t rules = LeafRulesStart;
  int days = 0, seconds = 0;

  // -1: the certificate starts at that time or before. An error, 0, counts as later.
  time_t before = rules - 1;
  bool old = X509_cmp_time(start, &before) == -1;

  // LibreSSL has refused an extended key usage without servers, but accepts a leaf that has none.
  if (!old && !(X509_get_extension_flags(leaf(e)) & EXFLAG_XKUSAGE)) {
    return fail(e, InvalidExtendedKeyUsage, leaf(e));
  }

  // It also takes the old usages of Netscape and Microsoft for one that allows servers.
  if (!(X509_get_extended_key_usage(leaf(e)) & XKU_SSL_SERVER)) {
    return fail(e, InvalidExtendedKeyUsage, leaf(e));
  }

  if (!old && (!ASN1_TIME_diff(&days, &seconds, start, X509_get0_notAfter(leaf(e))) || days > MaxDays ||
               (days == MaxDays && seconds > MaxSeconds))) {
    return fail(e, ValidityPeriodTooLong, leaf(e));
  }

  return true;
}

// Only letters, digits, hyphens and underscores between single dots: a dot at the start or a star would have a meaning
// for LibreSSL.
static bool isHostName(const char* name) {
  size_t label = 0;

  for (; *name; name++) {
    if (*name == '.' && label) {
      label = 0;
    } else if (strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_", *name)) {
      label++;
    } else {
      return false;
    }
  }

  return label > 0;
}

// An IP address has to be in the certificate as an address. The common name does not count.
static bool matchesHost(X509* certificate, CFTypeRef host) {
  char name[MaxHostName + 2] = ""; // with a dot at the end
  unsigned char address[16];
  CFIndex size = 0;

  if (CFGetTypeID(host) != CFStringGetTypeID()) {
    return false;
  }

  CFIndex length = CFStringGetLength(host);

  // Stops at the first character outside ASCII, or when the name is too long.
  if (CFStringGetBytes(host, CFRangeMake(0, length), kCFStringEncodingASCII, 0, false, (UInt8*)name, sizeof name - 1,
                       &size) != length ||
      memchr(name, 0, (size_t)size)) {
    return false;
  }

  if (size > 0 && name[size - 1] == '.') {
    name[size - 1] = 0;
  }

  if (inet_pton(AF_INET, name, address) == 1) {
    return X509_check_ip(certificate, address, 4, 0) == 1;
  }

  if (inet_pton(AF_INET6, name, address) == 1) {
    return X509_check_ip(certificate, address, 16, 0) == 1;
  }

  return isHostName(name) &&
         X509_check_host(certificate, name, 0, X509_CHECK_FLAG_NEVER_CHECK_SUBJECT | X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS,
                         NULL) == 1;
}

// The names of all policies have to match. A policy without a name asks for none.
static bool checkHosts(Evaluation* e, CFArrayRef policies) {
  for (CFIndex i = 0; i < CFArrayGetCount(policies); i++) {
    CFTypeRef host = CFDictionaryGetValue(CFArrayGetValueAtIndex(policies, i), kSecPolicyName);

    if (host && !matchesHost(leaf(e), host)) {
      return fail(e, HostNameMismatch, leaf(e));
    }
  }

  return true;
}

// One evaluation for PURPOSE with every check.
static bool verifyFor(Evaluation* e, const MrunSecTrustInput* input, int purpose) {
  e->purpose = purpose;
  return buildChain(e, input->date) && checkAnchor(e) && checkCertificates(e) &&
         (purpose != X509_PURPOSE_SSL_SERVER || checkLeaf(e)) && checkHosts(e, input->policies);
}

// The policies of a server and a client both have to be satisfied. Either of them includes the basic policy.
static bool verifyPurposes(Evaluation* e, const MrunSecTrustInput* input, Purposes purposes) {
  if (!purposes.server && !purposes.client) {
    return verifyFor(e, input, 0);
  }

  return (!purposes.server || verifyFor(e, input, X509_PURPOSE_SSL_SERVER)) &&
         (!purposes.client || verifyFor(e, input, X509_PURPOSE_SSL_CLIENT));
}

// The chain as far as it was built, at least the leaf.
static CFArrayRef copyChain(const Evaluation* e) {
  bool built = sk_X509_num(e->chain) > 0;
  int count = built ? sk_X509_num(e->chain) : leaf(e) != NULL;
  CFMutableArrayRef list = count > 0 ? CFArrayCreateMutable(NULL, count, &kCFTypeArrayCallBacks) : NULL;

  for (int i = 0; list && i < count; i++) {
    unsigned char* der = NULL;
    int size = i2d_X509(built ? sk_X509_value(e->chain, i) : leaf(e), &der);
    CFDataRef data = size > 0 ? CFDataCreate(NULL, der, size) : NULL;

    free(der);

    if (data) {
      CFArrayAppendValue(list, data);
      CFRelease(data);
    } else {
      CFRelease(list);
      list = NULL;
    }
  }

  return list;
}

// The descriptions of macOS, after the name of the certificate.
static const char* describe(int code) {
  switch (code) {
    case CertificateExpired:
      return "certificate is expired";

    case HostNameMismatch:
      return "certificate name does not match input";

    case InvalidKeyUsage:
    case InvalidExtendedKeyUsage:
      return "certificate is not permitted for this usage";

    case UnsupportedKeySize:
      return "certificate is using a broken key size";

    case InvalidDigestAlgorithm:
      return "certificate is using a broken signature algorithm";

    case CreateChainFailed:
    case NotTrusted:
      return "certificate is not trusted";

    case Param:
      return "The date to verify at is not valid.";

    default:
      return "certificate is not standards compliant";
  }
}

// The common name, the first host name without one, or NULL.
static CFStringRef copyName(X509* certificate) {
  X509_NAME* subject = X509_get_subject_name(certificate);
  GENERAL_NAMES* others = X509_get_ext_d2i(certificate, NID_subject_alt_name, NULL, NULL);
  int index = X509_NAME_get_index_by_NID(subject, NID_commonName, -1);
  ASN1_STRING* value = index >= 0 ? X509_NAME_ENTRY_get_data(X509_NAME_get_entry(subject, index)) : NULL;
  unsigned char* text = NULL;

  for (int i = 0; !value && i < sk_GENERAL_NAME_num(others); i++) {
    GENERAL_NAME* other = sk_GENERAL_NAME_value(others, i);

    value = other->type == GEN_DNS ? other->d.dNSName : NULL;
  }

  int size = value ? ASN1_STRING_to_UTF8(&text, value) : -1;
  CFStringRef name = size >= 0 ? CFStringCreateWithBytes(NULL, text, size, kCFStringEncodingUTF8, false) : NULL;

  GENERAL_NAMES_free(others);
  free(text);
  return name;
}

static CFErrorRef createError(const Evaluation* e) {
  CFStringRef name = e->culprit ? copyName(e->culprit) : NULL;
  const char* text = e->text                                 ? e->text
                     : name || e->code != InvalidSubjectName ? describe(e->code)
                                                             : "An invalid certificate subject name was encountered.";
  CFStringRef description = name ? CFStringCreateWithFormat(NULL, NULL, CFSTR("\u201c%@\u201d %s"), name, text)
                                 : CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
  const void* key = kCFErrorLocalizedDescriptionKey;
  const void* value = description;
  CFErrorRef error =
      CFErrorCreateWithUserInfoKeysAndValues(NULL, kCFErrorDomainOSStatus, e->code, &key, &value, description != NULL);

  if (name) {
    CFRelease(name);
  }

  if (description) {
    CFRelease(description);
  }

  return error;
}

bool mrun_sec_verify(const MrunSecTrustInput* input, CFArrayRef* chain, CFErrorRef* error) {
  Evaluation e = {.code = NotTrusted};
  Purposes purposes = {false, false};
  bool trusted = false;

  if (checkPolicies(&e, input, &purposes) && readCertificates(&e, input->certificates) && readAnchors(&e, input) &&
      verifyPurposes(&e, input, purposes)) {
    trusted = true;
  }

  if (chain) {
    *chain = copyChain(&e);
  }

  if (error) {
    *error = trusted ? NULL : createError(&e);
  }

  X509_STORE_CTX_free(e.context);
  X509_STORE_free(e.anchors);
  sk_X509_pop_free(e.own, X509_free);
  sk_X509_pop_free(e.certificates, X509_free);
  ERR_remove_thread_state(NULL); // LibreSSL keeps the errors of a thread beyond its end.
  return trusted;
}
