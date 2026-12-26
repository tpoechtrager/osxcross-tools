//--- sc-proxies.c
// The proxy settings of SystemConfiguration: the keys (as on macOS 26) and a dictionary.
#include <CoreFoundation/CoreFoundation.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <stdio.h>

int main(void) {
  CFStringRef keys[] = {kSCPropNetProxiesExceptionsList, kSCPropNetProxiesExcludeSimpleHostnames,
                        kSCPropNetProxiesFTPEnable,      kSCPropNetProxiesHTTPEnable,
                        kSCPropNetProxiesHTTPPort,       kSCPropNetProxiesHTTPProxy,
                        kSCPropNetProxiesHTTPSProxy,     kSCPropNetProxiesSOCKSProxy};

  for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) {
    char name[80] = "";
    CFStringGetCString(keys[i], name, sizeof name, kCFStringEncodingUTF8);
    printf("%s\n", name);
  }

  CFDictionaryRef d = SCDynamicStoreCopyProxies(NULL);
  printf("dictionary %d\n", d && CFGetTypeID(d) == CFDictionaryGetTypeID());
  if (d)
    CFRelease(d);
  return 0;
}
//--- sc-proxies.expected
ExceptionsList
ExcludeSimpleHostnames
FTPEnable
HTTPEnable
HTTPPort
HTTPProxy
HTTPSProxy
SOCKSProxy
dictionary 1
