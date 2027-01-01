// A fault in an IT block of Thumb code (armv7). The context of the handler has the IT state: the handler itself starts
// without it, a return to the instruction goes on in the block, and a handler that clears the state and moves the pc
// leaves the block. Other architectures have no IT blocks.
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#ifdef __arm__
// *OUT is 1 when only the instructions of the block whose condition holds have run. Returns *P.
extern int load_in_it_block(volatile int *p, int *out);
extern void left_block(void);
__asm__(".text\n.syntax unified\n.thumb\n"
        ".p2align 2\n.thumb_func _load_in_it_block\n.globl _load_in_it_block\n_load_in_it_block:\n"
        " movs r2, #0\n movs r3, #0\n cmp r0, r0\n"
        " itet eq\n ldreq r2, [r0]\n addne r3, #100\n addeq r3, #1\n"
        " str r3, [r1]\n mov r0, r2\n bx lr\n"
        // 7: none of these is skipped
        ".p2align 2\n.thumb_func _left_block\n.globl _left_block\n_left_block:\n"
        " mov.w r0, #1\n mov.w r1, #2\n mov.w r2, #4\n add r0, r1\n add r0, r2\n bx lr\n");

static int *page;
static int leave;

static void on_fault(int sig, siginfo_t *info, void *context) {
  ucontext_t *uc = context;

  if (leave) {
    uc->uc_mcontext->__ss.__pc = (uintptr_t)left_block & ~1u;
    uc->uc_mcontext->__ss.__cpsr &= ~0x0600fc00u;
  } else if (mprotect(page, 4096, PROT_READ | PROT_WRITE)) {
    _exit(2);
  }
}

int main(void) {
  struct sigaction sa = {0};
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  page = mmap(0, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (page == MAP_FAILED)
    return 2;

  int sum = 0;
  int value = load_in_it_block(page, &sum);

  if (value != 0 || sum != 1) {
    fprintf(stderr, "it-block-fault: after the return: value %d, sum %d\n", value, sum);
    return 1;
  }

  if (mprotect(page, 4096, PROT_NONE))
    return 2;

  leave = 1;
  value = load_in_it_block(page, &sum);

  if (value != 7) {
    fprintf(stderr, "it-block-fault: after leaving the block: %d\n", value);
    return 1;
  }

  puts("it-block-fault: ok");
  return 0;
}
#else
int main(void) {
  puts("it-block-fault: ok");
  return 0;
}
#endif
