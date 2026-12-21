/* Thread and process services that the Clang binaries link with LLVM_ENABLE_THREADS. The guest runs as one
   thread, so these report success without doing anything. */
#include <errno.h>
#include <stddef.h>

int pthread_sigmask(int how, const void* set, void* old) {
  (void)how;
  (void)set;
  (void)old;
  return 0;
}

extern unsigned long emu_tself(void); /* libc/pthread-stubs.c */

unsigned mach_thread_self(void) {
  return (unsigned)emu_tself();
}

int mach_port_deallocate(unsigned task, unsigned port) {
  (void)task;
  (void)port;
  return 0;
}

/* mmap gives the guest a copy of the file, so there is nothing to write back. */
int msync(void* addr, size_t len, int flags) {
  (void)addr;
  (void)len;
  (void)flags;
  return 0;
}

int pthread_set_qos_class_self_np(int qos, int prio) {
  (void)qos;
  (void)prio;
  return 0;
}
