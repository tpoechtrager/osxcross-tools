/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Run the constructors of a static program, like dyld does for __mod_init_func. */
#include <mrun-ptrauth.h>

typedef void (*initfn)(int, char**, char**);
extern initfn mod_start[] __asm("section$start$__DATA$__mod_init_func");
extern initfn mod_end[] __asm("section$end$__DATA$__mod_init_func");

/* GCC -static puts them into __TEXT,__constructor. Not for arm64e: the loader could not sign pointers there. */
#ifndef __arm64e__
#define TEXT_CONSTRUCTORS 1
extern initfn ctor_start[] __asm("section$start$__TEXT$__constructor");
extern initfn ctor_end[] __asm("section$end$__TEXT$__constructor");
#endif

/* Each section of an image must have a size: the linker creates an empty section for the references above, and
   sanitizer runtimes that build a module map of the image report an empty section that starts where the next one
   does as an overlap ("Invalid dyld module map"). */
static void no_init(int argc, char** argv, char** envp) {
  (void)argc;
  (void)argv;
  (void)envp;
}
__attribute__((used, section("__DATA,__mod_init_func"))) static initfn mod_dummy = no_init;
#ifdef TEXT_CONSTRUCTORS
__attribute__((used, section("__TEXT,__constructor"))) static initfn ctor_dummy = no_init;
#endif

void run_mod_init(void) {
  for (initfn* p = mod_start; p < mod_end; p++)
    (*p)(0, 0, 0);
#ifdef TEXT_CONSTRUCTORS
  for (initfn* p = ctor_start; p < ctor_end; p++)
    (*p)(0, 0, 0);
#endif
}

/* Dyld-linked programs: the loader writes the initializers of the program here: the range of its
   __mod_init_func (start address, number of pointers) and of its __init_offsets (start address, number of
   32-bit offsets from the mach header, address of the mach header). start_dyn calls run_mod_init_dyn. */
unsigned long mrun_mod_init[5];

/* The same for the dylibs of the program, in the order of their initialization (the loader writes all of them, also
   those without initializers; an entry without a mach header ends the list). They run before the program's. */
unsigned long mrun_dep_init[256][5];
void mrun_run_init_entry(unsigned long* e);

void run_mod_init_dyn(void) {
  for (int k = 0; k < 256 && mrun_dep_init[k][4]; k++)
    mrun_run_init_entry(mrun_dep_init[k]);
  mrun_run_init_entry(mrun_mod_init);
}

/* Called with the mach header of each image right before its initializers, as dyld's _dyld_objc_notify_register:
   the Objective-C runtime runs the image's +load methods then (objc/objc-runtime.c). */
static void (*image_init_func)(const void* mh);

void mrun_set_image_init_func(void (*f)(const void* mh)) {
  image_init_func = f;
}

/* Also for the images of dlopen (dyld/dlfcn.c). */
void mrun_run_init_entry(unsigned long* e) {
  initfn* p = (initfn*)e[0];
  unsigned* o = (unsigned*)e[2];

  if (image_init_func && e[4])
    image_init_func((const void*)e[4]);
  for (unsigned long i = 0; i < e[1]; i++)
    p[i](0, 0, 0);
  for (unsigned long i = 0; i < e[3]; i++)
    ((initfn)MRUN_SIGN_FUNCTION(e[4] + o[i]))(0, 0, 0);
}
