/* Evaluates the chains of security-chains.py with the calls of Go, in their order, and prints a line for each: trusted
   and the number of certificates in the chain, or the code and description of the error.
     security-trust <directory>      the anchor comes from SSL_CERT_FILE, in a child for each chain (macho-run)
     security-trust -a <directory>   the anchor is set with SecTrustSetAnchorCertificates (macOS) */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

static SecCertificateRef load(const char* path) {
  static UInt8 bytes[65536];
  FILE* f = fopen(path, "rb");
  size_t n = f ? fread(bytes, 1, sizeof bytes, f) : 0;
  CFDataRef data = CFDataCreate(NULL, bytes, (CFIndex)n);
  SecCertificateRef c = SecCertificateCreateWithData(NULL, data);

  if (f)
    fclose(f);
  CFRelease(data);
  return c;
}

/* macho-run gets the anchor from SSL_CERT_FILE and may lack these functions. */
static void set_anchor(SecTrustRef trust, const char* path) {
  OSStatus (*set)(SecTrustRef, CFArrayRef) = (OSStatus (*)(SecTrustRef, CFArrayRef))dlsym(RTLD_DEFAULT, "SecTrustSetAnchorCertificates");
  OSStatus (*fetch)(SecTrustRef, Boolean) = (OSStatus (*)(SecTrustRef, Boolean))dlsym(RTLD_DEFAULT, "SecTrustSetNetworkFetchAllowed");
  const void* anchor = load(path);
  CFArrayRef anchors = CFArrayCreate(NULL, &anchor, 1, &kCFTypeArrayCallBacks);

  if (!set || set(trust, anchors))
    printf("no anchor: ");
  if (fetch)
    fetch(trust, false);
}

/* The third column of the manifest: a host name for the policy of a server, or "-" for no name; "basic" or
   "revocation" for that policy; "client=<name>", "server+client=<name>" or "basic+server=<name>" for those, the name
   being that of each SSL policy. */
static CFArrayRef create_policies(const char* spec) {
  const char* equals = strchr(spec, '=');
  const char* host = equals ? equals + 1 : spec;
  bool basic = !strcmp(spec, "basic"), revocation = !strcmp(spec, "revocation");
  CFStringRef text = strcmp(host, "-") ? CFStringCreateWithCString(NULL, host, kCFStringEncodingUTF8) : NULL;
  CFMutableArrayRef list = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);

  if (basic || !strncmp(spec, "basic+", 6))
    CFArrayAppendValue(list, SecPolicyCreateBasicX509());
  if (revocation)
    CFArrayAppendValue(list, SecPolicyCreateRevocation(kSecRevocationUseAnyAvailableMethod));
  if (!basic && !revocation) {
    if (strncmp(spec, "client=", 7))
      CFArrayAppendValue(list, SecPolicyCreateSSL(true, text));
    if (!strncmp(spec, "client=", 7) || !strncmp(spec, "server+client=", 14))
      CFArrayAppendValue(list, SecPolicyCreateSSL(false, text));
  }
  return list;
}

static void evaluate(const char* name, const char* spec, const char* at, const char* anchor, char* files) {
  CFMutableArrayRef certificates = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  SecTrustRef trust = NULL;
  CFErrorRef error = NULL;

  for (char* file = strtok(files, " \n"); file; file = strtok(NULL, " \n")) {
    SecCertificateRef c = load(file);

    if (!c) {
      printf("%s no certificate\n", name);
      return;
    }
    CFArrayAppendValue(certificates, c);
    CFRelease(c);
  }

  CFArrayRef policies = create_policies(spec);
  CFDateRef date = CFDateCreate(NULL, strcmp(at, "-") ? atof(at) - kCFAbsoluteTimeIntervalSince1970 : CFAbsoluteTimeGetCurrent());
  OSStatus status = SecTrustCreateWithCertificates(certificates, policies, &trust);

  if (status) {
    printf("%s no trust %d\n", name, (int)status);
    return;
  }
  if (anchor)
    set_anchor(trust, anchor);
  SecTrustSetVerifyDate(trust, date);

  bool trusted = SecTrustEvaluateWithError(trust, &error);
  CFArrayRef chain = SecTrustCopyCertificateChain(trust);
  long count = chain ? CFArrayGetCount(chain) : 0;
  SecCertificateRef first = count ? SecTrustGetCertificateAtIndex(trust, 0) : NULL;

  if (trusted && !error) {
    printf("%s trusted %ld", name, count);
  } else if (!trusted && error && CFEqual(CFErrorGetDomain(error), kCFErrorDomainOSStatus)) {
    char text[500] = "";
    CFStringRef s = CFErrorCopyDescription(error);

    CFStringGetCString(s, text, sizeof text, kCFStringEncodingUTF8);
    printf("%s %ld %s", name, (long)CFErrorGetCode(error), text);
  } else {
    printf("%s result %d with error %ld", name, trusted, error ? (long)CFErrorGetCode(error) : 0);
  }
  /* After a failure, macOS returns more of the chain. */
  if (count != SecTrustGetCertificateCount(trust) || !first || !CFEqual(first, CFArrayGetValueAtIndex(chain, 0)) ||
      !CFEqual(first, CFArrayGetValueAtIndex(certificates, 0)))
    printf(" with another chain");
  printf("\n");
}

int main(int argc, char** argv) {
  char line[1000], name[100], host[100], date[100], anchor[100], path[120];
  int set = argc == 3 && !strcmp(argv[1], "-a"), at = 0;

  if (argc != 2 + set || chdir(argv[1 + set]))
    return 2;

  FILE* manifest = fopen("manifest", "r");

  setvbuf(stdout, NULL, _IONBF, 0);
  while (manifest && fgets(line, sizeof line, manifest)) {
    if (sscanf(line, "%99s %99s %99s %99s %n", name, host, date, anchor, &at) != 4)
      return 3;
    if (set) {
      snprintf(path, sizeof path, "%s.der", anchor);
      evaluate(name, host, date, path, line + at);
      continue;
    }

    pid_t child = fork();
    int status = 0;

    if (!child) {
      snprintf(path, sizeof path, "%s.pem", anchor);
      setenv("SSL_CERT_FILE", path, 1);
      evaluate(name, host, date, NULL, line + at);
      _exit(0);
    }
    if (child < 0 || waitpid(child, &status, 0) != child || status)
      printf("%s: child failed, status %d\n", name, status);
  }
  return 0;
}
