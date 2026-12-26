# Mach messages

On macOS, the kernel manages Mach ports and messages. Here, the C library does it.  
The code is in [mach-ipc.c](../../../src/macho-runtime/libc/mach/mach-ipc.c).

It supports ports, port sets and rights, messages that contain rights or memory, notifications, timer ports  
and names registered with the bootstrap server.  
[Differences from macOS](../differences.md#mach-messages) lists the limits.

## Within a process

A table maps the port names of the process to its rights, and each port has a queue of messages.  
One lock protects all of it.  
A thread that waits for a message sleeps in `mrun_fwait_sig`, so signals can interrupt it.

libdispatch and the run loop of CoreFoundation use the same queues.

## Between processes

Processes can exchange messages if they were started by the same `macho-run`, directly or through other programs.  
They find each other through the directory `$TMPDIR/macho-run-mach-<pid>`.  
`<pid>` is the process ID of the first `macho-run`. The directory contains the following:

- a socket for each process, which receives its messages
- a file for each name registered with the bootstrap server

If the path is too long for a socket, the directory is in `/tmp`.  
It is created when a process needs it, and the first `macho-run` removes it at the end.  
The path is passed on in the environment variable `MACHO_RUN_MACH_SESSION`.

The socket identifies a port by the process that created it and a number.  
If a process sends the receive right for a port to another one, this identity does not change.  
Messages still arrive at the old process, which forwards them.

A process that has ended no longer has a socket. Others notice this when they send to it.  
While a thread waits for a message, it also checks every 50 ms if a port has a dead-name request.
