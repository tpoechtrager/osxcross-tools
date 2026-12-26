/* What Security must not trust, with the chain "ok" of security-chains.py. Each case is a child, since a process reads
   the certificates of the host once. The argument is the directory of the chains, a second one the step between the
   bytes that are changed, and a third one, "wrong-types", adds a name that is no string (macho-run only). */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#pragma clang diagnostic ignored "-Wnonnull" /* a trust that is NULL */

static UInt8 der[2][4096]; /* the leaf and the CA */
static size_t sizes[2];
static size_t step = 1;
static bool wrongTypes;

static CFTypeRef server(CFStringRef name) {
  return SecPolicyCreateSSL(true, name);
}

/* NULL if a certificate or the trust cannot be created */
static SecTrustRef create(CFTypeRef policies) {
  const void* c[2] = {NULL, NULL};
  SecTrustRef trust = NULL;
  CFArrayRef certificates;

  for (int i = 0; i < 2; i++) {
    CFDataRef data = CFDataCreate(NULL, der[i], (CFIndex)sizes[i]);

    c[i] = SecCertificateCreateWithData(NULL, data);
    CFRelease(data);
  }
  if (c[0] && c[1]) {
    certificates = CFArrayCreate(NULL, c, 2, &kCFTypeArrayCallBacks);
    SecTrustCreateWithCertificates(certificates, policies, &trust);
    CFRelease(certificates);
  }
  for (int i = 0; i < 2; i++)
    if (c[i])
      CFRelease(c[i]);
  return trust;
}

static void print(const char* name, SecTrustRef trust) {
  CFErrorRef error = NULL;
  bool trusted = SecTrustEvaluateWithError(trust, &error);

  if (trusted != !error)
    printf("result %d does not fit the error, ", trusted);
  if (trusted)
    printf("%s: trusted, chain %ld\n", name, (long)SecTrustGetCertificateCount(trust));
  else
    printf("%s: %ld\n", name, error ? (long)CFErrorGetCode(error) : 0);
  if (error)
    CFRelease(error);
}

static void check(const char* name, CFTypeRef policies) {
  SecTrustRef trust = create(policies);

  if (trust) {
    print(name, trust);
    CFRelease(trust);
  } else {
    printf("%s: no trust\n", name);
  }
}

static CFTypeRef changedPolicy; /* NULL: that of the server */

static bool trusted(void) {
  static CFTypeRef policy;

  if (!policy)
    policy = changedPolicy ? changedPolicy : server(CFSTR("www.example.org"));

  SecTrustRef trust = create(policy);
  bool r = trust && SecTrustEvaluateWithError(trust, NULL);

  if (trust)
    CFRelease(trust);
  return r;
}

static void good(void) {
  check("policy of the server", server(CFSTR("www.example.org")));
}

static void changed(void) {
  static const UInt8 masks[] = {0x01, 0x80, 0xff};
  int wrong = 0, runs = 0;

  for (int i = 0; i < 2; i++) {
    for (size_t n = 0; n < sizes[i]; n += step) {
      for (size_t m = 0; m < sizeof masks; m++, runs++) {
        der[i][n] ^= masks[m];
        if (trusted()) {
          printf("trusted: certificate %d, byte %zu changed by %d\n", i, n, masks[m]);
          wrong++;
        }
        der[i][n] ^= masks[m];
      }
    }
  }
  printf("%d of the changed certificates are trusted%s\n", wrong, runs ? "" : ", none tried");
}

/* The basic policy asks for less, so more depends on the signatures. */
static void changed_basic(void) {
  changedPolicy = SecPolicyCreateBasicX509();
  check("policy", changedPolicy);
  changed();
}

/* Cut off at each length, once as it is and once with the outer length set to the new size. */
static void truncated(void) {
  int wrong = 0;

  for (int i = 0; i < 2; i++) {
    size_t size = sizes[i];
    UInt8 head[4];

    memcpy(head, der[i], 4);
    for (size_t n = 4; n < size; n += step) {
      sizes[i] = n;
      wrong += trusted();
      der[i][1] = 0x82;
      der[i][2] = (UInt8)((n - 4) >> 8);
      der[i][3] = (UInt8)(n - 4);
      wrong += trusted();
      memcpy(der[i], head, 4);
    }
    sizes[i] = size;
  }
  printf("%d of the truncated certificates are trusted\n", wrong);
}

