// Evaluates many certificate chains in one process, with the calls of a macOS program. x509-limbo.py writes the cases,
// builds this and judges the results. It runs on macOS and under macho-run.
//
//   x509-limbo --probe            prints "set" if SecTrustSetAnchorCertificates is there, else "host"
//   x509-limbo <mode> <cases>     prints "<index> <1 if trusted, else 0> <error code or what failed>" for every case
//
// With mode "set" the anchors of a case are given to its trust. With mode "host" they are ignored here: the caller
// names them in SSL_CERT_FILE, which macho-run reads once per process, so all cases of a file need the same ones.
//
// The file of cases holds for each a line "case <index> <Unix time or -> <size of the host name, -1 for none>
// <anchors> <certificates>", then the host name and each anchor and certificate, the leaf first, as a line with the
// size followed by the bytes.
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Weak, so that the program also loads with a Security that does not have them.
extern OSStatus SecTrustSetAnchorCertificates(SecTrustRef, CFArrayRef) __attribute__((weak_import));
extern OSStatus SecTrustSetAnchorCertificatesOnly(SecTrustRef, Boolean) __attribute__((weak_import));
extern OSStatus SecTrustSetNetworkFetchAllowed(SecTrustRef, Boolean) __attribute__((weak_import));

// Seconds for one case, after which the process is killed.
#define LIMIT 120

static void fail(const char* what) {
  fprintf(stderr, "x509-limbo: %s\n", what);
  exit(2);
}

static UInt8* readBytes(FILE* f, long size) {
  UInt8* p = size >= 0 ? malloc((size_t)size + 1) : NULL;

  if (!p || fread(p, 1, (size_t)size, f) != (size_t)size) {
    fail("bad file of cases");
  }

  return p;
}

// NULL if Security does not take the data as a certificate.
static SecCertificateRef readCertificate(FILE* f) {
  char line[32];

  if (!fgets(line, sizeof line, f)) {
    fail("bad file of cases");
  }

  long size = atol(line);
  UInt8* der = readBytes(f, size);
  CFDataRef data = CFDataCreate(NULL, der, size);
  SecCertificateRef certificate = data ? SecCertificateCreateWithData(NULL, data) : NULL;

  if (data) {
    CFRelease(data);
  }

  free(der);
  return certificate;
}

// Returns NULL and sets TRUSTED and CODE, or returns the call that failed, which also means not trusted.
static const char* evaluate(CFArrayRef chain, CFArrayRef anchors, const char* host, long hostSize, const char* date,
                            int* trusted, long* code) {
  CFStringRef name = NULL;

  if (hostSize >= 0) {
    name = CFStringCreateWithBytes(NULL, (const UInt8*)host, hostSize, kCFStringEncodingUTF8, false);

    if (!name) {
      return "name";
    }
  }

  SecPolicyRef policy = SecPolicyCreateSSL(true, name);
  SecTrustRef trust = NULL;
  const char* failed = NULL;

  if (!policy) {
    failed = "policy";
  } else if (SecTrustCreateWithCertificates(chain, policy, &trust) != errSecSuccess || !trust) {
    failed = "trust";
  }

  if (!failed && anchors &&
      (SecTrustSetAnchorCertificates(trust, anchors) != errSecSuccess ||
       (SecTrustSetAnchorCertificatesOnly && SecTrustSetAnchorCertificatesOnly(trust, true) != errSecSuccess))) {
    failed = "anchors";
  }

  // The result of macOS must not depend on what it can download.
  if (!failed && SecTrustSetNetworkFetchAllowed) {
    SecTrustSetNetworkFetchAllowed(trust, false);
  }

  if (!failed && strcmp(date, "-")) {
    CFDateRef at = CFDateCreate(NULL, (double)atoll(date) - kCFAbsoluteTimeIntervalSince1970);

    if (!at || SecTrustSetVerifyDate(trust, at) != errSecSuccess) {
      failed = "date";
    }

    if (at) {
      CFRelease(at);
    }
  }

  if (!failed) {
    CFErrorRef error = NULL;

    *trusted = SecTrustEvaluateWithError(trust, &error) ? 1 : 0;
    *code = error ? (long)CFErrorGetCode(error) : 0;

    if (error) {
      CFRelease(error);
    }
  }

  if (trust) {
    CFRelease(trust);
  }

  if (policy) {
    CFRelease(policy);
  }

  if (name) {
    CFRelease(name);
  }

  return failed;
}

int main(int argc, char** argv) {
  if (argc == 2 && !strcmp(argv[1], "--probe")) {
    puts(SecTrustSetAnchorCertificates ? "set" : "host");
    return 0;
  }

  if (argc != 3 || (strcmp(argv[1], "set") && strcmp(argv[1], "host"))) {
    fail("usage: x509-limbo --probe | set <cases> | host <cases>");
  }

  int set = !strcmp(argv[1], "set");

  if (set && !SecTrustSetAnchorCertificates) {
    fail("no SecTrustSetAnchorCertificates");
  }

  FILE* f = fopen(argv[2], "rb");

  if (!f) {
    fail("cannot open the file of cases");
  }

  char line[256];

  while (fgets(line, sizeof line, f)) {
    long index, hostSize;
    char date[32];
    int anchorCount, certificateCount;

    if (sscanf(line, "case %ld %31s %ld %d %d", &index, date, &hostSize, &anchorCount, &certificateCount) != 5) {
      fail("bad file of cases");
    }

    alarm(LIMIT);

    char* host = hostSize >= 0 ? (char*)readBytes(f, hostSize) : NULL;
    CFMutableArrayRef anchors = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    CFMutableArrayRef chain = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    int bad = 0;

    if (!anchors || !chain) {
      fail("no memory");
    }

    // An anchor that is not taken is left out, a certificate of the chain makes the case fail.
    for (int i = 0; i < anchorCount + certificateCount; i++) {
      SecCertificateRef certificate = readCertificate(f);

      if (certificate) {
        CFArrayAppendValue(i < anchorCount ? anchors : chain, certificate);
        CFRelease(certificate);
      } else if (i >= anchorCount) {
        bad = 1;
      }
    }

    int trusted = 0;
    long code = 0;
    const char* failed = bad ? "certificate"
                             : evaluate(chain, set ? anchors : NULL, host, hostSize, date, &trusted, &code);

    if (failed) {
      printf("%ld 0 %s\n", index, failed);
    } else {
      printf("%ld %d %ld\n", index, trusted, code);
    }

    // The results so far must survive a later crash.
    fflush(stdout);
    CFRelease(anchors);
    CFRelease(chain);
    free(host);
  }

  fclose(f);
  return 0;
}
