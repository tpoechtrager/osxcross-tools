/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The <mach-o/getsect.h> functions that return pointers to the load commands: getsectbyname, getsectdata and
   getsegbyname for the main executable, getsectbynamefromheader(_64) for any header. As in cctools, the addresses in the
   commands are not slid (getsectiondata of dyld/mach-o-sections.c slides them). */
#include <mach-o/loader.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern const void* _NSGetMachExecuteHeader(void);
extern const char _mh_execute_header[] __attribute__((weak_import));

/* The loader fills the image table of static programs only in 64-bit ones; in a static program _mh_execute_header is
   the program's. */
static const void* main_header(void) {
  const void* h = _NSGetMachExecuteHeader();

  return h ? h : (const void*)_mh_execute_header;
}

#define FIND(bits, header, segment, section, cmd_segment)                                                              \
  __attribute__((unused)) static const struct segment* find_segment##bits(const struct header* mh, const char* name) { \
    const struct load_command* lc = (const void*)(mh + 1);                                                             \
                                                                                                                       \
    for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const void*)((const char*)lc + lc->cmdsize)) {                      \
      const struct segment* s = (const void*)lc;                                                                       \
                                                                                                                       \
      if (lc->cmd == cmd_segment && !strncmp(s->segname, name, 16))                                                    \
        return s;                                                                                                      \
    }                                                                                                                  \
                                                                                                                       \
    return NULL;                                                                                                       \
  }                                                                                                                    \
                                                                                                                       \
  static const struct section* find_section##bits(const struct header* mh, const char* seg, const char* sec) {         \
    const struct load_command* lc = (const void*)(mh + 1);                                                             \
                                                                                                                       \
    for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const void*)((const char*)lc + lc->cmdsize)) {                      \
      const struct segment* s = (const void*)lc;                                                                       \
                                                                                                                       \
      if (lc->cmd != cmd_segment)                                                                                      \
        continue;                                                                                                      \
                                                                                                                       \
      const struct section* p = (const void*)(s + 1);                                                                  \
                                                                                                                       \
      for (uint32_t j = 0; j < s->nsects; j++) /* object files have one unnamed segment: match the section's */        \
        if (!strncmp(p[j].segname, seg, 16) && !strncmp(p[j].sectname, sec, 16))                                       \
          return &p[j];                                                                                                \
    }                                                                                                                  \
                                                                                                                       \
    return NULL;                                                                                                       \
  }

#undef segment_command
FIND(32, mach_header, segment_command, section, LC_SEGMENT)
FIND(64, mach_header_64, segment_command_64, section_64, LC_SEGMENT_64)

const struct section* getsectbynamefromheader(const struct mach_header* mh, const char* seg, const char* sec) {
  return find_section32(mh, seg, sec);
}

const struct section_64* getsectbynamefromheader_64(const struct mach_header_64* mh, const char* seg, const char* sec) {
  return find_section64(mh, seg, sec);
}

#ifdef __LP64__
#define MAIN_HEADER const struct mach_header_64
#define MAIN_SECTION struct section_64
#define MAIN_SEGMENT struct segment_command_64
#define MAIN(f) f##64
#else
#define MAIN_HEADER const struct mach_header
#define MAIN_SECTION struct section
#define MAIN_SEGMENT struct segment_command
#define MAIN(f) f##32
#endif

const MAIN_SECTION* mrun_getsectbyname(const char* seg, const char* sec) __asm("_getsectbyname");
const MAIN_SECTION* mrun_getsectbyname(const char* seg, const char* sec) {
  return MAIN(find_section)((MAIN_HEADER*)main_header(), seg, sec);
}

const MAIN_SEGMENT* mrun_getsegbyname(const char* name) __asm("_getsegbyname");
const MAIN_SEGMENT* mrun_getsegbyname(const char* name) {
  return MAIN(find_segment)((MAIN_HEADER*)main_header(), name);
}

char* getsectdata(const char* seg, const char* sec, unsigned long* size) {
  const MAIN_SECTION* s = mrun_getsectbyname(seg, sec);

  if (!s) {
    *size = 0;
    return NULL;
  }

  *size = (unsigned long)s->size;
  return (char*)(uintptr_t)s->addr;
}