static void name(const char* label, const char* bytes, size_t size) {
  CFStringRef s = CFStringCreateWithBytes(NULL, (const UInt8*)bytes, (CFIndex)size, kCFStringEncodingUTF8, false);

  check(label, server(s));
  CFRelease(s);
}

#define NAME(label, text) name(label, text, sizeof text - 1)

static void names(void) {
  char text[600];

  NAME("empty name", "");
  NAME("dot", ".");
  NAME("NUL in the name", "www.example.org\0.example.com");
  NAME("NUL at the end", "www.example.org\0");
  NAME("outside ASCII", "www.ex\xc3\xa4mple.org");
  NAME("outside ASCII at the end", "www.example.org\xc3\xa4");
  NAME("space", "www.example.org ");
  NAME("URL", "https://www.example.org");
  NAME("two dots in the middle", "www..example.org");
  memset(text, 'a', sizeof text);
  name("long name", text, sizeof text);
  memcpy(text, "www.example.org", 15);
  name("long name with the right start", text, sizeof text);
  /* Never on a Mac: with a name that is no string, trustd of macOS 27.3 aborts or does not answer, which stops the
     evaluations of every program of the user. selftest.sh passes "wrong-types" under macho-run. */
  if (wrongTypes)
    check("array as name", server((CFStringRef)CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks)));
}

static CFArrayRef two(CFTypeRef a, CFTypeRef b) {
  const void* list[] = {a, b};

  return CFArrayCreate(NULL, list, 2, &kCFTypeArrayCallBacks);
}

static void policies(void) {
  CFTypeRef right = server(CFSTR("www.example.org")), wrong = server(CFSTR("www.example.com"));
  CFTypeRef client = SecPolicyCreateSSL(false, NULL);
  CFTypeRef revocation = SecPolicyCreateRevocation(kSecRevocationUseAnyAvailableMethod);
  CFTypeRef strict = SecPolicyCreateRevocation(kSecRevocationUseAnyAvailableMethod | kSecRevocationRequirePositiveResponse);

  check("no policy", NULL);
  check("client", client);
  check("server and client", two(right, client));
  check("revocation only", revocation);
  check("revocation", two(right, revocation));
  check("revocation with an answer", two(right, strict));
  check("revocation with an answer, first", two(strict, right));
  check("two names", two(right, right));
  check("two names, the second wrong", two(right, wrong));
  check("two names, the first wrong", two(wrong, right));
}

static void date(SecTrustRef trust, const char* label, CFAbsoluteTime time) {
  CFDateRef d = CFDateCreate(NULL, time);

  SecTrustSetVerifyDate(trust, d);
  CFRelease(d);
  print(label, trust);
}

/* Anchors of the caller, without any of the host. */
static void own_anchors(void) {
  static UInt8 bytes[4096];
  FILE* f = fopen("root.der", "rb");
  size_t n = f ? fread(bytes, 1, sizeof bytes, f) : 0;
  CFDataRef data = CFDataCreate(NULL, bytes, (CFIndex)n);
  const void* root = SecCertificateCreateWithData(NULL, data);
  CFArrayRef anchors = root ? CFArrayCreate(NULL, &root, 1, &kCFTypeArrayCallBacks) : NULL;
  SecTrustRef trust = create(server(CFSTR("www.example.org")));

  if (f)
    fclose(f);
  print("not set", trust);
  SecTrustSetAnchorCertificates(trust, anchors);
  print("set", trust);
  SecTrustSetAnchorCertificatesOnly(trust, false);
  print("set, not only", trust);
  SecTrustSetAnchorCertificates(trust, CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks));
  print("empty", trust);
  SecTrustSetAnchorCertificatesOnly(trust, false);
  print("empty, not only", trust);
}

static void dates(void) {
  SecTrustRef trust = create(server(CFSTR("www.example.org")));
  CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();

  printf("chain before the evaluation: %ld\n", (long)SecTrustGetCertificateCount(trust));
  print("no date", trust);
  date(trust, "2001", 0);
  date(trust, "now", now);
  date(trust, "not a number", NAN);
  date(trust, "infinite", INFINITY);
  date(trust, "minus infinite", -INFINITY);
  date(trust, "too large", 1e300);
  date(trust, "year 5000", 3000 * 365.25 * 86400);
  date(trust, "now", now);
  printf("NULL as trust: %d\n", SecTrustEvaluateWithError(NULL, NULL));
}

/* Every second thread has a date at which the chain is not valid, and all use the same trust in between. */
static SecTrustRef shared;

