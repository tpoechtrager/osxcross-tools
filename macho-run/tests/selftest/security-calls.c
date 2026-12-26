/* The calls of Rust, pip and curl on a trust: the anchors of the caller, its policies, the trust result and the two
   older ways to evaluate. It uses two chains of security-chains.py that are good in every way: one whose anchor is one
   of the host, and one whose anchor the calls here set ("own-anchor").
     security-calls <directory> <file>                     the first is "ok", <file> the anchor of the host (macho-run)
     security-calls <directory> <file> wrong-types         the same and names that are no strings (macho-run only)
     security-calls <directory> <file> <name> <der>...     the first is that of a public server (macOS), <file> unused
   macOS 27.3 prints the same verdicts and statuses. With the chain of the public server, which is longer and has its
   root, the lines of "host" differ in length and code. After a failure under the client policy macOS returns more of the
   chain, and the lines after "OCSP response" about the old chain do not run there. */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#pragma clang diagnostic ignored "-Wnonnull" /* NULL arguments */
#pragma clang diagnostic ignored "-Wunused-result"

typedef struct {
  CFMutableArrayRef certificates;
  SecPolicyRef policy;
} Chain;

static Chain host, own;
static SecCertificateRef root, ownCA; /* the anchor of "own-anchor" and its intermediate */
static bool macos, wrongTypes;

static SecCertificateRef load(const char* path) {
  static UInt8 bytes[65536];
  FILE* f = fopen(path, "rb");
  size_t n = f ? fread(bytes, 1, sizeof bytes, f) : 0;
  CFDataRef data = CFDataCreate(NULL, bytes, (CFIndex)n);
  SecCertificateRef c = SecCertificateCreateWithData(NULL, data);

  if (f)
    fclose(f);
  CFRelease(data);
  if (!c) {
    printf("no certificate %s\n", path);
    exit(1);
  }
  return c;
}

static CFArrayRef list(const void* a, const void* b) {
  const void* values[] = {a, b};

  return CFArrayCreate(NULL, values, b ? 2 : a ? 1 : 0, &kCFTypeArrayCallBacks);
}

/* Reads the certificates of a case of the manifest, and its anchor if ANCHOR is set. */
static Chain read_case(const char* name, SecCertificateRef* anchor) {
  char line[1000], first[100], spec[100], date[100], file[100], path[120];
  Chain chain = {CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks), SecPolicyCreateSSL(true, CFSTR("www.example.org"))};
  FILE* f = fopen("manifest", "r");
  int at = 0;

  while (f && fgets(line, sizeof line, f)) {
    if (sscanf(line, "%99s %99s %99s %99s %n", first, spec, date, file, &at) != 4 || strcmp(first, name))
      continue;
    for (char* c = strtok(line + at, " \n"); c; c = strtok(NULL, " \n"))
      CFArrayAppendValue(chain.certificates, load(c));
    if (anchor) {
      snprintf(path, sizeof path, "%s.der", file);
      *anchor = load(path);
    }
    fclose(f);
    return chain;
  }
  printf("no case %s\n", name);
  exit(1);
}

static SecTrustRef create(Chain chain) {
  SecTrustRef trust = NULL;

  SecTrustCreateWithCertificates(chain.certificates, chain.policy, &trust);
  SecTrustSetNetworkFetchAllowed(trust, false);
  return trust;
}

/* The trust result, or the error of the call */
static int result(SecTrustRef trust) {
  SecTrustResultType r = 99;
  OSStatus status = SecTrustGetTrustResult(trust, &r);

  return status ? status : (int)r;
}

static void print(const char* label, SecTrustRef trust) {
  CFErrorRef error = NULL;
  bool trusted = SecTrustEvaluateWithError(trust, &error);

  printf(" %s=%s%ld/%ld", label, trusted ? "trusted" : "", error ? (long)CFErrorGetCode(error) : 0,
         (long)SecTrustGetCertificateCount(trust));
  if (trusted != (result(trust) == 4) || trusted == !!error)
    printf(" but result %d", result(trust));
}

/* The setters of one line, applied to a trust. Each prints its status once. */
typedef enum { END, SET_OWN, SET_CA, SET_EMPTY, SET_NULL, SET_BAD, SET_NOT_AN_ARRAY, SET_PARTLY_BAD, ONLY, NOT_ONLY } Call;

