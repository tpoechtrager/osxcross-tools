/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* dlopen, dlsym, dlclose, dlerror and dladdr. The loader finds, maps and binds the images (mrun_dyld,
   src/loader/syscalls/system/dyld.cpp); this side runs their initializers and terminators and the callbacks of
   _dyld_register_func_for_add_image and _remove_image. One recursive lock keeps other threads out of dlopen and
   dlclose until the initializers, terminators and callbacks are done, as in dyld: an initializer may call dlopen.
   An initializer may also wait for a thread that calls dlsym, so the functions that run no code of an image take
   no lock: the loader serves one request at a time. */
#include <dlfcn.h>
#include <mrun-ptrauth.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef RTLD_MAIN_ONLY /* old SDKs */
#define RTLD_MAIN_ONLY ((void*)-5)
#endif
#ifndef RTLD_FIRST
#define RTLD_FIRST 0x100
#endif

typedef uintptr_t word; /* a word of the request: the pointer size of the guest */

enum { OP_OPEN = 1, OP_SYM = 2, OP_CLOSE = 3, OP_UNLOAD = 4, OP_ADDR = 5, OP_PREFLIGHT = 6 };

struct request {
  word op, arg[3], result, err, errsize, entries, cap, count;
};

extern long mrun_dyld(struct request*);
extern unsigned long mrun_tself(void);
extern void mrun_run_init_entry(unsigned long* e);           /* crt/mod-init.c */
extern void mrun_finalize_range(uintptr_t lo, uintptr_t hi); /* include/cxa-atexit.h */
extern void mrun_images_added(const unsigned long* inits, unsigned long n); /* dyld-images.c */
extern void mrun_image_removed(const void* mh, intptr_t slide);

/* The lock, of this file's own making so that fork can see its owner. Also for the callbacks of dyld-images.c. */
static volatile int lock;
static volatile unsigned long owner; /* the number of the thread that holds it, 0: none */
static unsigned depth;

void mrun_dyld_lock(void) {
  unsigned long me = mrun_tself();

  if (__atomic_load_n(&owner, __ATOMIC_RELAXED) != me) {
    mrun_lock(&lock);
    __atomic_store_n(&owner, me, __ATOMIC_RELAXED);
  }
  depth++;
}

void mrun_dyld_unlock(void) {
  if (!--depth) {
    __atomic_store_n(&owner, 0, __ATOMIC_RELAXED);
    mrun_unlock(&lock);
  }
}

/* The child of fork. A thread that held the lock does not exist here, unless it is the calling one. */
void mrun_dyld_after_fork(void) {
  if (owner != mrun_tself()) {
    owner = 0;
    depth = 0;
    lock = 0;
  }
}

/* The message of the last failure of each thread (4096 is MAXT of pthread-stubs.c), NULL once dlerror has
   returned it. */
#define ERRSIZE 1024
static char* errbuf[4097];
static char errset[4097];

/* The thread with the number ID does not exist any more (pthread-stubs.c). */
void mrun_dyld_forget(int id) {
  errset[id] = 0;
}

static char* thread_errbuf(void) {
  unsigned long me = mrun_tself();

  if (me > 4096)
    return 0;
  if (!errbuf[me])
    errbuf[me] = malloc(ERRSIZE);
  return errbuf[me];
}

/* Run the operation OP. On failure the message goes to the thread's dlerror buffer (not for dladdr, which
   does not set it). As with dyld, only the first failure of a thread allocates that buffer: AddressSanitizer
   calls dlsym while it initializes itself, and its malloc waits for that to end. */
static long call(struct request* r, int op, word a, word b, word c, unsigned long* entries, word cap) {
  char msg[ERRSIZE];
  long rc;

  memset(r, 0, sizeof *r);
  r->op = op;
  r->arg[0] = a;
  r->arg[1] = b;
  r->arg[2] = c;
  r->err = op == OP_ADDR ? 0 : (word)msg;
  r->errsize = op == OP_ADDR ? 0 : ERRSIZE;
  r->entries = (word)entries;
  r->cap = cap;
  rc = mrun_dyld(r);
  if (rc == -2 && op != OP_ADDR) {
    strcpy(msg, "dynamic loading is not available in a static program");
    rc = -1;
  }

  char* e = rc == -1 && op != OP_ADDR ? thread_errbuf() : 0;
  if (e) {
    memcpy(e, msg, ERRSIZE);
    errset[mrun_tself()] = 1;
  }
  return rc;
}

