// xpc_connection_send_message_with_reply and xpc_connection_send_barrier without a service: the reply handler gets
// XPC_ERROR_CONNECTION_INVALID once per message, on the given queue or a global one, and the barrier runs once. Both
// run later, not in the call. Exit code 0 when all checks pass, else 1 (the line is on stderr).
// The runtime cannot make connections and takes any pointer. On a Mac, build with -DMAC: it then connects to a
// service that does not exist.
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef MAC
#include <xpc/xpc.h>
#define INVALID ((void*)XPC_ERROR_CONNECTION_INVALID)
typedef xpc_connection_t connection_t;
typedef xpc_object_t object_t;
#else
typedef void* connection_t;
typedef void* object_t;
extern char invalid __asm("__xpc_error_connection_invalid");
#define INVALID ((void*)&invalid)
void xpc_connection_send_barrier(connection_t, void (^)(void));
void xpc_connection_send_message_with_reply(connection_t, object_t, dispatch_queue_t, void (^)(object_t));
#endif

#define CHECK(c)                                                 \
  do {                                                           \
    if (!(c)) {                                                  \
      fprintf(stderr, "xpc-reply: line %d: %s\n", __LINE__, #c); \
      exit(1);                                                   \
    }                                                            \
  } while (0)

static dispatch_semaphore_t done;
static int replies, others, barriers;
static pthread_t self;

static int wait_one(void) {
  return !dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC));
}

// The handlers are blocks on the stack of this function: they have to be copied.
static __attribute__((noinline)) void send(connection_t c, object_t m, dispatch_queue_t q, int tag) {
  xpc_connection_send_message_with_reply(c, m, q, ^(object_t r) {
    const char* label = dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL);

    if (r == INVALID && tag == 42 && !pthread_equal(pthread_self(), self) && (!q || !strcmp(label, "reply")))
      __atomic_add_fetch(&replies, 1, __ATOMIC_SEQ_CST);
    else
      __atomic_add_fetch(&others, 1, __ATOMIC_SEQ_CST);
    dispatch_semaphore_signal(done);
  });
}

static __attribute__((noinline)) void barrier(connection_t c, int tag) {
  xpc_connection_send_barrier(c, ^{
    if (tag == 42 && !pthread_equal(pthread_self(), self))
      __atomic_add_fetch(&barriers, 1, __ATOMIC_SEQ_CST);
    dispatch_semaphore_signal(done);
  });
}

static __attribute__((noinline)) void clobber(void) {
  volatile char stack[4096];

  for (size_t i = 0; i < sizeof stack; i++)
    stack[i] = 0x55;
}

int main(void) {
  done = dispatch_semaphore_create(0);
  self = pthread_self();
  dispatch_queue_t q = dispatch_queue_create("reply", NULL);
#ifdef MAC
  connection_t c = xpc_connection_create("org.example.none", NULL);
  xpc_connection_set_event_handler(c, ^(object_t e) { (void)e; });
  xpc_connection_resume(c);
  object_t m = xpc_dictionary_create(NULL, NULL, 0);
#else
  static int connection, message;
  connection_t c = &connection;
  object_t m = &message;
#endif

  // The reply waits until its queue is free.
  dispatch_semaphore_t hold = dispatch_semaphore_create(0);
  dispatch_async(q, ^{ dispatch_semaphore_wait(hold, DISPATCH_TIME_FOREVER); });
  send(c, m, q, 42);
  clobber();
  CHECK(__atomic_load_n(&replies, __ATOMIC_SEQ_CST) == 0);
  dispatch_semaphore_signal(hold);
  CHECK(wait_one());

  send(c, m, NULL, 42);
  clobber();
  CHECK(wait_one());

  barrier(c, 42);
  clobber();
  CHECK(wait_one());

  usleep(200000); // nothing is called a second time
  CHECK(replies == 2 && others == 0 && barriers == 1);
  return 0;
}
