# libdispatch

libdispatch (Grand Central Dispatch) is part of the C library, as on macOS.  
It is the version of the Swift project, swift-corelibs-libdispatch, which also runs on Linux, from `swift-6.4.4-RELEASE`.  
The sources are in [dispatch/libdispatch](../../../src/macho-runtime/dispatch/libdispatch).

[Differences from macOS](../differences.md#libdispatch) lists what does not work.

## How it is built

The build uses the variant for generic Unix systems, although the headers are those of the SDK.  
The variant for macOS needs kernel functions for thread pools that the loader does not have.  
[mrun-platform.h](../../../src/macho-runtime/dispatch/mrun-platform.h) sets this up.  
It first includes the system headers and then removes the macros that identify an Apple platform.

Changes to the original sources are marked with `DISPATCH_MRUN` or `OS_OBJECT_MRUN_ISA`.  
Keep these marks when you add one, because they show what to carry over to a new version.  
Each changed file says so in a line below its license header, `Changed for macho-run`.  
Add that line when you change another file.

## Threads

libdispatch starts its own worker threads with `pthread_create`.  
If a worker waits for a semaphore, a group or `dispatch_sync` while there is more work, another one starts.  
There can be up to 255.

## Timers and sources

A manager thread waits for timers, descriptors and Mach ports.  
On macOS, it uses the kqueue of the kernel.  
Here, it uses [kevent-local.c](../../../src/macho-runtime/dispatch/kevent-local.c), which works inside the process.

The reason is the [virtual clock](../loader/threads.md#clocks) of green threads.  
It only jumps ahead when all threads wait in `mrun_fwait`, not while one waits in a system call of the host.  
`kevent-local.c` therefore waits with `mrun_fwait` and checks its descriptors every millisecond.

When `main` leaves with `pthread_exit`, the program ends with its last thread.  
The manager thread never ends, so it does not count while no timer or source is active.  
With an active timer or source the program goes on.  
See [Differences from macOS](../differences.md#libdispatch) for what macOS does.

## Debugging

libdispatch writes a message before it stops a program, such as `BUG IN CLIENT OF LIBDISPATCH`.  
Set `LIBDISPATCH_LOG=stderr` to see it:

```sh
./macho-run --env LIBDISPATCH_LOG=stderr ./program
```
