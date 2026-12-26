//--- mach-timeout.c
/* A message that is not sent in time (MACH_SEND_TIMED_OUT) comes back to the sender like a received one: its rights
   and its memory belong to the message, and mach_msg_destroy releases these and no others. The output is that of
   macOS 27 (mach-timeout.expected). */
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>

static struct {
  mach_msg_header_t h;
  mach_msg_body_t b;
  mach_msg_port_descriptor_t d;
  mach_msg_ool_descriptor_t o;
  int value;
} m;

static mach_port_t full, reply, carried;

static void show(const char* what) {
  mach_port_t ports[] = {full, reply, carried};

  printf("  %s:", what);
  for (int i = 0; i < 3; i++) {
    mach_port_type_t t = 0;
    mach_port_urefs_t n = 0;
    mach_port_type(mach_task_self(), ports[i], &t);
    mach_port_get_refs(mach_task_self(), ports[i], MACH_PORT_RIGHT_SEND, &n);
    printf(" %#x with %u", t & 0x1f0000, n);
  }
  puts("");
}

static void send(const char* what, int remote, int local, int descriptors) {
  static char text[100] = "text";
  int r;

  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(remote, local) | (descriptors ? MACH_MSGH_BITS_COMPLEX : 0);
  m.h.msgh_size = descriptors ? sizeof m : sizeof m.h;
  m.h.msgh_remote_port = full;
  m.h.msgh_local_port = local ? reply : 0;
  m.h.msgh_id = 5;
  if (descriptors) {
    m.b.msgh_descriptor_count = 2;
    m.d.name = carried;
    m.d.disposition = MACH_MSG_TYPE_COPY_SEND;
    m.d.type = MACH_MSG_PORT_DESCRIPTOR;
    m.o.address = text;
    m.o.size = sizeof text;
    m.o.copy = MACH_MSG_VIRTUAL_COPY;
    m.o.type = MACH_MSG_OOL_DESCRIPTOR;
    m.value = 77;
  }
  r = mach_msg(&m.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, m.h.msgh_size, 0, 0, 0, 0);
  printf("%s: %#x, bits %#x, same size %d, same ports %d %d, id %d\n", what, r, m.h.msgh_bits,
         m.h.msgh_size == (descriptors ? sizeof m : sizeof m.h), m.h.msgh_remote_port == full,
         m.h.msgh_local_port == (local ? reply : 0), m.h.msgh_id);
  if (descriptors)
    printf("  port %d as %d, memory %s: \"%s\", %u bytes, deallocate %d, value %d\n", m.d.name == carried,
           m.d.disposition, m.o.address == text ? "of the sender" : "copied", (char*)m.o.address, (unsigned)m.o.size,
           m.o.deallocate, m.value);
  show("rights");
  if (r) {
    mach_msg_destroy(&m.h);
    show("destroyed");
  }
}

int main(void) {
  mach_port_limits_t limits = {1};
  mach_port_t* ports[] = {&full, &reply, &carried};

  for (int i = 0; i < 3; i++) {
    mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, ports[i]);
    if (i != 1)
      mach_port_insert_right(mach_task_self(), *ports[i], *ports[i], MACH_MSG_TYPE_MAKE_SEND);
  }
  mach_port_set_attributes(mach_task_self(), full, MACH_PORT_LIMITS_INFO, (void*)&limits, MACH_PORT_LIMITS_INFO_COUNT);
  send("sent", MACH_MSG_TYPE_COPY_SEND, 0, 0);
  send("reply port", MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND, 0);
  send("made right", MACH_MSG_TYPE_MAKE_SEND, 0, 0);
  send("reply once", MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE, 0);
  send("descriptors", MACH_MSG_TYPE_COPY_SEND, 0, 1);
  for (int i = 0; i < 100; i++) {
    m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    m.h.msgh_size = sizeof m.h;
    m.h.msgh_remote_port = full;
    if (mach_msg(&m.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof m.h, 0, 0, 0, 0) != MACH_SEND_TIMED_OUT)
      printf("turn %d\n", i);
    mach_msg_destroy(&m.h);
  }
  show("100 more");
  /* A message that was not sent at all holds no rights. */
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  mach_msg_destroy(&m.h);
  show("not sent");
  return 0;
}
//--- mach-timeout.expected
sent: 0, bits 0x13, same size 1, same ports 1 1, id 5
  rights: 0x30000 with 1 0x20000 with 0 0x30000 with 1
reply port: 0x10000004, bits 0x1111, same size 1, same ports 1 1, id 5
  rights: 0x30000 with 2 0x30000 with 1 0x30000 with 1
  destroyed: 0x30000 with 1 0x30000 with 1 0x30000 with 1
made right: 0x10000004, bits 0x11, same size 1, same ports 1 1, id 5
  rights: 0x30000 with 2 0x30000 with 1 0x30000 with 1
  destroyed: 0x30000 with 1 0x30000 with 1 0x30000 with 1
reply once: 0x10000004, bits 0x1211, same size 1, same ports 1 0, id 5
  rights: 0x30000 with 2 0x30000 with 1 0x30000 with 1
  destroyed: 0x30000 with 1 0x30000 with 1 0x30000 with 1
descriptors: 0x10000004, bits 0x80000011, same size 1, same ports 1 1, id 5
  port 1 as 17, memory copied: "text", 100 bytes, deallocate 1, value 77
  rights: 0x30000 with 2 0x30000 with 1 0x30000 with 2
  destroyed: 0x30000 with 1 0x30000 with 1 0x30000 with 1
  100 more: 0x30000 with 1 0x30000 with 1 0x30000 with 1
  not sent: 0x30000 with 1 0x30000 with 1 0x30000 with 1
