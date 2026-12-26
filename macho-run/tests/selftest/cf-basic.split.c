//--- cf-basic.c
// CoreFoundation from C: strings, arrays, dictionaries, numbers, property lists, retain counts, and the run loop
// with a repeating timer, CFRunLoopStop, CFRunLoopPerformBlock and CFRunLoopRunInMode with a timeout.
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>

static void print(const char* label, CFStringRef s) {
  char buf[512];
  if (!CFStringGetCString(s, buf, sizeof buf, kCFStringEncodingUTF8))
    snprintf(buf, sizeof buf, "(conversion failed)");
  printf("%s: %s\n", label, buf);
}

static int fired;
static void timer_cb(CFRunLoopTimerRef t, void* info) {
  (void)t;
  (void)info;
  fired++;
  printf("timer %d\n", fired);
  if (fired == 3)
    CFRunLoopStop(CFRunLoopGetCurrent());
}

int main(void) {
  CFStringRef s = CFStringCreateWithFormat(NULL, NULL, CFSTR("%d-%s-%@ %.2f"), 42, "abc", CFSTR("const"), 3.14159);
  print("format", s);
  printf("length %ld\n", (long)CFStringGetLength(s));
  CFMutableStringRef m = CFStringCreateMutableCopy(NULL, 0, s);
  CFStringAppend(m, CFSTR(" äöü"));
  CFStringUppercase(m, NULL);
  print("upper", m);
  printf("compare %d %d\n", (int)CFStringCompare(CFSTR("abc"), CFSTR("abd"), 0),
         (int)CFStringCompare(CFSTR("ABC"), CFSTR("abc"), kCFCompareCaseInsensitive));
  CFRange r = CFStringFind(s, CFSTR("abc"), 0);
  printf("find %ld %ld\n", (long)r.location, (long)r.length);
  CFArrayRef parts = CFStringCreateArrayBySeparatingStrings(NULL, s, CFSTR("-"));
  printf("parts %ld\n", (long)CFArrayGetCount(parts));
  for (CFIndex i = 0; i < CFArrayGetCount(parts); i++)
    print("  part", CFArrayGetValueAtIndex(parts, i));
  CFStringRef joined = CFStringCreateByCombiningStrings(NULL, parts, CFSTR("+"));
  print("joined", joined);

  CFMutableArrayRef a = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  for (int i = 5; i > 0; i--) {
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &i);
    CFArrayAppendValue(a, n);
    CFRelease(n);
  }
  CFArraySortValues(a, CFRangeMake(0, CFArrayGetCount(a)), (CFComparatorFunction)CFNumberCompare, NULL);
  for (CFIndex i = 0; i < CFArrayGetCount(a); i++) {
    int x;
    CFNumberGetValue(CFArrayGetValueAtIndex(a, i), kCFNumberIntType, &x);
    printf("%s%d", i ? " " : "array ", x);
  }
  printf("\n");
  CFIndex where = CFArrayBSearchValues(a, CFRangeMake(0, 5), CFArrayGetValueAtIndex(a, 3), (CFComparatorFunction)CFNumberCompare, NULL);
  printf("bsearch %ld\n", (long)where);

  CFMutableDictionaryRef d =
      CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFDictionarySetValue(d, CFSTR("one"), CFArrayGetValueAtIndex(a, 0));
  CFDictionarySetValue(d, CFSTR("str"), s);
  printf("dict count %ld\n", (long)CFDictionaryGetCount(d));
  int v = 0;
  CFNumberGetValue(CFDictionaryGetValue(d, CFSTR("one")), kCFNumberIntType, &v);
  printf("dict one %d, has two %d\n", v, (int)CFDictionaryContainsKey(d, CFSTR("two")));

  CFDataRef xml = CFPropertyListCreateData(NULL, d, kCFPropertyListXMLFormat_v1_0, 0, NULL);
  printf("plist bytes %ld\n", (long)CFDataGetLength(xml));
  CFPropertyListRef back = CFPropertyListCreateWithData(NULL, xml, 0, NULL, NULL);
  printf("plist round trip equal %d\n", (int)CFEqual(back, d));

  printf("retain count %ld\n", (long)CFGetRetainCount(s));
  CFRetain(s);
  printf("retain count %ld\n", (long)CFGetRetainCount(s));
  CFRelease(s);

  CFRunLoopTimerRef t = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + 0.01, 0.01, 0, 0, timer_cb, NULL);
  CFRunLoopAddTimer(CFRunLoopGetCurrent(), t, kCFRunLoopDefaultMode);
  CFRunLoopRun();
  printf("run loop stopped after %d\n", fired);
  CFRunLoopTimerInvalidate(t);
  __block int performed = 0;
  CFRunLoopPerformBlock(CFRunLoopGetCurrent(), kCFRunLoopDefaultMode, ^{
    performed++;
  });
  SInt32 res = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
  printf("perform %d, result %d\n", performed, (int)res);
  res = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
  printf("empty run result %d\n", (int)res);
  return 0;
}
//--- cf-basic.expected
format: 42-abc-const 3.14
length 17
upper: 42-ABC-CONST 3.14 ÄÖÜ
compare -1 0
find 3 3
parts 3
  part: 42
  part: abc
  part: const 3.14
joined: 42+abc+const 3.14
array 1 2 3 4 5
bsearch 3
dict count 2
dict one 1, has two 0
plist bytes 278
plist round trip equal 1
retain count 2
retain count 3
timer 1
timer 2
timer 3
run loop stopped after 3
perform 1, result 3
empty run result 3
