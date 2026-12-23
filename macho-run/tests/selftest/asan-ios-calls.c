/* Calls that the AddressSanitizer runtime of Xcode's clang (iOS) imports besides those of LLVM's: sandbox_check and
   SANDBOX_CHECK_NO_REPORT, _dyld_get_image_uuid, pthread_atfork (FORK=1: with a fork),
   os_unfair_lock_assert_owner, _os_log_simple. The program also passes on macOS 26 (linked with -lsandbox). */
#include <mach-o/dyld.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern const int SANDBOX_CHECK_NO_REPORT;
extern int sandbox_check(pid_t, const char*, int, ...);
extern bool _dyld_get_image_uuid(const struct mach_header*, unsigned char*);
extern void _os_log_simple(uint8_t, const char*, const char*);
void os_unfair_lock_assert_owner(const os_unfair_lock*); /* not in older SDKs */

static int fails, prepared, parent;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      printf("asan-ios-calls: line %d: %s\n", __LINE__, #cond);  \
      fails++;                                                   \
    }                                                            \
  } while (0)

static void on_prepare(void) {
  prepared++;
}

static void on_parent(void) {
  parent++;
}

static void on_child(void) {
  _exit(prepared == 1 ? 7 : 8);
}

int main(void) {
  const struct mach_header* mh = _dyld_get_image_header(0);
  unsigned char u[16], want[16];
  const char* lc;
  int found = 0;
  os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;

  CHECK(SANDBOX_CHECK_NO_REPORT == 0x40000000);
  CHECK(sandbox_check(getpid(), NULL, 0) == 0);

  if (mh) { /* none in a static 32-bit program of the emulator */
    lc = (const char*)mh + (mh->magic == 0xfeedfacf ? 32 : 28);
    for (uint32_t i = 0; i < mh->ncmds; i++, lc += ((const uint32_t*)lc)[1])
      if (((const uint32_t*)lc)[0] == 0x1b) {
        memcpy(want, lc + 8, 16);
        found = 1;
      }
    CHECK(found);
    CHECK(_dyld_get_image_uuid(mh, u) && memcmp(u, want, 16) == 0);
  }
  CHECK(!_dyld_get_image_uuid((const struct mach_header*)(uintptr_t)main, u));

  os_unfair_lock_lock(&lock);
  os_unfair_lock_assert_owner(&lock);
  os_unfair_lock_unlock(&lock);
  _os_log_simple(0, "asan-ios-calls", "dropped");

  CHECK(pthread_atfork(on_prepare, on_parent, on_child) == 0);
  if (getenv("FORK")) {
    int st = 0;
    pid_t p = fork();

    CHECK(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 7);
    CHECK(prepared == 1 && parent == 1);
  }

  if (fails)
    return 1;
  printf("asan-ios-calls: ok\n");
  return 0;
}
