// A program that links SystemConfiguration and CoreServices, as curl for macOS does, loads and runs. The proxy
// settings are asked for and released only.
#include <stddef.h>

extern const void* SCDynamicStoreCopyProxies(const void* store);
extern void CFRelease(const void* object);

int main(void) {
  const void* proxies = SCDynamicStoreCopyProxies(NULL);
  if (proxies)
    CFRelease(proxies);
  return 0;
}
