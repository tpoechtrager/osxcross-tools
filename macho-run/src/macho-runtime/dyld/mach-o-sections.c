/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getsectiondata and getsegmentdata of <mach-o/getsect.h>: the address (slid as the image in memory) and size of
   a section or segment, found in the load commands of the mach header MH. The slide is the difference between
   MH and the vmaddr of __TEXT. */
#include <mach-o/loader.h>
#include <stdint.h>
#include <string.h>

#ifdef __LP64__
typedef struct mach_header_64 header_t;
typedef struct segment_command_64 segment_t;
typedef struct section_64 section_t;
#define SEGMENT_CMD LC_SEGMENT_64
#else
typedef struct mach_header header_t;
typedef struct segment_command segment_t;
typedef struct section section_t;
#define SEGMENT_CMD LC_SEGMENT
#endif

static const segment_t* next_segment(const struct load_command** lc, uint32_t* left) {
  while (*left) {
    const struct load_command* c = *lc;
    *lc = (const void*)((const char*)c + c->cmdsize);
    (*left)--;
    if (c->cmd == SEGMENT_CMD)
      return (const segment_t*)c;
  }
  return 0;
}

static intptr_t slide_of(const header_t* mh) {
  const struct load_command* lc = (const void*)(mh + 1);
  uint32_t left = mh->ncmds;
  const segment_t* s;

  while ((s = next_segment(&lc, &left)))
    if (!strncmp(s->segname, "__TEXT", 16))
      return (intptr_t)mh - (intptr_t)s->vmaddr;
  return 0;
}

uint8_t* getsectiondata(const header_t* mh, const char* segname, const char* sectname, unsigned long* size) {
  const struct load_command* lc = (const void*)(mh + 1);
  uint32_t left = mh->ncmds;
  const segment_t* s;

  while ((s = next_segment(&lc, &left))) {
    if (strncmp(s->segname, segname, 16))
      continue;
    const section_t* sect = (const section_t*)(s + 1);

    for (uint32_t i = 0; i < s->nsects; i++)
      if (!strncmp(sect[i].sectname, sectname, 16)) {
        *size = sect[i].size;
        return (uint8_t*)(sect[i].addr + slide_of(mh));
      }
  }
  return 0;
}

uint8_t* getsegmentdata(const header_t* mh, const char* segname, unsigned long* size) {
  const struct load_command* lc = (const void*)(mh + 1);
  uint32_t left = mh->ncmds;
  const segment_t* s;

  while ((s = next_segment(&lc, &left)))
    if (!strncmp(s->segname, segname, 16)) {
      *size = s->vmsize;
      return (uint8_t*)(s->vmaddr + slide_of(mh));
    }
  return 0;
}