#define MAX_ENTRIES 256

void* dlopen(const char* path, int mode) {
  struct request r;
  unsigned long* inits;
  void* h = 0;

  /* As dyld: dlopen(NULL) gives the handle that searches every global image. */
  if (!path)
    return (mode & RTLD_FIRST) ? RTLD_MAIN_ONLY : RTLD_DEFAULT;
  inits = malloc(MAX_ENTRIES * 5 * sizeof *inits);
  if (!inits)
    return 0;
  const int locked = !(mode & RTLD_NOLOAD); /* nothing to run without a new image */
  if (locked)
    mrun_dyld_lock();
  if (call(&r, OP_OPEN, (word)path, (word)mode, (word)__builtin_return_address(0), inits, MAX_ENTRIES) == 0) {
    const word n = r.count < MAX_ENTRIES ? r.count : MAX_ENTRIES;

    h = (void*)r.result;
    /* Each new image (initializer ranges and mach header), dependencies first. dyld tells the callbacks about
       them before it runs the initializers. */
    mrun_images_added(inits, n);
    for (word i = 0; i < n; i++)
      mrun_run_init_entry(inits + 5 * i);
  }

  if (locked)
    mrun_dyld_unlock();
  free(inits);
  return h;
}

/* Whether dlopen would succeed, without running initializers or keeping what it loaded (the loader rolls back). */
_Bool dlopen_preflight(const char* path) {
  struct request r;

  if (!path || !*path)
    return 0;
  return call(&r, OP_PREFLIGHT, (word)path, (word)RTLD_LAZY, (word)__builtin_return_address(0), 0, 0) == 0;
}

void* dlsym(void* handle, const char* name) {
  struct request r;

  if (!name)
    return 0;
  call(&r, OP_SYM, (word)handle, (word)name, (word)__builtin_return_address(0), 0, 0);
#ifdef __arm64e__
  if (r.count) /* the symbol is code: dyld gives a function pointer */
    return MRUN_SIGN_FUNCTION(r.result);
#endif
  return (void*)r.result;
}

int dlclose(void* handle) {
  struct request r;
  unsigned long* gone;
  int rc = 0;

  if (handle == RTLD_DEFAULT || handle == RTLD_MAIN_ONLY)
    return 0;
  gone = malloc(MAX_ENTRIES * 5 * sizeof *gone);
  if (!gone)
    return -1;
  mrun_dyld_lock();
  if (call(&r, OP_CLOSE, (word)handle, 0, 0, gone, MAX_ENTRIES) != 0)
    rc = -1;
  else if (r.count) {
    /* Each image that is no longer used, those that need others first: the destructors and atexit functions
       that it registered, its __mod_term_func, then the callbacks; then the loader unmaps them. */
    for (word i = 0; i < r.count && i < MAX_ENTRIES; i++) {
      unsigned long* g = gone + 5 * i;
      void (**term)(void) = (void (**)(void))g[2];

      mrun_finalize_range(g[0], g[1]);
      for (unsigned long k = g[3]; k > 0; k--)
        term[k - 1]();
      mrun_image_removed((const void*)g[0], (intptr_t)g[4]);
    }

    call(&r, OP_UNLOAD, 0, 0, 0, 0, 0);
  }

  mrun_dyld_unlock();
  free(gone);
  return rc;
}

char* dlerror(void) {
  unsigned long me = mrun_tself();

  if (me > 4096 || !errset[me])
    return 0;
  errset[me] = 0;
  return errbuf[me];
}

int dladdr(const void* addr, Dl_info* info) {
  struct request r;
  unsigned long out[5];

  if (call(&r, OP_ADDR, (word)addr, 0, 0, out, 1) != 0)
    return 0;

  info->dli_fname = (const char*)out[0];
  info->dli_fbase = (void*)out[1];
  info->dli_sname = (const char*)out[2];
  info->dli_saddr = (void*)out[3];
  return 1;
}
