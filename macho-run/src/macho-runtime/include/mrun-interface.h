/* The interface between the loader, the native helpers and the runtime: the messages on the socket of a helper,
 * the system calls of the runtime and the tables that the loader writes into it. Raise the number by hand with every
 * change after which an older part no longer works with a newer one. */
#ifndef MRUN_INTERFACE_H
#define MRUN_INTERFACE_H

#define MACHO_RUN_INTERFACE 4

/* The native helpers and the runtime hold a struct mrun_interface. The loader finds the one of a helper by the text,
 * in the first 4096 bytes of the file, and the one of a runtime by the symbol mrun_interface. */
#define MACHO_RUN_INTERFACE_TAG "macho-run interface"

/* The end of the main thread's stack (Machine::buildStack). */
#define MRUN_STACK_TOP 0x70000000

struct mrun_interface {
  char tag[sizeof MACHO_RUN_INTERFACE_TAG];
  unsigned int number; /* little endian */
};

#endif
