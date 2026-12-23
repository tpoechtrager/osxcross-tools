
#include <emu-fork.h>
#include <emu-ptrauth.h>
#include <stdint.h>
#include <string.h>
/* One process, one destructor stack. LLVM registers more than 1024 objects. */
extern void* realloc(void*, size_t);

struct destructor {
  void (*f)(void*);
  void* arg;
  void* dso;
};
static struct destructor* fns;
static size_t nfns, capacity;
static volatile int fns_lock; /* the list; a destructor runs outside it and may register more */
EMU_FORK_LOCK(fns_lock, EMU_RANK_OUTER);

static void run_all(void) {
  for (;;) {
    struct destructor d;

    emu_lock(&fns_lock);
    if (!nfns) {
      /* Under the same lock as the test: a destructor that another thread registers now goes into a new list,
         with a new atexit(run_all). */
      free(fns);
      fns = NULL;
      capacity = 0;
      emu_unlock(&fns_lock);
      break;
    }

    d = fns[--nfns];
    emu_unlock(&fns_lock);
    d.f(d.arg);
  }
}

static int cxa_atexit_locked(void (*f)(void*), void* arg, void* dso);

int __cxa_atexit(void (*f)(void*), void* arg, void* dso) {
  emu_lock(&fns_lock);
  int r = cxa_atexit_locked(f, arg, dso);
  emu_unlock(&fns_lock);
  return r;
}

extern void emu_atexit_finalize_range(uintptr_t lo, uintptr_t hi); /* libc/stdlib/exit.c */

/* dlclose unloads the image at LO..HI: like __cxa_finalize_ranges of Darwin's libc, run the destructors that
   it registered (its dso handle or a function in it), the last one first, and the atexit functions in it. */
void emu_finalize_range(uintptr_t lo, uintptr_t hi) {
  for (;;) {
    struct destructor d;
    size_t i;

    emu_lock(&fns_lock);
    for (i = nfns; i > 0; i--) {
      d = fns[i - 1];
      if (((uintptr_t)d.dso >= lo && (uintptr_t)d.dso < hi) || (EMU_FUNCTION_ADDRESS(d.f) >= lo && EMU_FUNCTION_ADDRESS(d.f) < hi))
        break;
    }

    if (!i) {
      emu_unlock(&fns_lock);
      break;
    }

    memmove(fns + i - 1, fns + i, (nfns - i) * sizeof *fns);
    nfns--;
    emu_unlock(&fns_lock);
    d.f(d.arg);
  }

  emu_atexit_finalize_range(lo, hi);
}

static int cxa_atexit_locked(void (*f)(void*), void* arg, void* dso) {
  if (nfns == capacity) {
    size_t next = capacity ? capacity * 2 : 64;

    if (next < capacity || next > (size_t)-1 / sizeof *fns)
      return -1;
    struct destructor* p = realloc(fns, next * sizeof *fns);

    if (!p)
      return -1;
    if (!capacity && atexit(run_all)) {
      free(p);
      return -1;
    }

    fns = p;
    capacity = next;
  }

  fns[nfns++] = (struct destructor){f, arg, dso};
  return 0;
}