static void* evaluate(void* arg) {
  bool now = (long)arg % 2;
  long wrong = 0;
  CFDateRef d = CFDateCreate(NULL, now ? CFAbsoluteTimeGetCurrent() : 0);

  for (int i = 0; i < 20; i++) {
    SecTrustRef trust = create(server(CFSTR("www.example.org")));

    SecTrustSetVerifyDate(trust, d);
    wrong += SecTrustEvaluateWithError(trust, NULL) != now;
    wrong += SecTrustEvaluateWithError(shared, NULL) != true;
    wrong += SecTrustGetCertificateCount(shared) != 3;
    CFRelease(trust);
  }
  CFRelease(d);
  return (void*)wrong;
}

static void threads(void) {
  pthread_t t[8];
  long wrong = 0;

  shared = create(server(CFSTR("www.example.org")));
  for (long i = 0; i < 8; i++)
    pthread_create(&t[i], NULL, evaluate, (void*)i);
  for (int i = 0; i < 8; i++) {
    void* r;

    pthread_join(t[i], &r);
    wrong += (long)r;
  }
  printf("threads: %ld wrong\n", wrong);
}

static void run(const char* label, const char* file, const char* dirs, void (*test)(void)) {
  int status = 0;
  pid_t child;

  if (file)
    setenv("SSL_CERT_FILE", file, 1);
  else
    unsetenv("SSL_CERT_FILE");
  if (dirs)
    setenv("SSL_CERT_DIR", dirs, 1);
  else
    unsetenv("SSL_CERT_DIR");
  printf("== %s\n", label);
  child = fork();
  if (!child) {
    test();
    exit(0);
  }
  if (child < 0 || waitpid(child, &status, 0) != child || status)
    printf("%s: child failed, status %d\n", label, status);
}

static void put(const char* path, const char* text) {
  FILE* f = fopen(path, "w");

  if (!f || fputs(text, f) < 0 || fclose(f))
    perror(path);
}

int main(int argc, char** argv) {
  char line[1000], files[2][20];
  FILE* f;

  setvbuf(stdout, NULL, _IONBF, 0);
  if (argc < 2 || chdir(argv[1]) || !(f = fopen("manifest", "r")))
    return 2;
  if (argc > 2)
    step = (size_t)atoi(argv[2]);
  wrongTypes = argc > 3 && !strcmp(argv[3], "wrong-types");
  if (!fgets(line, sizeof line, f) || sscanf(line, "ok %*s %*s %*s %19s %19s", files[0], files[1]) != 2)
    return 2;
  fclose(f);
  for (int i = 0; i < 2; i++) {
    if (!(f = fopen(files[i], "rb")))
      return 2;
    sizes[i] = fread(der[i], 1, sizeof der[i], f);
    fclose(f);
  }
  if (!(f = fopen("root.pem", "r")))
    return 2;

  FILE* copy = fopen("root.der", "wb");

  /* The DER data of the anchor, out of its PEM file */
  int bits = 0, value = 0;

  while (fgets(line, sizeof line, f)) {
    for (char* c = line; line[0] != '-' && *c > ' ' && *c != '='; c++) {
      value = value << 6 | (int)(strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", *c) -
                                 "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/");
      bits += 6;
      if (bits >= 8)
        fputc(value >> (bits -= 8) & 0xff, copy);
    }
  }
  fclose(f);
  if (!copy || fclose(copy))
    return 2;
  put("empty.pem", "");
  put("not-a-certificate.pem", "-----BEGIN CERTIFICATE-----\nMAMCAQE=\n-----END CERTIFICATE-----\n");

  run("anchor", "root.pem", NULL, good);
  run("no such file", "none.pem", NULL, good);
  run("no such directory", NULL, "none", good);
  run("empty file", "empty.pem", NULL, good);
  run("directory as file", ".", NULL, good);
  run("anchor that cannot be decoded", "not-a-certificate.pem", NULL, good);
  run("other anchors", "server-unknown.pem", NULL, good);
  run("changed", "root.pem", NULL, changed);
  run("changed, basic policy", "root.pem", NULL, changed_basic);
  run("truncated", "root.pem", NULL, truncated);
  run("anchors of the caller", "none.pem", NULL, own_anchors);
  run("names", "root.pem", NULL, names);
  run("policies", "root.pem", NULL, policies);
  run("dates", "root.pem", NULL, dates);
  run("threads", "root.pem", NULL, threads);
  return 0;
}
