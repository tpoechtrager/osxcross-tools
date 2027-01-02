/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The images of the program, for _dyld_image_count and friends and for the unwinder. The loader writes
   one entry for each image (the program first, then its dylibs in load order, the C library image last)
   into mrun_images; an entry without a mach header ends the list. */
#include <stdbool.h>
#include <stdint.h>
#include "mrun-interface.h"

/* The loader checks it before it runs a program on this library. */
const struct mrun_interface mrun_interface = {MACHO_RUN_INTERFACE_TAG, MACHO_RUN_INTERFACE};

#define MRUN_MAX_IMAGES 256
#define MRUN_NAME 200

struct mrun_image {
  uintptr_t mh, end, eh, eh_size, ui, ui_size, slide;
  char name[MRUN_NAME];
};

struct mrun_image mrun_images[MRUN_MAX_IMAGES + 1];

struct dyld_unwind_sections {
  const void* mh;
  const void* dwarf_section;
  uintptr_t dwarf_section_length;
  const void* compact_unwind_section;
  uintptr_t compact_unwind_section_length;
};

/* What libSystem gives libunwind on Darwin: the unwind sections of the image that holds ADDR. */
bool mrun_find_unwind_sections(void* addr, struct dyld_unwind_sections* info) {
  for (int i = 0; i < MRUN_MAX_IMAGES; i++) {
    struct mrun_image* r = mrun_images + i;

    if (r->mh && (uintptr_t)addr >= r->mh && (uintptr_t)addr < r->end) {
      info->mh = (const void*)r->mh;
      info->dwarf_section = (const void*)r->eh;
      info->dwarf_section_length = r->eh_size;
      info->compact_unwind_section = (const void*)r->ui;
      info->compact_unwind_section_length = r->ui_size;
      return true;
    }
  }

  return false;
}

/* dlopen fills a free entry or appends one. dlclose leaves a free entry with a mach header of 1 and an end of 0,
   so that the list goes on; the functions below skip it. */
static struct mrun_image* live(uint32_t i) {
  for (int k = 0; k < MRUN_MAX_IMAGES && mrun_images[k].mh; k++)
    if (mrun_images[k].end && i-- == 0)
      return mrun_images + k;
  return 0;
}

uint32_t _dyld_image_count(void) {
  uint32_t n = 0;

  for (int k = 0; k < MRUN_MAX_IMAGES && mrun_images[k].mh; k++)
    if (mrun_images[k].end)
      n++;
  return n;
}

const char* _dyld_get_image_name(uint32_t i) {
  struct mrun_image* r = live(i);
  return r ? r->name : 0;
}

const void* _dyld_get_image_header(uint32_t i) {
  struct mrun_image* r = live(i);
  return r ? (const void*)r->mh : 0;
}

intptr_t _dyld_get_image_vmaddr_slide(uint32_t i) {
  struct mrun_image* r = live(i);
  return r ? (intptr_t)r->slide : 0;
}

/* The callbacks of _dyld_register_func_for_add_image and _remove_image (dlfcn.c calls them). */
typedef void (*image_fn)(const void* mh, intptr_t slide);
#define MRUN_MAX_CALLBACKS 64
static image_fn add_fns[MRUN_MAX_CALLBACKS], remove_fns[MRUN_MAX_CALLBACKS];
static int n_add, n_remove;
extern void mrun_dyld_lock(void); /* dlfcn.c: the lock of dlopen and dlclose */
extern void mrun_dyld_unlock(void);

/* As dyld: the new callback hears of every image that is loaded already, and of every later one once. The
   lock keeps dlopen out between the two; it is recursive, so a callback may call dlopen. */
void _dyld_register_func_for_add_image(image_fn f) {
  mrun_dyld_lock();
  uint32_t loaded = _dyld_image_count();

  if (n_add < MRUN_MAX_CALLBACKS)
    add_fns[n_add++] = f;
  for (uint32_t i = 0; i < loaded && i < _dyld_image_count(); i++)
    f(_dyld_get_image_header(i), _dyld_get_image_vmaddr_slide(i));
  mrun_dyld_unlock();
}

