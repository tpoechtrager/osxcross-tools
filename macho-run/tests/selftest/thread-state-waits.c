// thread_get_state and thread_set_state on a thread that waits in a call. Expected as on macOS 27 (arm64):
// - registers set while the call waits take effect, except the result register, which the call writes when it ends,
// - the carry flag that they set stays after a call that succeeds (the call does not write it then),
// - registers set after the call has ended replace all, also the result,
// - a new pc set while the call waits does not end the call: the thread goes on there when the call has ended, with
//   the result in the result register,
// - registers set while a thread takes signals take effect, also around the return of a handler,
// - a call that waits again after its first wait has ended still writes its result.
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/ioctl.h>
#include <unistd.h>

extern int __ulock_wait(uint32_t op, void *addr, uint64_t value, uint32_t us);

#if defined(__x86_64__)
typedef x86_thread_state64_t state_t;
#define FLAVOR x86_THREAD_STATE64
#define COUNT x86_THREAD_STATE64_COUNT
#define RESULT(s) (s).__rax
#define KEPT(s) (s).__r12
#define SET_CARRY(s) ((s).__rflags |= 1)
#define SET_PC(s, f) (s).__rip = (uintptr_t)(f)
__asm__(".text\n"
        ".p2align 4\n.globl _stub\n_stub:\n setc %dl\n movzbl %dl, %edx\n movq %rax, %rdi\n movq %r12, %rsi\n"
        " andq $-16, %rsp\n callq _stub_c\n");
#elif defined(__i386__)
typedef x86_thread_state32_t state_t;
#define FLAVOR x86_THREAD_STATE32
#define COUNT x86_THREAD_STATE32_COUNT
#define RESULT(s) (s).__eax
#define KEPT(s) (s).__esi
#define SET_CARRY(s) ((s).__eflags |= 1)
#define SET_PC(s, f) (s).__eip = (uintptr_t)(f)
__asm__(".text\n"
        ".p2align 4\n.globl _stub\n_stub:\n setc %cl\n movzbl %cl, %ecx\n andl $-16, %esp\n subl $4, %esp\n"
        " pushl %ecx\n pushl %esi\n pushl %eax\n calll _stub_c\n");
#elif defined(__aarch64__)
typedef arm_thread_state64_t state_t;
#define FLAVOR ARM_THREAD_STATE64
#define COUNT ARM_THREAD_STATE64_COUNT
#define RESULT(s) (s).__x[0]
#define KEPT(s) (s).__x[19]
#define SET_CARRY(s) ((s).__cpsr |= 1u << 29)
#ifdef arm_thread_state64_set_pc_fptr
#define SET_PC(s, f) arm_thread_state64_set_pc_fptr(s, f)
#else
#define SET_PC(s, f) (s).__pc = (uintptr_t)(f)
#endif
__asm__(".text\n.p2align 2\n"
        ".globl _stub\n_stub:\n cset x2, cs\n mov x1, x19\n b _stub_c\n");
#else
typedef arm_thread_state_t state_t;
#define FLAVOR ARM_THREAD_STATE
#define COUNT ARM_THREAD_STATE_COUNT
#define RESULT(s) (s).__r[0]
#define KEPT(s) (s).__r[4]
#define SET_CARRY(s) ((s).__cpsr |= 1u << 29)
#define SET_PC(s, f) \
  ((s).__pc = (uintptr_t)(f) & ~1u, (s).__cpsr = ((s).__cpsr & ~0x0600fc20u) | (((uintptr_t)(f) & 1) << 5))
#ifdef __thumb__
__asm__(".text\n.syntax unified\n.thumb\n.p2align 2\n.thumb_func _stub\n.globl _stub\n_stub:\n ite cs\n movcs r2, #1\n movcc r2, #0\n mov r1, r4\n"
        " b.w _stub_c\n");
