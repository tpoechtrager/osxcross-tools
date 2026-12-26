// Calls of libSystem that only the ThreadSanitizer runtime imports: fileno_unlocked, os_lock_trylock, sigblock,
// sigsetmask and vm_region_64 (its two XPC calls are in xpc-reply.c). Exit code 0 when all checks pass, else 1 (the
// line is on stderr).
#include <mach/mach.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#define CHECK(c)                                                    \
  do {                                                              \
    if (!(c)) {                                                     \
      fprintf(stderr, "libsystem-tsan: line %d: %s\n", __LINE__, #c); \
      exit(1);                                                      \
    }                                                               \
  } while (0)

// Declared here: not every SDK has them in a header, and vm_region_64 is marked unavailable in some.
int unlocked_fileno(FILE*) __asm("_fileno_unlocked"); // a macro in <stdio.h>
int sigblock(int);
int sigsetmask(int);
extern char os_lock_type_unfair __asm("__os_lock_type_unfair");
_Bool os_lock_trylock(void*);
void os_lock_unlock(void*);
kern_return_t region_64(mach_port_t, vm_address_t*, vm_size_t*, int, int*, mach_msg_type_number_t*, mach_port_t*)
    __asm("_vm_region_64");

int main(void) {
  CHECK(unlocked_fileno(stdin) == 0 && unlocked_fileno(stderr) == 2);

  int before = sigblock(sigmask(SIGUSR1));
  CHECK(sigblock(sigmask(SIGUSR2)) == (before | sigmask(SIGUSR1)));
  CHECK(sigsetmask(before) == (before | sigmask(SIGUSR1) | sigmask(SIGUSR2)));
  CHECK(sigblock(0) == before);

  struct {
    void* type;
    int word;
  } lock = {&os_lock_type_unfair, 0};
  CHECK(os_lock_trylock(&lock));
  CHECK(!os_lock_trylock(&lock));
  os_lock_unlock(&lock);
  CHECK(os_lock_trylock(&lock));
  os_lock_unlock(&lock);

  int local = 0, info[VM_REGION_BASIC_INFO_COUNT_64];
  vm_address_t a = (vm_address_t)&local;
  vm_size_t size = 0;
  mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
  mach_port_t object = 0;
  CHECK(region_64(mach_task_self(), &a, &size, VM_REGION_BASIC_INFO_64, info, &count, &object) == KERN_SUCCESS);
  CHECK(a <= (vm_address_t)&local && (vm_address_t)&local < a + size);
  CHECK((info[0] & (VM_PROT_READ | VM_PROT_WRITE)) == (VM_PROT_READ | VM_PROT_WRITE));

  return 0;
}
