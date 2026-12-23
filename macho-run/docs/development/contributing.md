# Working on the emulator

For a missing C function, start in [src/macho-runtime/](../../src/macho-runtime/).  
After rebuilding the runtime, relink static tests to pick up the change.  
Dynamically linked tests load the new `libsystem` on the next run.

For a missing system call, check [the guest ABI](../../src/loader/syscalls/abi.h) and
[the dispatcher](../../src/loader/syscalls/syscalls.cpp).  
The matching assembly stubs live in [src/macho-runtime/syscalls/](../../src/macho-runtime/syscalls/).

For a loader error, start with [Mach-O parsing](../../src/loader/macho/macho.cpp),
[dylib lookup](../../src/loader/macho/loader.cpp) or [symbol binding](../../src/loader/macho/binding.cpp).  
[Machine::run](../../src/loader/core/machine.cpp) shows how the pieces fit together.  
See the [loader design notes](loader.md) for the execution loop and CPU backends.
