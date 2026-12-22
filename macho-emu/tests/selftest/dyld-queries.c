/* The dyld and crt functions that AddressSanitizer uses: _NSGetArgc, _NSGetArgv, _NSGetProgname,
   _NSGetMachExecuteHeader, getsectiondata, getsegmentdata, _dyld_get_image_slide; the header of dyld and the
   missing shared cache (EMU_ONLY: only in the emulator; macOS has a cache and its dyld header is in it).
   The exit status is the number of the first check that failed. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <ptrauth.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* <crt_externs.h>, which the old iOS SDKs do not have */
extern int* _NSGetArgc(void);
extern char*** _NSGetArgv(void);
extern char** _NSGetProgname(void);
extern const void* _NSGetMachExecuteHeader(void);
extern intptr_t _dyld_get_image_slide(const struct mach_header* mh);

#ifdef __LP64__
typedef struct mach_header_64 header_t;
#else
typedef struct mach_header header_t;
#endif

int marker = 42;

int main(int argc, char** argv) {
  if (*_NSGetArgc() != argc || *_NSGetArgv() != argv || strcmp(*_NSGetProgname(), "dyld-queries"))
    return 1;

  const header_t* mh = (const header_t*)_dyld_get_image_header(0);
  if ((const void*)_NSGetMachExecuteHeader() != mh || mh->filetype != MH_EXECUTE)
    return 2;
  if (_dyld_get_image_slide((const void*)mh) != _dyld_get_image_vmaddr_slide(0))
    return 3;

  unsigned long size = 0;
  uint8_t* text = getsectiondata(mh, "__TEXT", "__text", &size);
  if (!text || (uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia) < (uintptr_t)text ||
      (uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia) >= (uintptr_t)text + size)
    return 4;
  uint8_t* data = getsectiondata(mh, "__DATA", "__data", &size);
  if (!data || (uintptr_t)&marker < (uintptr_t)data || (uintptr_t)&marker >= (uintptr_t)data + size)
    return 5;
  if (getsectiondata(mh, "__TEXT", "__nosuch", &size))
    return 6;
  uint8_t* seg = getsegmentdata(mh, "__TEXT", &size);
  if (seg != (uint8_t*)mh || !size)
    return 7;

#ifdef EMU_ONLY
  /* Through dlsym: the stubs of old SDKs do not list these. */
  const void* (*dyld_header)(void) = (const void* (*)(void))dlsym(RTLD_DEFAULT, "_dyld_get_dyld_header");
  bool (*cache_uuid)(unsigned char*) = (bool (*)(unsigned char*))dlsym(RTLD_DEFAULT, "_dyld_get_shared_cache_uuid");
  const void* (*cache_range)(size_t*) = (const void* (*)(size_t*))dlsym(RTLD_DEFAULT, "_dyld_get_shared_cache_range");
  int (*iterate_text)(const unsigned char*, void*) =
      (int (*)(const unsigned char*, void*))dlsym(RTLD_DEFAULT, "dyld_shared_cache_iterate_text");
  if (!dyld_header || !cache_uuid || !cache_range || !iterate_text)
    return 8;

  /* dyld: a mach header of type MH_DYLINKER with one __TEXT segment over its page. */
  const header_t* dh = (const header_t*)dyld_header();
  if (!dh || dh->filetype != MH_DYLINKER || dh->cputype != mh->cputype || _dyld_get_image_slide((const void*)dh))
    return 9;
  if (getsegmentdata(dh, "__TEXT", &size) != (uint8_t*)dh || !size)
    return 10;

  unsigned char uuid[16];
  size_t len = 1;
  /* No cache, but _dyld_get_shared_cache_range gives a header (libc/system/bsd-compat.c). AddressSanitizer takes
     [start, start + len - 1] as a range, so the length must not be 0. */
  if (cache_uuid(uuid) || !cache_range(&len) || !len)
    return 11;
  if (iterate_text(uuid, 0) != -1)
    return 12;
#endif
  printf("dyld-queries: ok\n");
  return 0;
}