static OSStatus apply(SecTrustRef trust, Call call) {
  switch (call) {
    case SET_OWN:
      return SecTrustSetAnchorCertificates(trust, list(root, NULL));
    case SET_CA:
      return SecTrustSetAnchorCertificates(trust, list(ownCA, NULL));
    case SET_EMPTY:
      return SecTrustSetAnchorCertificates(trust, list(NULL, NULL));
    case SET_NULL:
      return SecTrustSetAnchorCertificates(trust, NULL);
    case SET_BAD:
      return SecTrustSetAnchorCertificates(trust, list(CFSTR("x"), NULL));
    case SET_NOT_AN_ARRAY:
      return SecTrustSetAnchorCertificates(trust, (CFArrayRef)root);
    case SET_PARTLY_BAD:
      return SecTrustSetAnchorCertificates(trust, list(root, CFSTR("x")));
    case ONLY:
      return SecTrustSetAnchorCertificatesOnly(trust, true);
    default:
      return SecTrustSetAnchorCertificatesOnly(trust, false);
  }
}

static void anchors(const char* label, const Call* calls) {
  Chain chains[] = {host, own};

  printf("%s:", label);
  for (int c = 0; c < 2; c++) {
    SecTrustRef trust = create(chains[c]);

    for (const Call* call = calls; *call; call++) {
      /* A setter has to drop the chain and result of an evaluation. */
      SecTrustEvaluateWithError(trust, NULL);

      OSStatus status = apply(trust, *call);

      if (status && !c)
        printf(" status=%d", (int)status);
    }
    print(c ? "own" : "host", trust);
    CFRelease(trust);
  }
  printf("\n");
}

#define ANCHORS(label, ...) anchors(label, (const Call[]){__VA_ARGS__, END})

static void anchor_calls(void) {
  anchors("no anchors set", (const Call[]){END});
  ANCHORS("set", SET_OWN);
  ANCHORS("set, not only", SET_OWN, NOT_ONLY);
  ANCHORS("not only, set", NOT_ONLY, SET_OWN);
  ANCHORS("set, not only, set", SET_OWN, NOT_ONLY, SET_OWN);
  ANCHORS("set, not only, only", SET_OWN, NOT_ONLY, ONLY);
  ANCHORS("only", ONLY);
  ANCHORS("only, not only", ONLY, NOT_ONLY);
  ANCHORS("empty", SET_EMPTY);
  ANCHORS("empty, not only", SET_EMPTY, NOT_ONLY);
  ANCHORS("empty, only", SET_EMPTY, ONLY);
  ANCHORS("null", SET_NULL);
  ANCHORS("set, null", SET_OWN, SET_NULL);
  ANCHORS("only, null", ONLY, SET_NULL);
  ANCHORS("set, null, only", SET_OWN, SET_NULL, ONLY);
  ANCHORS("set, empty", SET_OWN, SET_EMPTY);
  ANCHORS("set, intermediate", SET_OWN, SET_CA);
  ANCHORS("intermediate, set", SET_CA, SET_OWN);
  ANCHORS("set, bad", SET_OWN, SET_BAD);
  ANCHORS("bad", SET_BAD);
  ANCHORS("not an array", SET_NOT_AN_ARRAY);
  ANCHORS("partly bad", SET_PARTLY_BAD);
  printf("anchors of NULL: %d %d %d\n", (int)SecTrustSetAnchorCertificates(NULL, list(root, NULL)),
         (int)SecTrustSetAnchorCertificatesOnly(NULL, false), (int)SecTrustSetNetworkFetchAllowed(NULL, false));
}

/* Uses up freed memory, so that a certificate that nothing holds does not survive by chance. */
static void allocate(void) {
  for (int i = 0; i < 1000; i++) {
    CFDataRef data = CFDataCreate(NULL, (const UInt8*)"0123456789", 10);

    CFRelease(SecCertificateCreateWithData(NULL, data) ?: (SecCertificateRef)CFRetain(data));
    CFRelease(data);
  }
}

/* An array without callbacks does not keep its certificates: the trust has to. The second one has the data of an anchor
   that was set before. */
