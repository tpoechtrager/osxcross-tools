/* task_threads lists the calling thread in memory that vm_deallocate takes back; thread_suspend, thread_resume and
   thread_get_state fail (not supported). */
#include <mach/mach.h>
#include <stdio.h>

static int fails;

#define CHECK(cond)                                           \
  do {                                                        \
    if (!(cond)) {                                            \
      printf("mach-threads: line %d: %s\n", __LINE__, #cond); \
      fails++;                                                \
    }                                                         \
  } while (0)

int main(void) {
  thread_act_array_t list = 0;
  mach_msg_type_number_t n = 0, c = 0;
  mach_port_t self = mach_thread_self();
  unsigned state[64];
  int found = 0;

  CHECK(task_threads(mach_task_self(), &list, &n) == KERN_SUCCESS && n >= 1);
  for (mach_msg_type_number_t i = 0; i < n; i++)
    found |= list[i] == self;
  CHECK(found);
  CHECK(vm_deallocate(mach_task_self(), (vm_address_t)list, n * sizeof *list) == KERN_SUCCESS);
  CHECK(task_threads(MACH_PORT_NULL, &list, &n) != KERN_SUCCESS);
  CHECK(thread_suspend(MACH_PORT_NULL) != KERN_SUCCESS);
  CHECK(thread_resume(MACH_PORT_NULL) != KERN_SUCCESS);
  c = 64;
  CHECK(thread_get_state(MACH_PORT_NULL, 1, state, &c) != KERN_SUCCESS);
  if (fails)
    return 1;
  printf("mach-threads: ok\n");
  return 0;
}