void _dyld_register_func_for_remove_image(image_fn f) {
  mrun_dyld_lock();
  if (n_remove < MRUN_MAX_CALLBACKS)
    remove_fns[n_remove++] = f;
  mrun_dyld_unlock();
}

static void image_added(const void* mh, int callbacks) {
  for (int i = 0; i < MRUN_MAX_IMAGES && mrun_images[i].mh; i++)
    if (mrun_images[i].end && mrun_images[i].mh == (uintptr_t)mh)
      for (int k = 0; k < callbacks; k++)
        add_fns[k](mh, (intptr_t)mrun_images[i].slide);
}

/* dlopen has loaded the N images of INITS (their mach header is word 4 of 5). All of them are in the list
   already, so a callback that another callback registers now has heard of them in _dyld_register_func_for_add_image. */
void mrun_images_added(const unsigned long* inits, unsigned long n) {
  const int callbacks = n_add;

  for (unsigned long i = 0; i < n; i++)
    image_added((const void*)inits[5 * i + 4], callbacks);
}

void mrun_image_removed(const void* mh, intptr_t slide) {
  for (int k = 0; k < n_remove; k++)
    remove_fns[k](mh, slide);
}

/* The slide of the image with the mach header MH; 0 for the header of dyld and for an unknown header. */
intptr_t _dyld_get_image_slide(const void* mh) {
  for (int k = 0; k < MRUN_MAX_IMAGES && mrun_images[k].mh; k++)
    if (mrun_images[k].end && mrun_images[k].mh == (uintptr_t)mh)
      return (intptr_t)mrun_images[k].slide;
  return 0;
}

/* There is no dyld: the loader maps a page with a mach header of type MH_DYLINKER (install name /usr/lib/dyld,
   one __TEXT segment of that page) and writes its address here. AddressSanitizer lists that image as dyld, found
   through _dyld_get_dyld_header or, without a shared cache, as the start of a memory region. */
uintptr_t mrun_dyld_header;

const void* _dyld_get_dyld_header(void) {
  return (const void*)mrun_dyld_header;
}

/* The LC_UUID of the image with the mach header MH; false for a header that is no loaded image (macOS 26 also
   answers false for an address that is not the header of an image). */
_Bool _dyld_get_image_uuid(const void* mh, unsigned char uuid[16]) {
  const uint32_t* h = mh;
  const char* lc;
  int known = mh && (uintptr_t)mh == mrun_dyld_header;

  for (int k = 0; !known && mh && k < MRUN_MAX_IMAGES && mrun_images[k].mh; k++)
    known = mrun_images[k].end && mrun_images[k].mh == (uintptr_t)mh;
  if (!known)
    return 0;
  lc = (const char*)mh + (h[0] == 0xfeedfacf ? 32 : 28); /* mach_header_64 or mach_header */
  for (uint32_t i = 0; i < h[4]; i++) {                  /* ncmds */
    if (((const uint32_t*)lc)[0] == 0x1b) {                /* LC_UUID */
      for (int b = 0; b < 16; b++)
        uuid[b] = (unsigned char)lc[8 + b];
      return 1;
    }
    lc += ((const uint32_t*)lc)[1];
  }
  return 0;
}

const void* _NSGetMachExecuteHeader(void) {
  return _dyld_get_image_header(0);
}

/* ---- no dyld shared cache (_dyld_get_shared_cache_range is in libc/system/bsd-compat.c) ---- */
bool _dyld_get_shared_cache_uuid(unsigned char uuid[16]) {
  for (int i = 0; i < 16; i++)
    uuid[i] = 0;
  return false;
}

/* dyld returns -1 when there is no cache of that UUID. */
int dyld_shared_cache_iterate_text(const unsigned char uuid[16], void* callback) {
  (void)uuid;
  (void)callback;
  return -1;
}
