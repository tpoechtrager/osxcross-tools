//--- security-anchors.c
/* The calls of Security that list the CA certificates of the host, with files of its own in SSL_CERT_FILE and
   SSL_CERT_DIR, and the objects of a trust. Each case is a child, since a process reads the
   certificates once. The certificates are only an outer SEQUENCE: nothing is parsed or trusted here. */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* SecTrustGetCertificateAtIndex, which Go 1.18 to 1.24 call */
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#define BLOCK(type, text) "-----BEGIN " type "-----\n" text "\n-----END " type "-----\n"
/* 30 03 02 01 n */
#define CERT(text) BLOCK("CERTIFICATE", text)

static void put(const char* path, const char* text) {
  FILE* f = fopen(path, "w");

  if (!f || fputs(text, f) < 0 || fclose(f))
    perror(path);
}

/* The last byte of each certificate, in order. */
static void list(const char* name) {
  CFArrayRef certificates = NULL;
  OSStatus r = SecTrustSettingsCopyCertificates(kSecTrustSettingsDomainSystem, &certificates);
  CFIndex n = certificates ? CFArrayGetCount(certificates) : 0;

  printf("%s: %d, %ld:", name, (int)r, n);
  for (CFIndex i = 0; i < n; i++) {
    CFDataRef data = SecCertificateCopyData((SecCertificateRef)CFArrayGetValueAtIndex(certificates, i));

    printf(" %d", CFDataGetBytePtr(data)[CFDataGetLength(data) - 1]);
    CFRelease(data);
  }
  printf("\n");
  if (certificates)
    CFRelease(certificates);
}

static SecCertificateRef certificate(UInt8 n) {
  UInt8 der[] = {0x30, 0x03, 0x02, 0x01, 0};
  der[4] = n;
  CFDataRef data = CFDataCreate(NULL, der, sizeof der);
  SecCertificateRef c = SecCertificateCreateWithData(NULL, data);

  CFRelease(data);
  return c;
}

static void settings(SecCertificateRef c, SecTrustSettingsDomain domain) {
  CFArrayRef s = NULL;
  OSStatus r = SecTrustSettingsCopyTrustSettings(c, domain, &s);

  printf("settings in %d: %d, %ld\n", (int)domain, (int)r, s ? (long)CFArrayGetCount(s) : -1);
  if (s)
    CFRelease(s);
}

static void details(void) {
  SecCertificateRef anchor = certificate(1), other = certificate(9);
  CFArrayRef certificates = NULL;
  CFDataRef data = NULL, copy = SecCertificateCopyData(anchor);
  OSStatus r;

  r = SecTrustSettingsCopyCertificates(kSecTrustSettingsDomainUser, &certificates);
  printf("user: %d %d\n", (int)r, certificates == NULL);
  r = SecTrustSettingsCopyCertificates(kSecTrustSettingsDomainAdmin, &certificates);
  printf("admin: %d %d\n", (int)r, certificates == NULL);
  settings(anchor, kSecTrustSettingsDomainSystem);
  settings(other, kSecTrustSettingsDomainSystem);
  settings(anchor, kSecTrustSettingsDomainUser);
  r = SecItemExport(anchor, kSecFormatX509Cert, 0, NULL, &data);
  printf("export: %d %d\n", (int)r, data && CFEqual(data, copy));
  r = SecItemExport(anchor, kSecFormatUnknown, 0, NULL, &data);
  printf("export by default: %d %d\n", (int)r, data && CFEqual(data, copy));
  r = SecItemExport(anchor, kSecFormatPKCS12, 0, NULL, &data);
  printf("export as PKCS#12: %d\n", r != errSecSuccess && !data);
}