#else
__asm__(".text\n.syntax unified\n.arm\n.p2align 2\n.globl _stub\n_stub:\n mov r2, #0\n movcs r2, #1\n mov r1, r4\n b _stub_c\n");
#endif
#endif

extern void stub(void);

static int fails;
#define CHECK(cond)                                                                  \
  do {                                                                               \
    if (!(cond)) {                                                                   \
      fprintf(stderr, "thread-state-waits: line %d: %s (%s, case %d)\n", __LINE__, #cond, timed ? "wait" : "read", \
              scenario);                                                             \
      fails++;                                                                       \
    }                                                                                \
  } while (0)

static int fds[2], timed, scenario, kq;
static volatile int entering;
static uint32_t word = 1;
static char byte;
static long value;
static volatile int done, stubbed;
static uintptr_t stub_result, stub_kept, stub_carry;

static long call(void) {
  struct kevent event;
  if (scenario == 6) // for a byte in the pipe
    return kevent(kq, 0, 0, &event, 1, 0);
  if (timed) // UL_COMPARE_AND_WAIT with ULF_NO_ERRNO: the result is -errno
    return __ulock_wait(1 | 0x01000000, &word, 1, 2000000);
  return read(fds[0], &byte, 1);
}

static void *waiter(void *arg) {
  entering = 1;
  value = call();
  done = 1;
  return arg;
}

__attribute__((used)) void stub_c(uintptr_t result, uintptr_t kept_reg, uintptr_t carry) {
  stub_result = result;
  stub_kept = kept_reg;
  stub_carry = carry;
  stubbed = 1;
  pthread_exit(0);
}

static volatile int handled;
static void handler(int sig) {
  (void)sig;
  handled = 1;
}

// Takes signals one after another, so that a suspension finds it in the handler, its return or the call that sent it.
// It yields now and then: with the green threads of macho-run, signals alone may not let another thread run.
static void *raiser(void *arg) {
  for (int i = 0; !stubbed && !done; i++) {
    raise(SIGUSR1);
    if (i % 16 == 15)
      sched_yield();
  }
  return arg;
}

static state_t get(thread_act_t t) {
  state_t s;
  mach_msg_type_number_t n = COUNT;
  CHECK(thread_get_state(t, FLAVOR, (thread_state_t)&s, &n) == KERN_SUCCESS);
  return s;
}

static void set(thread_act_t t, state_t *s) {
  CHECK(thread_set_state(t, FLAVOR, (thread_state_t)s, COUNT) == KERN_SUCCESS);
}

// Ends the call of the waiter: the byte arrives and the call takes it, or the time passes.
static void finish(void) {
  if (timed)
    usleep(2300000);
  else {
    CHECK(write(fds[1], "x", 1) == 1);
    // case 6 waits in kevent, which leaves the byte: its waiter is done then
    int left = 1;
    for (int i = 0; i < 5000 && left; i++) {
      if (scenario == 6)
        left = !done;
      else if (ioctl(fds[0], FIONREAD, &left))
        break;
      usleep(1000);
    }
    CHECK(!left);
    usleep(20000); // for the answer
  }
}

