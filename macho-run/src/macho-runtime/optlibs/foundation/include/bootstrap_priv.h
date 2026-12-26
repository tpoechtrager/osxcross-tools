// launchd's bootstrap calls with their private forms. The runtime has no launchd: foundation/compat.c.
#ifndef MRUN_BOOTSTRAP_PRIV_H
#define MRUN_BOOTSTRAP_PRIV_H
#include <servers/bootstrap.h>
#include <sys/types.h>
#define BOOTSTRAP_PER_PID_SERVICE 1
#define BOOTSTRAP_PRIVILEGED_SERVER 2
kern_return_t bootstrap_register2(mach_port_t bp, const char* name, mach_port_t port, uint64_t flags);
kern_return_t bootstrap_look_up2(mach_port_t bp, const char* name, mach_port_t* port, pid_t pid, uint64_t flags);
#endif