static void borrowed(void) {
  SecTrustRef trust = create(own);

  for (int i = 0; i < 2; i++) {
    SecCertificateRef anchor = NULL;

    read_case("own-anchor", &anchor);

    const void* value = anchor;
    CFArrayRef anchors = CFArrayCreate(NULL, &value, 1, NULL);

    SecTrustSetAnchorCertificates(trust, anchors);
    CFRelease(anchors);
    CFRelease(anchor);
    allocate();
    printf("anchors in an array without callbacks:");
    print("own", trust);
    printf("\n");
  }

  /* Under macho-run, a certificate of the chain stays when the anchors are replaced. macOS releases it. */
  if (macos) {
    CFRelease(trust);
    return;
  }

  SecCertificateRef last = SecTrustGetCertificateAtIndex(trust, 2);
  CFDataRef before = SecCertificateCopyData(last);

  SecTrustSetAnchorCertificates(trust, NULL);
  SecTrustEvaluateWithError(trust, NULL);
  allocate();

  CFDataRef after = SecCertificateCopyData(last);

  printf("certificate of the old chain: %s\n", after && CFEqual(before, after) ? "the same" : "gone");
  CFRelease(trust);
}

/* The same for the certificates of the trust: the first has a wrong signature and is released. Under macho-run, the
   certificate loaded next, which has the right one, gets its memory. */
static void borrowed_certificates(void) {
  CFDataRef data = SecCertificateCopyData((SecCertificateRef)CFArrayGetValueAtIndex(own.certificates, 0));
  CFDataRef ca = SecCertificateCopyData(ownCA);
  CFMutableDataRef broken = CFDataCreateMutableCopy(NULL, 0, data);
  SecTrustRef trust = NULL;

  CFDataGetMutableBytePtr(broken)[CFDataGetLength(broken) - 3] ^= 1;

  const void* values[] = {SecCertificateCreateWithData(NULL, ca), SecCertificateCreateWithData(NULL, broken)};
  const void* leaf_first[] = {values[1], values[0]};
  CFArrayRef certificates = CFArrayCreate(NULL, leaf_first, 2, NULL);

  SecTrustCreateWithCertificates(certificates, own.policy, &trust);
  CFRelease(certificates);
  CFRelease(values[0]);
  CFRelease(values[1]);
  /* The leaf was released last and is the first to be created again. */
  SecCertificateCreateWithData(NULL, data);
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  printf("certificates in an array without callbacks:");
  print("own", trust);
  printf("\n");
  CFRelease(trust);
}

/* Whether the chain "own-anchor" is trusted for a policy with NAME, before and after CHANGE has written to the
   name. */
static void named(const char* label, CFTypeRef name, void (^change)(void)) {
  SecPolicyRef policy = SecPolicyCreateSSL(true, (CFStringRef)name);
  SecTrustRef trust = NULL;

  SecTrustCreateWithCertificates(own.certificates, policy, &trust);
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  printf("%s: %d", label, SecTrustEvaluateWithError(trust, NULL));
  if (change)
    change();
  printf(" %d\n", SecTrustEvaluateWithError(trust, NULL));
  CFRelease(trust);
}

/* A policy keeps the name that it got: the caller may write to it afterwards. */
static void copies(void) {
  CFMutableStringRef wrong = CFStringCreateMutableCopy(NULL, 0, CFSTR("www.example.com"));
  CFMutableStringRef right = CFStringCreateMutableCopy(NULL, 0, CFSTR("www.example.org"));
  static char text[] = "www.example.com";
  CFStringRef borrowedText = CFStringCreateWithCStringNoCopy(NULL, text, kCFStringEncodingASCII, kCFAllocatorNull);
  int number = 0;

  named("name changed to the right one", wrong, ^{
    CFStringReplaceAll(wrong, CFSTR("www.example.org"));
  });
  named("name changed to a wrong one", right, ^{
    CFStringReplaceAll(right, CFSTR("www.example.com"));
  });
  named("borrowed name changed to the right one", borrowedText, ^{
    memcpy(text, "www.example.org", sizeof text);
  });
  /* Never on a Mac: with a name that is no string, trustd of macOS 27.3 aborts or does not answer, which stops the
     evaluations of every program of the user. selftest.sh passes "wrong-types" under macho-run. */
  if (wrongTypes) {
    named("data as name", CFDataCreate(NULL, (const UInt8*)"www.example.org", 15), NULL);
    named("number as name", CFNumberCreate(NULL, kCFNumberIntType, &number), NULL);
    named("array as name", list(CFSTR("www.example.org"), NULL), NULL);
  }
}

