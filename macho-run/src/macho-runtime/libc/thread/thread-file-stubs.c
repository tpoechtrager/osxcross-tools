/* mach_thread_self, which the Clang binaries link with LLVM_ENABLE_THREADS. */
#include <errno.h>
#include <stddef.h>

extern unsigned long emu_tself(void); /* libc/thread/pthread-stubs.c */

unsigned mach_thread_self(void) {
  return (unsigned)emu_tself();
}

