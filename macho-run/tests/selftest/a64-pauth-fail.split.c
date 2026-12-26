//--- a64-pauth-fail.c
/* A signature that is wrong must not pass on a CPU with pointer authentication. With FEAT_FPAC autia raises SIGILL, as
 * for an instruction that the CPU lacks, but the helper of --native must not emulate it then: the emulation accepts every
 * pointer. Without FEAT_FPAC autia returns another pointer, which faults when it is used. */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

static void on_sigill(int sig) {
  static const char ok[] = "ok\n";

  (void)sig;
  write(1, ok, sizeof ok - 1);
  _exit(0);
}

int main(void) {
  register uint64_t pointer __asm__("x0") = (uint64_t)&main;
  register uint64_t context __asm__("x1") = 1234;
  uint64_t signed_pointer, wrong, result;

  __asm__ volatile(".inst 0xdac10020" : "+r"(pointer) : "r"(context)); /* pacia x0, x1 */
  signed_pointer = pointer;
  if (signed_pointer == (uint64_t)&main) {
    puts("limit: the CPU does not sign pointers");
    return 0;
  }

  signal(SIGILL, on_sigill);
  wrong = signed_pointer ^ 1ull << 48;
  pointer = wrong;
  __asm__ volatile(".inst 0xdac11020" : "+r"(pointer) : "r"(context)); /* autia x0, x1 */
  result = pointer;
  if (result == wrong || result == (uint64_t)&main) {
    printf("autia accepted %#llx\n", (unsigned long long)wrong);
    return 1;
  }

  puts("ok");
  return 0;
}
//--- a64-pauth-fail.expected
ok