static CFDateRef date(CFAbsoluteTime time) {
  return CFDateCreate(NULL, time);
}

static void policies(void) {
  SecPolicyRef right = SecPolicyCreateSSL(true, CFSTR("www.example.org")), wrong = SecPolicyCreateSSL(true, CFSTR("www.example.com"));
  SecPolicyRef basic = SecPolicyCreateBasicX509(), client = SecPolicyCreateSSL(false, NULL);
  SecPolicyRef revocation = SecPolicyCreateRevocation(kSecRevocationUseAnyAvailableMethod);
  const struct {
    const char* label;
    CFTypeRef policies;
  } steps[] = {{"wrong name", wrong},
               {"right name", right},
               {"right and wrong", list(right, wrong)},
               {"wrong and right", list(wrong, right)},
               {"basic", basic},
               {"basic and wrong", list(basic, wrong)},
               {"client", client},
               {"server and client", list(right, client)},
               {"right and revocation", list(right, revocation)},
               {"NULL", NULL},
               {"empty", list(NULL, NULL)},
               {"not a policy", root},
               {"partly a policy", list(right, root)},
               {"a string", CFSTR("x")}};
  SecTrustRef trust = create(own);

  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
    SecTrustEvaluateWithError(trust, NULL);
    printf("policy %s: %d result=%d", steps[i].label, (int)SecTrustSetPolicies(trust, steps[i].policies), result(trust));
    print("own", trust);
    printf("\n");
  }
  printf("policies of NULL: %d\n", (int)SecTrustSetPolicies(NULL, right));
  CFDictionaryRef properties = SecPolicyCopyProperties(basic);

  printf("basic policy: %d entries, %s\n", (int)CFDictionaryGetCount(properties),
         CFEqual(CFDictionaryGetValue(properties, kSecPolicyOid), CFSTR("1.2.840.113635.100.1.2")) ? "X.509" : "other");
  CFRelease(trust);
}

/* A setter drops the chain of the evaluation before it: the count is that of the new settings. */
static void chains(void) {
  SecTrustRef trust = create(own);
  long count[5];

  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  SecTrustEvaluateWithError(trust, NULL);
  count[0] = SecTrustGetCertificateCount(trust);
  SecTrustSetAnchorCertificates(trust, list(ownCA, NULL));
  count[1] = SecTrustGetCertificateCount(trust);
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  SecTrustSetAnchorCertificatesOnly(trust, false);
  SecTrustEvaluateWithError(trust, NULL);
  SecTrustSetAnchorCertificates(trust, list(NULL, NULL));
  count[2] = SecTrustGetCertificateCount(trust);
  SecTrustSetAnchorCertificates(trust, list(ownCA, NULL));
  SecTrustEvaluateWithError(trust, NULL);
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  count[3] = SecTrustGetCertificateCount(trust);
  SecTrustSetVerifyDate(trust, date(0));
  count[4] = SecTrustGetCertificateCount(trust);
  printf("chain after the setters: %ld %ld %ld %ld, in 2001 %s\n", count[0], count[1], count[2], count[3],
         count[4] && !SecTrustEvaluateWithError(trust, NULL) ? "refused" : "?");
  CFRelease(trust);
}

static void results(void) {
  SecTrustRef trust = create(own);
  SecTrustResultType r = 99;

  printf("result before the anchors: %d\n", result(trust));
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  printf("result without an evaluation: %d\n", result(trust));
  SecTrustSetVerifyDate(trust, date(0));
  printf("result after a date in 2001: %d\n", result(trust));
  printf("older call: %d", (int)SecTrustEvaluate(trust, &r));
  printf(" result %u\n", r);
  SecTrustSetVerifyDate(trust, date(CFAbsoluteTimeGetCurrent()));
  r = 99;
  printf("older call: %d", (int)SecTrustEvaluate(trust, &r));
  printf(" result %u\n", r);
  printf("older call without result: %d\n", (int)SecTrustEvaluate(trust, NULL));
  r = 99;
  printf("older call without trust: %d", (int)SecTrustEvaluate(NULL, &r));
  printf(", %d\n", (int)SecTrustGetTrustResult(NULL, &r));
  printf("no place for the result: %d\n", (int)SecTrustGetTrustResult(trust, NULL));
  printf("OCSP response: %d result=%d\n", (int)SecTrustSetOCSPResponse(trust, CFDataCreate(NULL, (const UInt8*)"x", 1)),
         result(trust));
  CFRelease(trust);
}

