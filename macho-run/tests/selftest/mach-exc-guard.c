/* task_get_exc_guard_behavior and task_set_exc_guard_behavior (AddressSanitizer turns the guard exceptions off with the
   second at startup). The expected output is that of macOS 26: the value starts at 0 and keeps what was set, another
   task is MACH_SEND_INVALID_DEST. Declared here: older SDKs lack them. */
#include <mach/mach.h>
#include <stdio.h>

kern_return_t task_get_exc_guard_behavior(mach_port_t task, uint32_t* behavior);
kern_return_t task_set_exc_guard_behavior(mach_port_t task, uint32_t behavior);

int main(void) {
  uint32_t b = 12345;

  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set %d\n", task_set_exc_guard_behavior(mach_task_self(), 0x3c));
  b = 12345;
  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set %d\n", task_set_exc_guard_behavior(mach_task_self(), 0));
  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set other task %d\n", task_set_exc_guard_behavior(12345, 0));
  printf("get other task %d\n", task_get_exc_guard_behavior(12345, &b));
  return 0;
}
