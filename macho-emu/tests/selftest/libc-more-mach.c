// The $V2 names of libdispatch, vm_copy, vm_map, the memory entry calls and mach_msg_server. The exit code is the
// number of the first check that fails.
#include <TargetConditionals.h>
#include <mach/mach.h>
#include <mach/mig_errors.h>
#include <mach/ndr.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

extern void* queue_create(const char*, void*, void*) __asm("_dispatch_queue_create_with_target$V2");
extern void assert_queue_not(void*) __asm("_dispatch_assert_queue_not$V2");
extern void assert_queue(void*) __asm("_dispatch_assert_queue$V2");
extern void queue_sync_f(void*, void*, void (*)(void*)) __asm("_dispatch_sync_f");

static int on_queue;
static void work(void* q) {
  assert_queue(q);
  on_queue = 1;
}

static int check_vm(void) {
  vm_address_t a = 0, b = 0, c = 0, d;
  mach_port_t entry = 0;
  memory_object_size_t size64 = 65536;
  vm_size_t size = 65536;

  CHECK(vm_allocate(mach_task_self(), &a, 65536, VM_FLAGS_ANYWHERE) == KERN_SUCCESS);
  CHECK(vm_allocate(mach_task_self(), &b, 65536, VM_FLAGS_ANYWHERE) == KERN_SUCCESS);
  memset((void*)a, 7, 65536);
  CHECK(vm_copy(mach_task_self(), a + 1, 100, b + 3) == KERN_SUCCESS);
  CHECK(((char*)b)[2] == 0 && ((char*)b)[3] == 7 && ((char*)b)[102] == 7 && ((char*)b)[103] == 0);
  CHECK(vm_copy(mach_task_self(), a, 0, b) == KERN_SUCCESS);
  CHECK(vm_copy(mach_task_self(), 0x10, 100, b) == KERN_INVALID_ADDRESS);
  CHECK(vm_copy(mach_task_self(), a, 100, 0x10) == KERN_INVALID_ADDRESS);
  CHECK(vm_protect(mach_task_self(), b, 65536, FALSE, VM_PROT_READ) == KERN_SUCCESS);
  CHECK(vm_copy(mach_task_self(), a, 100, b) == KERN_INVALID_ADDRESS);
  CHECK(vm_copy(12345, a, 100, b) == MACH_SEND_INVALID_DEST);

  CHECK(vm_map(mach_task_self(), &c, 100000, 0xfffff, VM_FLAGS_ANYWHERE, MACH_PORT_NULL, 0, FALSE, VM_PROT_DEFAULT,
               VM_PROT_ALL, VM_INHERIT_DEFAULT) == KERN_SUCCESS);
  CHECK(c && !(c & 0xfffff));
  memset((void*)c, 1, 100000);
  d = c;
  CHECK(vm_map(mach_task_self(), &d, 4096, 0, VM_FLAGS_FIXED, MACH_PORT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL,
               VM_INHERIT_DEFAULT) == KERN_NO_SPACE);
  CHECK(((char*)c)[0] == 1);
  CHECK(vm_deallocate(mach_task_self(), c, 100000) == KERN_SUCCESS);
  d = c;
  CHECK(vm_map(mach_task_self(), &d, 100000, 0, VM_FLAGS_FIXED, MACH_PORT_NULL, 0, FALSE, VM_PROT_DEFAULT,
               VM_PROT_ALL, VM_INHERIT_DEFAULT) == KERN_SUCCESS && d == c && ((char*)c)[0] == 0);
  d = 0;
  CHECK(vm_map(mach_task_self(), &d, 0, 0, VM_FLAGS_ANYWHERE, MACH_PORT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL,
               VM_INHERIT_DEFAULT) == KERN_INVALID_ARGUMENT);
  CHECK(vm_map(mach_task_self(), &d, 4096, 0, VM_FLAGS_ANYWHERE, 12345, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL,
               VM_INHERIT_DEFAULT) == MACH_SEND_INVALID_RIGHT);
  CHECK(vm_map(mach_task_self(), &d, 4096, 0, VM_FLAGS_ANYWHERE, MACH_PORT_NULL, 0, FALSE, 99, VM_PROT_ALL,
               VM_INHERIT_DEFAULT) == KERN_INVALID_ARGUMENT);
  CHECK(mach_make_memory_entry_64(mach_task_self(), &size64, a, VM_PROT_DEFAULT, &entry, MACH_PORT_NULL) ==
        KERN_NOT_SUPPORTED);
  CHECK(mach_make_memory_entry(mach_task_self(), &size, a, VM_PROT_DEFAULT, &entry, MACH_PORT_NULL) ==
        KERN_NOT_SUPPORTED);
  return 0;
}

#if !TARGET_OS_TV && !TARGET_OS_WATCH
extern mach_msg_return_t mach_msg_server_once(boolean_t (*)(mach_msg_header_t*, mach_msg_header_t*), mach_msg_size_t,
                                              mach_port_t, mach_msg_options_t);
