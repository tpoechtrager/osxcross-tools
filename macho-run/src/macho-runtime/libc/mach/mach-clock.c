/* The clock service of Mach: host_get_clock_service and clock_get_time. The two clocks are ports of the task (so that
   mach_port_deallocate works), SYSTEM_CLOCK the time since the start of the host (without sleep) and CALENDAR_CLOCK
   the time of day. */
#include <emu-fork.h>
#include <mach/clock.h>
#include <mach/clock_types.h>
#include <mach/mach.h>

extern int emu_clock_ns(int id, unsigned long long* ns);
extern void emu_lock(volatile int*);
extern void emu_unlock(volatile int*);

#define HOST_CLOCKS 2
static mach_port_t ports[HOST_CLOCKS];
static volatile int lock; /* ports */
EMU_FORK_LOCK(lock, EMU_RANK_OUTER);

/* Called in the child of fork (fork.c): the child does not have the ports of its parent. */
void emu_clock_after_fork(void) {
  ports[SYSTEM_CLOCK] = ports[CALENDAR_CLOCK] = 0;
}

kern_return_t host_get_clock_service(host_t host, clock_id_t id, clock_serv_t* clock) {
  (void)host;

  if (id != SYSTEM_CLOCK && id != CALENDAR_CLOCK)
    return KERN_INVALID_ARGUMENT;

  emu_lock(&lock);
  mach_port_t port = ports[id];
  kern_return_t kr = KERN_SUCCESS;

  if (port) {
    kr = mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_SEND, 1);
  } else {
    kr = mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port);
    if (!kr)
      kr = mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND);
    if (!kr)
      ports[id] = port;
  }

  emu_unlock(&lock);
  if (!kr)
    *clock = port;
  return kr;
}

kern_return_t clock_get_time(clock_serv_t clock, mach_timespec_t* time) {
  unsigned long long ns;
  int id;

  if (clock && clock == ports[SYSTEM_CLOCK])
    id = 8; /* CLOCK_UPTIME_RAW */
  else if (clock && clock == ports[CALENDAR_CLOCK])
    id = 0; /* CLOCK_REALTIME */
  else
    return KERN_INVALID_ARGUMENT;

  if (emu_clock_ns(id, &ns))
    return KERN_FAILURE;
  time->tv_sec = (unsigned int)(ns / 1000000000);
  time->tv_nsec = (clock_res_t)(ns % 1000000000);
  return KERN_SUCCESS;
}
