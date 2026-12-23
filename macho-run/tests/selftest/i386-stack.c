/* The i386 ABI of Darwin: the stack is 16 byte aligned at every call, in main and in the start function of a
   thread, which gets its argument on the stack (cdecl). Clang relies on it for SSE spills (movaps) and does not
   realign the stack; Unicorn does not fault on a movaps at an unaligned address, so the test reads the frame
   pointer: ebp + 8 is the stack pointer of the call. Exit status 0 when everything works, 1 to 6 for the check
   that failed. */
#include <pthread.h>
#include <stdint.h>
#include <string.h>

__attribute__((noinline)) static int aligned_local(void)
{
  return (((uintptr_t) __builtin_frame_address(0) + 8) & 15) == 0;
}

static void *thread_main(void *arg)
{
  if (!aligned_local())
    return (void *) 2;
  return (void *) ((uintptr_t) arg + 1);
}

int main(int argc, char **argv, char **envp)
{
  pthread_t t;
  void *r;

  if (!aligned_local())
    return 1;
  if (argc != 2 || strcmp(argv[1], "arg1") || argv[2] || envp[0])
    return 3;
  if (pthread_create(&t, 0, thread_main, (void *) 41))
    return 4;
  if (pthread_join(t, &r))
    return 5;
  return r == (void *) 42 ? 0 : 6;
}
