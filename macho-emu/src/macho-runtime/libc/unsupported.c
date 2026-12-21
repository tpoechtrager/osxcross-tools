// LLVM links driver, process and directory services even for -cc1. Report
// unsupported operations to the guest.
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <malloc/malloc.h>
#include <mach-o/loader.h>

#define UNAVAILABLE(name)                                                                          \
  int name(void) {                                                                                 \
    errno = ENOSYS;                                                                                \
    return -1;                                                                                     \
  }
UNAVAILABLE(getpriority)
UNAVAILABLE(setpriority)
UNAVAILABLE(copyfile)
/* dladdr and the other dyld functions are in dyld/dlfcn.c and dyld/dyld-images.c. */

static int name16(const char* a, const char* b) {
  return strncmp(a, b, 16) == 0;
}

uint8_t* getsectdatafromheader(const struct mach_header* h, const char* seg, const char* sec,
                               uint32_t* size) {
  const struct load_command* lc = (const void*)((const char*)h + sizeof(*h));
  uint32_t i, j;
  *size = 0;
  for (i = 0; i < h->ncmds; ++i) {
    if (lc->cmd == LC_SEGMENT) {
      const struct segment_command* s = (const void*)lc;
      const struct section* p = (const void*)(s + 1);

      if (name16(s->segname, seg))
        for (j = 0; j < s->nsects; ++j)
          if (name16(p[j].sectname, sec)) {
            *size = p[j].size;
            return (uint8_t*)(uintptr_t)p[j].addr;
          }
    }

    lc = (const void*)((const char*)lc + lc->cmdsize);
  }

  return NULL;
}

uint8_t* getsectdatafromheader_64(const struct mach_header_64* h, const char* seg, const char* sec,
                                  uint64_t* size) {
  const struct load_command* lc = (const void*)((const char*)h + sizeof(*h));
  uint32_t i, j;
  *size = 0;
  for (i = 0; i < h->ncmds; ++i) {
    if (lc->cmd == LC_SEGMENT_64) {
      const struct segment_command_64* s = (const void*)lc;
      const struct section_64* p = (const void*)(s + 1);

      if (name16(s->segname, seg))
        for (j = 0; j < s->nsects; ++j)
          if (name16(p[j].sectname, sec)) {
            *size = p[j].size;
            return (uint8_t*)(uintptr_t)p[j].addr;
          }
    }

    lc = (const void*)((const char*)lc + lc->cmdsize);
  }

  return NULL;
}

size_t confstr(void) {
  errno = EINVAL;
  return 0;
}

/* pthread_create, pthread_join and pthread_detach are in dylib-libc.c. */
int getpwuid_r(unsigned id, void* pwd, char* buf, size_t n, void** out) {
  (void)id;
  (void)pwd;
  (void)buf;
  (void)n;
  *out = NULL;
  return ENOENT;
}

int getpwnam_r(const char* name, void* pwd, char* buf, size_t n, void** out) {
  (void)name;
  return getpwuid_r(0, pwd, buf, n, out);
}

malloc_zone_t* malloc_default_zone(void) {
  return NULL;
}

