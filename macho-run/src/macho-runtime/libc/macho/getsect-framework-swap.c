/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The rest of <mach-o/getsect.h>: getsectdatafromFramework and getsectbynamefromheaderwithswap(_64). */
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The section of the loaded image .../NAME.framework/.../NAME, at its address in memory. */
char* getsectdatafromFramework(const char* name, const char* seg, const char* sec, unsigned long* size) {
  char directory[1024];

  *size = 0;

  if ((size_t)snprintf(directory, sizeof directory, "/%s.framework/", name) >= sizeof directory)
    return NULL;

  for (uint32_t i = 0; i < _dyld_image_count(); i++) {
    const char* path = _dyld_get_image_name(i);
    const char* file = path ? strrchr(path, '/') : NULL;

    if (file && !strcmp(file + 1, name) && strstr(path, directory))
      return (char*)getsectiondata((const void*)_dyld_get_image_header(i), seg, sec, size);
  }

  return NULL;
}

#define SWAP32(f) f = __builtin_bswap32(f)
#define SWAP64(f) f = __builtin_bswap64(f)

/* With fSwap the segment commands and their sections are in the other byte order and are converted in place. The
   mach_header may be in either order; the other load commands are not touched. */
#define FIND_SWAP(name, result, header, segment, section, cmd_segment, cigam, SWAPW)                                   \
  const struct result* name(struct header* mh, const char* segname, const char* sectname, int swap) {                  \
    uint32_t n = mh->magic == cigam ? __builtin_bswap32(mh->ncmds) : mh->ncmds;                                        \
    char* p = (char*)(mh + 1);                                                                                         \
    const void* found = NULL;                                                                                          \
                                                                                                                       \
    for (uint32_t i = 0; i < n; i++) {                                                                                 \
      struct segment* s = (struct segment*)p;                                                                          \
      uint32_t cmd = swap ? __builtin_bswap32(s->cmd) : s->cmd;                                                        \
      uint32_t length = swap ? __builtin_bswap32(s->cmdsize) : s->cmdsize;                                             \
                                                                                                                       \
      p += length;                                                                                                     \
                                                                                                                       \
      if (cmd != cmd_segment)                                                                                          \
        continue;                                                                                                      \
                                                                                                                       \
      struct section* sections = (struct section*)(s + 1);                                                             \
                                                                                                                       \
      if (swap) {                                                                                                      \
        s->cmd = cmd;                                                                                                  \
        s->cmdsize = length;                                                                                           \
        SWAPW(s->vmaddr);                                                                                              \
        SWAPW(s->vmsize);                                                                                              \
        SWAPW(s->fileoff);                                                                                             \
        SWAPW(s->filesize);                                                                                            \
        SWAP32(s->maxprot);                                                                                            \
        SWAP32(s->initprot);                                                                                           \
        SWAP32(s->nsects);                                                                                             \
        SWAP32(s->flags);                                                                                              \
      }                                                                                                                \
                                                                                                                       \
      for (uint32_t j = 0; j < s->nsects; j++) {                                                                       \
        struct section* c = &sections[j];                                                                              \
                                                                                                                       \
        if (swap) {                                                                                                    \
          SWAPW(c->addr);                                                                                              \
          SWAPW(c->size);                                                                                              \
          SWAP32(c->offset);                                                                                           \
          SWAP32(c->align);                                                                                            \
          SWAP32(c->reloff);                                                                                           \
          SWAP32(c->nreloc);                                                                                           \
          SWAP32(c->flags);                                                                                            \
          SWAP32(c->reserved1);                                                                                        \
          SWAP32(c->reserved2);                                                                                        \
        }                                                                                                              \
                                                                                                                       \
        if (!found && !strncmp(c->segname, segname, 16) && !strncmp(c->sectname, sectname, 16))                        \
          found = c;                                                                                                   \
      }                                                                                                                \
    }                                                                                                                  \
                                                                                                                       \
    return (const struct result*)found;                                                                                \
  }

#undef segment_command
FIND_SWAP(getsectbynamefromheaderwithswap, section, mach_header, segment_command, section, LC_SEGMENT, MH_CIGAM, SWAP32)
/* <mach-o/getsect.h> declares the result as a struct section. */
FIND_SWAP(getsectbynamefromheaderwithswap_64, section, mach_header_64, segment_command_64, section_64, LC_SEGMENT_64,
          MH_CIGAM_64, SWAP64)
