// A thread that ends while another one looks at its registers must not stay in the loader. Run with
// MACHO_RUN_TEST_THREAD_STATS=1: every process then prints how many ended threads it has kept when it ends.
// Each child starts one thread and looks at it until it has ended. Exits with 1 if a child fails.
#include <mach/mach.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

static atomic_int looked;

// The thread does not end before the other one has seen it: that one may run late.
static void* work(void* arg) {
  while (!atomic_load(&looked)) {
  }
  for (volatile long i = 0; i < 3000000; i++) {
  }
  return arg;
}

int main(void) {
  for (int n = 0; n < 20; n++) {
    const pid_t pid = fork();
    int status = 0;

    if (!pid) {
      pthread_t t;
      arm_thread_state64_t state;
      long looks = 0;

      if (pthread_create(&t, NULL, work, NULL)) {
        _exit(1);
      }
      const thread_t port = pthread_mach_thread_np(t);
      for (;;) {
        mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
        if (thread_get_state(port, ARM_THREAD_STATE64, (thread_state_t)&state, &count) != KERN_SUCCESS) {
          break;
        }
        looks++;
        atomic_store(&looked, 1);
      }
      pthread_join(t, NULL);
      _exit(looks ? 0 : 1);
    }
    if (pid < 0 || waitpid(pid, &status, 0) != pid || status) {
      printf("child %d: status %d\n", n, status);
      return 1;
    }
  }
  return 0;
}