static void trust(void) {
  SecCertificateRef c = certificate(1);
  SecPolicyRef ssl = SecPolicyCreateSSL(true, CFSTR("example.org"));
  SecPolicyRef a = SecPolicyCreateRevocation(kSecRevocationOCSPMethod);
  SecPolicyRef b = SecPolicyCreateRevocation(kSecRevocationOCSPMethod);
  SecPolicyRef strict = SecPolicyCreateRevocation(kSecRevocationRequirePositiveResponse);
  CFDictionaryRef properties = SecPolicyCopyProperties(strict);
  const void* both[] = {ssl, strict};
  const void* wrong[] = {ssl, c};
  CFArrayRef policies = CFArrayCreate(NULL, both, 2, &kCFTypeArrayCallBacks);
  CFArrayRef bad = CFArrayCreate(NULL, wrong, 2, &kCFTypeArrayCallBacks);
  CFArrayRef none = CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
  CFDateRef date = CFDateCreate(NULL, 0);
  SecTrustRef t = NULL;

  printf("revocation: %d %d %ld\n", CFEqual(a, b), CFEqual(a, strict), (long)CFDictionaryGetCount(properties));
  printf("certificate as policy: %d\n", (int)SecTrustCreateWithCertificates(c, c, &t));
  printf("certificate in the policies: %d\n", (int)SecTrustCreateWithCertificates(c, bad, &t));
  printf("no policy in the list: %d\n", (int)SecTrustCreateWithCertificates(c, none, &t));
  printf("no policies: %d\n", (int)SecTrustCreateWithCertificates(c, NULL, &t));
  CFRelease(t);
  printf("two policies: %d\n", (int)SecTrustCreateWithCertificates(c, policies, &t));
  printf("date: %d %d\n", (int)SecTrustSetVerifyDate(t, date), (int)SecTrustSetVerifyDate(t, date));
  printf("trusted: %d\n", (int)SecTrustEvaluateWithError(t, NULL));
  printf("chain: %ld %d %d\n", (long)SecTrustGetCertificateCount(t), SecTrustGetCertificateAtIndex(t, 0) == c,
         SecTrustGetCertificateAtIndex(t, 1) == NULL);
  CFRelease(t);
  CFRelease(policies);
  CFRelease(date);
}

static void run(const char* name, const char* file, const char* dirs, void (*more)(void)) {
  pid_t child;
  int status = 0;

  unsetenv("SSL_CERT_FILE");
  unsetenv("SSL_CERT_DIR");
  if (file)
    setenv("SSL_CERT_FILE", file, 1);
  if (dirs)
    setenv("SSL_CERT_DIR", dirs, 1);

  child = fork();
  if (!child) {
    list(name);
    if (more)
      more();
    exit(0);
  }
  if (child < 0 || waitpid(child, &status, 0) != child || status)
    printf("%s: child failed, status %d\n", name, status);
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  mkdir("anchors-1", 0755);
  mkdir("anchors-2", 0755);
  mkdir("anchors-1/sub", 0755);
  /* 1, 2 and 3 count, the latter after a block without an END and with CRLF. */
  put("anchors.pem",
      "text before\n" CERT("MAMCAQE=") CERT("MAMCAQE=") BLOCK("TRUSTED CERTIFICATE", "MAMCAQQ=")
      CERT("MAMC*QU=") CERT("MAMCAQY") CERT("MAIBAQc=") BLOCK("X509 CRL", "MAMCAQg=")
      "-----BEGIN CERTIFICATE-----\r\nMAMC\r\nAQI=\r\n-----END CERTIFICATE-----\r\n"
      "-----BEGIN CERTIFICATE-----\nMAMCAQk=\n" CERT("MAMCAQM=") "-----BEGIN CERTIFICATE-----\nMAMCAQo=\n");
  put("anchors-1/a.pem", CERT("MAMCAQs="));
  put("anchors-1/sub/no.pem", CERT("MAMCAQw="));
  put("anchors-2/b.0", CERT("MAMCAQ0="));

  run("file", "anchors.pem", NULL, details);
  run("directories", NULL, "anchors-1::anchors-2:anchors-none", NULL);
  run("file and directory", "anchors.pem", "anchors-2", NULL);
  run("file that is not there", "anchors-none.pem", NULL, NULL);
  run("directory as file", "anchors-1", NULL, NULL);
  run("directory that is not there", NULL, "anchors-none", NULL);
  run("trust", "anchors.pem", NULL, trust);
  return 0;
}
//--- security-anchors.expected
file: 0, 3: 1 2 3
user: -25263 1
admin: -25263 1
settings in 2: 0, 0
settings in 2: -25300, -1
settings in 0: -25300, -1
export: 0 1
export by default: 0 1
export as PKCS#12: 1
directories: 0, 2: 11 13
file and directory: 0, 4: 1 2 3 13
file that is not there: -25263, 0:
directory as file: -25263, 0:
directory that is not there: -25263, 0:
trust: 0, 3: 1 2 3
revocation: 1 0 1
certificate as policy: -50
certificate in the policies: -50
no policy in the list: -50
no policies: 0
two policies: 0
date: 0 0
trusted: 0
chain: 1 1 1