static dispatch_queue_t queue;
static dispatch_semaphore_t done;
static const char key = 0;

static void one_async(const char* label, SecTrustRef trust) {
  __block int returned = 0;

  dispatch_sync(queue, ^{
    OSStatus status = SecTrustEvaluateAsyncWithError(trust, queue, ^(SecTrustRef t, bool trusted, CFErrorRef error) {
      printf("async %s: callback, same trust %d, trusted %d, error %ld, on the queue %d, after the call %d\n", label,
             t == trust, trusted, error ? (long)CFErrorGetCode(error) : 0, dispatch_get_specific(&key) != NULL, returned);
      dispatch_semaphore_signal(done);
    });

    returned = 1;
    printf("async %s: %d\n", label, (int)status);
    /* The call has to keep the trust. */
    CFRelease(trust);
  });
  if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC)))
    printf("async %s: no callback\n", label);
}

static void async(void) {
  SecTrustRef trust = create(own);

  queue = dispatch_queue_create("security-calls", NULL);
  done = dispatch_semaphore_create(0);
  dispatch_queue_set_specific(queue, &key, (void*)"", NULL);
  one_async("without anchor", create(own));
  SecTrustSetAnchorCertificates(trust, list(root, NULL));
  one_async("with anchor", trust);
  trust = create(own);
  printf("async without queue, block or trust: %d %d %d\n",
         (int)SecTrustEvaluateAsyncWithError(trust, NULL, ^(SecTrustRef t, bool trusted, CFErrorRef error) {
           (void)t, (void)trusted, (void)error;
         }),
         (int)SecTrustEvaluateAsyncWithError(trust, queue, NULL),
         (int)SecTrustEvaluateAsyncWithError(NULL, queue, ^(SecTrustRef t, bool trusted, CFErrorRef error) {
           (void)t, (void)trusted, (void)error;
         }));
  CFRelease(trust);
}

/* Evaluations while another thread changes the settings. The anchor of the chain is always the one set or none. */
static SecTrustRef shared;

static void* evaluate(void* arg) {
  (void)arg;
  for (int i = 0; i < 50; i++) {
    SecTrustEvaluateWithError(shared, NULL);

    CFArrayRef chain = SecTrustCopyCertificateChain(shared);

    if (chain)
      CFRelease(chain);
  }
  return NULL;
}

static void threads(void) {
  pthread_t t[4];

  shared = create(own);
  for (int i = 0; i < 4; i++)
    pthread_create(&t[i], NULL, evaluate, NULL);
  for (int i = 0; i < 100; i++) {
    CFArrayRef anchors = list(root, NULL);
    SecPolicyRef policy = SecPolicyCreateSSL(true, CFSTR("www.example.org"));
    CFDateRef now = date(CFAbsoluteTimeGetCurrent());

    SecTrustSetAnchorCertificates(shared, i % 2 ? anchors : NULL);
    SecTrustSetPolicies(shared, policy);
    SecTrustSetVerifyDate(shared, now);
    CFRelease(anchors);
    CFRelease(policy);
    CFRelease(now);
  }
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], NULL);
  printf("after the threads:");
  print("own", shared);
  printf("\n");
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IONBF, 0);
  if (argc < 3 || chdir(argv[1]))
    return 2;
  setenv("SSL_CERT_FILE", argv[2], 1);
  own = read_case("own-anchor", &root);
  ownCA = (SecCertificateRef)CFArrayGetValueAtIndex(own.certificates, 1);
  wrongTypes = argc == 4 && !strcmp(argv[3], "wrong-types");
  if (argc > 3 && !wrongTypes) {
    macos = true;
    host.certificates = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    host.policy = SecPolicyCreateSSL(true, CFStringCreateWithCString(NULL, argv[3], kCFStringEncodingUTF8));
    for (int i = 4; i < argc; i++)
      CFArrayAppendValue(host.certificates, load(argv[i]));
  } else {
    host = read_case("ok", NULL);
  }
  anchor_calls();
  policies();
  chains();
  results();
  borrowed();
  borrowed_certificates();
  copies();
  async();
  threads();
  return 0;
}
