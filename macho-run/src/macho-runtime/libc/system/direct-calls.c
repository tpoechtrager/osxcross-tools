/* See include/mrun-direct.h. */
#include <mrun-direct.h>
#include <mrun-interface.h>

#ifdef __x86_64__
extern void* mrun_direct(long function);

long (*mrun_direct_clock)(long, long[2]);

void mrun_direct_init(void) {
  mrun_direct_clock = (long (*)(long, long[2]))mrun_direct(MRUN_DIRECT_CLOCK);
}
#endif
