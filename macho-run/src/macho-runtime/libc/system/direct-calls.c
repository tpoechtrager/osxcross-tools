/* See include/mrun-direct.h. */
#include <mrun-direct.h>
#include <mrun-interface.h>

#ifdef __x86_64__
extern void* mrun_direct(long function);
extern void mrun_tyield_raw(void);

long (*mrun_direct_clock)(long, long[2]);
long (*mrun_direct_wake)(volatile void*, long);
long (*mrun_direct_yield)(void);

void mrun_direct_init(void) {
  mrun_direct_clock = (long (*)(long, long[2]))mrun_direct(MRUN_DIRECT_CLOCK);
  mrun_direct_wake = (long (*)(volatile void*, long))mrun_direct(MRUN_DIRECT_WAKE);
  mrun_direct_yield = (long (*)(void))mrun_direct(MRUN_DIRECT_YIELD);
}

void mrun_tyield(void) {
  if (mrun_direct_yield)
    mrun_direct_yield();
  else
    mrun_tyield_raw();
}
#endif