extern mach_msg_return_t mach_msg_server(boolean_t (*)(mach_msg_header_t*, mach_msg_header_t*), mach_msg_size_t,
                                         mach_port_t, mach_msg_options_t);

static mach_port_t server;
static int served, result_code;
static mach_msg_return_t server_result;

static boolean_t demux(mach_msg_header_t* request, mach_msg_header_t* reply) {
  mig_reply_error_t* r = (mig_reply_error_t*)reply;

  served++;
  reply->msgh_bits = MACH_MSGH_BITS(MACH_MSGH_BITS_REMOTE(request->msgh_bits), 0);
  reply->msgh_remote_port = request->msgh_remote_port;
  reply->msgh_local_port = MACH_PORT_NULL;
  reply->msgh_size = sizeof *r;
  reply->msgh_id = request->msgh_id + 100;
  r->NDR = NDR_record;
  r->RetCode = result_code;
  return TRUE;
}

// TIMEOUT is long where a reply is expected: a loaded host takes its time.
static mach_msg_return_t call(int id, int want_reply, int* code) {
  mach_msg_timeout_t timeout = result_code == MIG_NO_REPLY ? 500 : 30000;
  union {
    mach_msg_header_t h;
    mig_reply_error_t r;
    char space[256];
  } m;
  mach_port_t reply = mig_get_reply_port();
  mach_msg_return_t kr;

  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, want_reply ? MACH_MSG_TYPE_MAKE_SEND_ONCE : 0);
  m.h.msgh_remote_port = server;
  m.h.msgh_local_port = want_reply ? reply : MACH_PORT_NULL;
  m.h.msgh_id = id;
  kr = mach_msg(&m.h, MACH_SEND_MSG | (want_reply ? MACH_RCV_MSG | MACH_RCV_TIMEOUT : 0), sizeof m.h,
                want_reply ? sizeof m : 0, want_reply ? reply : MACH_PORT_NULL, timeout, MACH_PORT_NULL);
  if (kr == MACH_MSG_SUCCESS && want_reply) {
    if (m.h.msgh_id != id + 100)
      return -1;
    *code = m.r.RetCode;
  }
  return kr;
}

static void* once(void* a) {
  server_result = mach_msg_server_once(demux, (mach_msg_size_t)(size_t)a, server, 0);
  return 0;
}

static void* forever(void* a) {
  (void)a;
  server_result = mach_msg_server(demux, 512, server, 0);
  return 0;
}

static int check_server(void) {
  pthread_t t;
  int code = 1;

  CHECK(mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &server) == KERN_SUCCESS);
  CHECK(mach_port_insert_right(mach_task_self(), server, server, MACH_MSG_TYPE_MAKE_SEND) == KERN_SUCCESS);
  pthread_create(&t, 0, once, (void*)512);
  CHECK(call(1, 1, &code) == MACH_MSG_SUCCESS && code == 0);
  pthread_join(t, 0);
  CHECK(server_result == MACH_MSG_SUCCESS && served == 1);
  result_code = MIG_NO_REPLY;
  pthread_create(&t, 0, once, (void*)512);
  CHECK(call(2, 1, &code) == MACH_RCV_TIMED_OUT);
  pthread_join(t, 0);
  CHECK(server_result == MACH_MSG_SUCCESS && served == 2);
  result_code = 7;
  pthread_create(&t, 0, once, (void*)512);
  CHECK(call(3, 1, &code) == MACH_MSG_SUCCESS && code == 7);
  pthread_join(t, 0);
  result_code = 0;
  CHECK(call(4, 0, &code) == MACH_MSG_SUCCESS);
  once((void*)512);
  CHECK(server_result == MACH_MSG_SUCCESS && served == 4);
  CHECK(mach_msg_server_once(demux, 512, 0x1234567, 0) != MACH_MSG_SUCCESS && served == 4);
  pthread_create(&t, 0, forever, 0);
  CHECK(call(5, 1, &code) == MACH_MSG_SUCCESS);
  CHECK(call(6, 1, &code) == MACH_MSG_SUCCESS && served == 6);
  CHECK(mach_port_mod_refs(mach_task_self(), server, MACH_PORT_RIGHT_RECEIVE, -1) == KERN_SUCCESS);
  pthread_join(t, 0);
  CHECK(server_result != MACH_MSG_SUCCESS);
  return 0;
}
#endif

int main(void) {
  void* queue = queue_create("test", 0, 0);
  int r;

  CHECK(queue != 0);
  assert_queue_not(queue);
  queue_sync_f(queue, queue, work);
  CHECK(on_queue);
  r = check_vm();
  if (r)
    return r;
#if !TARGET_OS_TV && !TARGET_OS_WATCH
  r = check_server();
  if (r)
    return r;
#endif
  return 0;
}
