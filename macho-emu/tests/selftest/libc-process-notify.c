// The notifications of <notify.h> within one process. The exit code is the number of the first check that fails.
#include <arpa/inet.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <notify.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Not declared by all SDKs.
extern uint32_t any_suspend(int) __asm("_notify_suspend");
extern uint32_t any_resume(int) __asm("_notify_resume");
extern bool any_valid(int) __asm("_notify_is_valid_token");
extern kern_return_t any_mach_msg(mach_msg_header_t*, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t,
                                  mach_port_name_t, mach_msg_timeout_t, mach_port_name_t) __asm("_mach_msg");

#ifndef NOTIFY_STATUS_NULL_INPUT // old SDKs
#define NOTIFY_STATUS_NULL_INPUT 10
#endif

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

static volatile int signals;
static void handler(int s) { (void)s; signals++; }

static int readable(int fd) {
  struct pollfd p = {fd, POLLIN, 0};
  return poll(&p, 1, 0) == 1;
}

static int message(mach_port_t port) {
  struct {
    mach_msg_header_t header;
    char trailer[64];
  } m;

  return any_mach_msg(&m.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof m, port, 100, 0) ? -1 : m.header.msgh_id;
}

int main(void) {
  int a, b, check = 9;
  uint64_t state = 9;

  CHECK(notify_register_check("org.example.a", &a) == NOTIFY_STATUS_OK);
  CHECK(notify_register_check("org.example.a", &b) == NOTIFY_STATUS_OK && a != b);
  CHECK(notify_check(a, &check) == 0 && check == 1); // the first time
  CHECK(notify_check(a, &check) == 0 && check == 0);
  CHECK(notify_post("org.example.a") == 0 && notify_post("org.example.a") == 0 && notify_post("org.example.none") == 0);
  CHECK(notify_check(a, &check) == 0 && check == 1);
  CHECK(notify_check(a, &check) == 0 && check == 0);
  CHECK(notify_get_state(a, &state) == 0 && state == 0);
  CHECK(notify_set_state(a, 0x123456789abULL) == 0 && notify_get_state(b, &state) == 0 && state == 0x123456789abULL);
  CHECK(any_valid(a) && !any_valid(-1) && !any_valid(1000));
  CHECK(notify_cancel(a) == 0 && notify_cancel(a) == NOTIFY_STATUS_INVALID_TOKEN && !any_valid(a));
  CHECK(notify_check(a, &check) == NOTIFY_STATUS_INVALID_TOKEN);
  CHECK(notify_get_state(b, &state) == 0 && state == 0x123456789abULL);
  CHECK(notify_cancel(b) == 0 && notify_register_check("org.example.a", &a) == 0);
  CHECK(notify_get_state(a, &state) == 0 && state == 0);
  CHECK(notify_post(0) == NOTIFY_STATUS_NULL_INPUT && notify_register_check("", &a) == NOTIFY_STATUS_INVALID_NAME);

  // By signal, with suspend and resume.
  signal(SIGUSR2, handler);
  CHECK(notify_register_signal("org.example.s", SIGUSR2, &a) == 0);
  CHECK(notify_register_signal("org.example.s", 0, &b) == NOTIFY_STATUS_INVALID_SIGNAL);
  CHECK(notify_post("org.example.s") == 0);
  usleep(10000);
  CHECK(signals == 1);
  CHECK(any_suspend(a) == 0 && any_suspend(a) == 0);
  notify_post("org.example.s");
  notify_post("org.example.s");
  CHECK(any_resume(a) == 0 && signals == 1);
  CHECK(any_resume(a) == 0);
  usleep(10000);
  CHECK(signals == 2);
  CHECK(notify_cancel(a) == 0 && notify_post("org.example.s") == 0 && signals == 2);

  // By file descriptor, one shared by two tokens.
  int fd = -1, same, bad = 1000;
  uint32_t value;
  CHECK(notify_register_file_descriptor("org.example.f", &fd, 0, &a) == 0 && fd >= 0 && !readable(fd));
  same = fd;
  CHECK(notify_register_file_descriptor("org.example.g", &same, NOTIFY_REUSE, &b) == 0 && same == fd);
  CHECK(notify_register_file_descriptor("org.example.g", &bad, NOTIFY_REUSE, &check) == NOTIFY_STATUS_INVALID_FILE);
  notify_post("org.example.g");
  notify_post("org.example.f");
  CHECK(read(fd, &value, 4) == 4 && (int)ntohl(value) == b);
  CHECK(read(fd, &value, 4) == 4 && (int)ntohl(value) == a && !readable(fd));
  CHECK(notify_cancel(a) == 0 && fcntl(fd, F_GETFD) >= 0);
  CHECK(notify_cancel(b) == 0 && fcntl(fd, F_GETFD) < 0);

  // By Mach message.
  mach_port_t port = 0;
  CHECK(notify_register_mach_port("org.example.m", &port, 0, &a) == 0 && port);
  CHECK(message(port) == -1);
  notify_post("org.example.m");
  CHECK(message(port) == a);
  CHECK(notify_cancel(a) == 0);

  // By a block on a queue.
  dispatch_queue_t q = dispatch_queue_create("org.example.q", 0);
  dispatch_semaphore_t got = dispatch_semaphore_create(0);
  __block int seen = -1, calls = 0;
  CHECK(notify_register_dispatch("org.example.d", &a, q, ^(int token) {
    seen = token;
    calls++;
    dispatch_semaphore_signal(got);
  }) == 0);
  CHECK(notify_post("org.example.d") == 0);
  CHECK(dispatch_semaphore_wait(got, dispatch_time(DISPATCH_TIME_NOW, 10000000000LL)) == 0 && seen == a);
  CHECK(notify_cancel(a) == 0 && notify_post("org.example.d") == 0);
  dispatch_sync(q, ^{});
  CHECK(calls == 1);
  dispatch_release(q);
  return 0;
}