static void run(int wait_call, int which) {
  timed = wait_call, scenario = which;
  done = stubbed = 0, value = 0, byte = 0;
  CHECK(pipe(fds) == 0);
  int other[2] = {-1, -1};
  struct kevent change;
  if (which == 6) {
    kq = kqueue();
    EV_SET(&change, fds[0], EVFILT_READ, EV_ADD, 0, 0, 0);
    CHECK(kevent(kq, &change, 1, 0, 0, 0) == 0 && pipe(other) == 0);
  }
  pthread_t t;
  entering = 0;
  CHECK(pthread_create(&t, 0, waiter, 0) == 0);
  while (!entering)
    usleep(1000);
  usleep(100000); // nothing shows that the thread waits in the call
  thread_act_t m = pthread_mach_thread_np(t);
  CHECK(thread_suspend(m) == KERN_SUCCESS);
  state_t s = get(m);

  if (which == 1) { // set while the call waits
    set(m, &s);
    CHECK(thread_resume(m) == KERN_SUCCESS);
    finish();
  } else if (which == 2) { // the state from before the end, set after it
    const uintptr_t before = (uintptr_t)RESULT(s);
    finish();
    set(m, &s);
    CHECK(thread_resume(m) == KERN_SUCCESS);
    CHECK(pthread_join(t, 0) == 0);
    CHECK(done && (uintptr_t)value == before && byte == 'x');
    goto end;
  } else if (which == 3) { // the result register set after the end
    CHECK(thread_resume(m) == KERN_SUCCESS);
    CHECK(thread_suspend(m) == KERN_SUCCESS);
    finish();
    s = get(m);
    RESULT(s) = 0x1234;
    set(m, &s);
    state_t again = get(m);
    CHECK(RESULT(again) == 0x1234);
    CHECK(thread_resume(m) == KERN_SUCCESS);
  } else if (which == 6) { // the first wait ends, but not the call
    EV_SET(&change, other[0], EVFILT_READ, EV_ADD, 0, 0, 0);
    CHECK(kevent(kq, &change, 1, 0, 0, 0) == 0);
    usleep(200000);
    set(m, &s);
    CHECK(thread_resume(m) == KERN_SUCCESS);
    usleep(200000);
    CHECK(!done);
    finish();
  } else { // a new pc while the call waits
    RESULT(s) = 0x5555;
    KEPT(s) = 0x2222;
    SET_PC(s, stub);
    SET_CARRY(s);
    set(m, &s);
    CHECK(thread_resume(m) == KERN_SUCCESS);
    usleep(100000);
    CHECK(!stubbed);
    finish();
  }

  CHECK(pthread_join(t, 0) == 0);

  if (which == 1) {
    CHECK(done);
    if (timed)
      CHECK(value == -ETIMEDOUT);
    else
      CHECK(value == 1 && byte == 'x');
  } else if (which == 6) {
    CHECK(done && value == 1);
    close(kq);
    close(other[0]);
    close(other[1]);
  } else if (which == 3)
    CHECK(done && value == 0x1234 && byte == 'x');
  else {
    CHECK(stubbed && stub_kept == 0x2222 && stub_carry);
    if (!timed)
      CHECK(stub_result == 1);
  }
end:
  close(fds[0]);
  close(fds[1]);
}

// A new pc and a register, set while the thread takes a signal: they take effect, also where a handler returns to a
// context from before.
static void handler_return(void) {
  timed = 0, scenario = 5;
  signal(SIGUSR1, handler);

  for (int round = 0; round < 20; round++) {
    done = stubbed = handled = 0;
    pthread_t t;
    CHECK(pthread_create(&t, 0, raiser, 0) == 0);

    while (!handled)
      usleep(100);

    usleep(round * 37 % 500);
    thread_act_t m = pthread_mach_thread_np(t);
    CHECK(thread_suspend(m) == KERN_SUCCESS);
    state_t s = get(m);
    KEPT(s) = 0x2222;
    SET_PC(s, stub);
    set(m, &s);
    CHECK(thread_resume(m) == KERN_SUCCESS);

    for (int i = 0; i < 5000 && !stubbed; i++)
      usleep(1000);

    done = 1; // ends a raiser that has not got the new pc
    CHECK(pthread_join(t, 0) == 0);
    CHECK(stubbed && stub_kept == 0x2222);

    if (fails)
      return;
  }
}

static void late(int sig) {
  static const char text[] = "thread-state-waits: a call does not end\n";
  (void)sig;
  (void)write(2, text, sizeof text - 1);
  _exit(1);
}

int main(void) {
  signal(SIGALRM, late);
  alarm(50);
  for (int which = 1; which <= 4; which++)
    run(0, which);
  run(1, 1);
  run(1, 4);
  run(0, 6);
  handler_return();
  if (fails)
    return 1;
  puts("thread-state-waits: ok");
  return 0;
}
