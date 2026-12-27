/* The registry of IOKit where a search finds nothing, and hw.product. The .expected file is the output on macOS 27. */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <errno.h>
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>

int main(void) {
  io_registry_entry_t parent = 12345;
  io_connect_t connection = 12345;
  uint32_t outputs = 0;
  size_t size = 0;
  long long id = 0;

  printf("missing path: %u\n", IORegistryEntryFromPath(kIOMainPortDefault, "IOService:/does-not-exist"));
  kern_return_t r = IORegistryEntryGetParentEntry(MACH_PORT_NULL, "IOService", &parent);
  printf("parent of no entry: %#x, %u\n", r, parent);

  CFMutableDictionaryRef matching = IORegistryEntryIDMatching(77);
  CFNumberRef value = CFDictionaryGetValue(matching, CFSTR("IORegistryEntryID"));
  CFNumberGetValue(value, kCFNumberSInt64Type, &id);
  printf("matching: %ld keys, ID %lld\n", (long)CFDictionaryGetCount(matching), id);
  CFRelease(matching);

  r = IOServiceOpen(MACH_PORT_NULL, mach_task_self(), 0, &connection);
  printf("open: %#x, %u\n", r, connection);
  printf("close: %#x\n", IOServiceClose(MACH_PORT_NULL));
  printf("call: %#x\n", IOConnectCallMethod(MACH_PORT_NULL, 0, 0, 0, 0, 0, 0, &outputs, 0, &size));
  printf("call with a structure: %#x\n", IOConnectCallStructMethod(MACH_PORT_NULL, 0, 0, 0, 0, &size));

  char model[64] = "", product[64] = "";
  size = sizeof model;
  sysctlbyname("hw.model", model, &size, NULL, 0);
  size = sizeof product;
  if (sysctlbyname("hw.product", product, &size, NULL, 0))
    printf("hw.product: %s\n", strerror(errno));
  else
    printf("hw.product: %s\n", !strcmp(model, product) && size == strlen(product) + 1 ? "the model" : "differs");

  size = sizeof id;
  if (sysctlbyname("hw.optional.avx512vnni", &id, &size, NULL, 0))
    printf("hw.optional.avx512vnni: %s\n", strerror(errno));

#ifdef __aarch64__
  // Names that exist, with the value 0 on an M1.
  int sme;
  size = sizeof sme;
  if (sysctlbyname("hw.optional.arm.FEAT_SME", &sme, &size, NULL, 0) ||
      sysctlbyname("hw.optional.arm.FEAT_SME2", &sme, &size, NULL, 0))
    printf("hw.optional.arm.FEAT_SME: %s\n", strerror(errno));
#endif
  return 0;
}
