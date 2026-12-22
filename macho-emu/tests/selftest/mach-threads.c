// task_threads, thread_suspend, thread_resume and thread_get_state, as LeakSanitizer stops the world with them. The
// cases that are harder to get right are in thread-suspend.c. Measured on macOS 26: thread_resume of a thread that is not
// suspended is KERN_FAILURE, a port that is no thread KERN_INVALID_ARGUMENT, a flavor that does not exist
// KERN_INVALID_ARGUMENT.
#include <mach/mach.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

static int fails;

#define CHECK(cond)                                           \
  do {                                                        \
    if (!(cond)) {                                            \
      printf("mach-threads: line %d: %s\n", __LINE__, #cond); \
      fails++;                                                \
    }                                                         \
  } while (0)

static volatile unsigned long counter;
static volatile int stop;

static void* worker(void* a) {
  (void)a;
  while (!stop)
    counter++;
  return 0;
}

#if defined(__x86_64__)
#define FLAVOR x86_THREAD_STATE64
#define SP_WORD 7
#elif defined(__aarch64__)
#define FLAVOR ARM_THREAD_STATE64
#define SP_WORD 31
#endif

int main(void) {
  thread_act_array_t list = 0;
  mach_msg_type_number_t n = 0, c = 0;
  mach_port_t self = mach_thread_self();
  unsigned long state[64];
  int found = 0;
  pthread_t t;

  CHECK(task_threads(mach_task_self(), &list, &n) == KERN_SUCCESS && n >= 1);
  for (mach_msg_type_number_t i = 0; i < n; i++)
    found |= list[i] == self;
  CHECK(found);
  CHECK(vm_deallocate(mach_task_self(), (vm_address_t)list, n * sizeof *list) == KERN_SUCCESS);
  CHECK(task_threads(MACH_PORT_NULL, &list, &n) != KERN_SUCCESS);
  CHECK(thread_suspend(MACH_PORT_NULL) != KERN_SUCCESS);
  CHECK(thread_resume(MACH_PORT_NULL) != KERN_SUCCESS);
  c = 64;
  CHECK(thread_get_state(MACH_PORT_NULL, 1, (thread_state_t)state, &c) != KERN_SUCCESS);

  pthread_create(&t, 0, worker, 0);
  while (!counter)
    usleep(1000);

  mach_port_t wp = pthread_mach_thread_np(t);

  CHECK(task_threads(mach_task_self(), &list, &n) == KERN_SUCCESS && n == 2);

#ifdef THREAD_IDENTIFIER_INFO
  thread_identifier_info_data_t info;
  uint64_t tid = 0;

  c = THREAD_IDENTIFIER_INFO_COUNT;
  CHECK(thread_info(wp, THREAD_IDENTIFIER_INFO, (thread_info_t)&info, &c) == KERN_SUCCESS);
  CHECK(pthread_threadid_np(t, &tid) == 0 && tid == info.thread_id);
  c = THREAD_IDENTIFIER_INFO_COUNT;
  CHECK(thread_info(MACH_PORT_NULL, THREAD_IDENTIFIER_INFO, (thread_info_t)&info, &c) != KERN_SUCCESS);
#endif

  CHECK(thread_resume(wp) == KERN_FAILURE);

  CHECK(thread_suspend(wp) == KERN_SUCCESS);
  usleep(20000); // a running worker would count meanwhile
  unsigned long c1 = counter;

  usleep(20000);
  CHECK(counter == c1);

#ifdef FLAVOR
  c = 68;
  CHECK(thread_get_state(wp, FLAVOR, (thread_state_t)state, &c) == KERN_SUCCESS);

  void* top = pthread_get_stackaddr_np(t);
  size_t size = pthread_get_stacksize_np(t);

  CHECK(state[SP_WORD] < (unsigned long)top && state[SP_WORD] >= (unsigned long)top - size);
  c = 68;
  CHECK(thread_get_state(wp, 99, (thread_state_t)state, &c) == KERN_INVALID_ARGUMENT);
#endif

  CHECK(thread_resume(wp) == KERN_SUCCESS);
  CHECK(thread_resume(wp) == KERN_FAILURE);

  int moved = 0;

  for (int i = 0; i < 200 && !moved; i++) {
    usleep(5000);
    moved = counter != c1;
  }

  CHECK(moved);
  stop = 1;
  pthread_join(t, 0);
  if (fails)
    return 1;
  printf("mach-threads: ok\n");
  return 0;
}
