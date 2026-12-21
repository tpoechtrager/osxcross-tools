// host_info(HOST_BASIC_INFO) reports the CPU type of the slice that runs, as Apple's tools (otool, nm, size, lipo) use it
// to choose the slice of a universal file. Except on x86_64, the program's own mach header holds the same type: an Intel
// Mac reports CPU_TYPE_X86 with the subtype of x86_64h (checked on macOS 26).
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  host_basic_info_data_t info;
  mach_msg_type_number_t count = HOST_BASIC_INFO_COUNT;
  memset(&info, 0xff, sizeof(info));
  if (host_info(mach_host_self(), HOST_BASIC_INFO, (host_info_t)&info, &count) != KERN_SUCCESS) return 1;
  const struct mach_header* mh = _dyld_get_image_header(0);  // 0 for a program that is linked statically
#if defined(__x86_64__)
  if (info.cpu_type != CPU_TYPE_X86 || info.cpu_subtype != 8) return 5;
#else
  if (mh && info.cpu_type != mh->cputype) return 3;
  if (mh && info.cpu_subtype != (mh->cpusubtype & ~CPU_SUBTYPE_MASK)) return 4;
#endif
#if defined(__arm64__)
  if (info.cpu_type != CPU_TYPE_ARM64) return 5;
#elif defined(__ARM64_ARCH_8_32__)
  if (info.cpu_type != CPU_TYPE_ARM64_32) return 5;
#elif defined(__arm__)
  if (info.cpu_type != CPU_TYPE_ARM) return 5;
#endif
  if (info.avail_cpus < 1) return 6;
  puts("host-cpu-type: ok");
  return 0;
}
