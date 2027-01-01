# System calls

This page describes how a system call gets from the program to Linux and back, and how to add a new one.

- [Two kinds of numbers](#two-kinds-of-numbers)
- [How a call is handled](#how-a-call-is-handled)
- [Source files](#source-files)
- [Results and errors](#results-and-errors)
- [Calls that block or take long](#calls-that-block-or-take-long)
- [Adding a system call](#adding-a-system-call)

## Two kinds of numbers

Programs normally call the C library, not the kernel.  
Because `macho-run` brings its own C library, the two can agree on their own system calls.

- **Darwin's numbers** are used for basic calls such as `read`, `write` and `mmap`.  
  Old statically linked programs contain them too.
- **Private numbers** from 0x1000 on are used for everything else.

Both are listed in [call-numbers.h](../../../src/loader/guest/call-numbers.h). A program that makes an unknown call ends with status 120.

## How a call is handled

1. The C library calls a stub, for example `mrun_renamex`.  
   The stubs are in [src/macho-runtime/syscalls](../../../src/macho-runtime/syscalls), one file for each architecture.
2. The stub puts the number into the register that Darwin uses (`x16`, `r12` or `rax`)  
   and executes `svc`, `syscall` or `int $0x80`.
3. In native mode, the seccomp filter turns this into a signal,  
   and the native helper sends the registers to the loader.  
   Under Unicorn, a hook calls the loader.
4. `Syscalls::dispatch` in [syscalls.cpp](../../../src/loader/syscalls/syscalls.cpp) receives the call.  
   `serveCall` there selects the function that does the work, and `machine.setRet` sets the result.
5. If a signal is waiting, its handler runs. The program then continues.

The code in the loader is the same for all architectures.  
It names registers by their role, such as `Reg::ARG0` for the first argument.

## Source files

Most calls that belong together share one number, and the first argument selects the operation.

| File | Content |
|---|---|
| `files/descriptors.cpp` | the table of the program's descriptors |
| `files/descriptor-calls.cpp` | `close`, `read`, `write`, `lseek`, `dup2`, `pipe` |
| `files/open-calls.cpp` | `open` |
| `files/file-at.cpp`, `files/fcntl.cpp`, `files/file-system.cpp` | the calls with a directory descriptor, `fcntl`, `flock`, `fsync`, `statfs` |
| `files/file-info.cpp`, `files/file-operations.cpp`, `files/directories.cpp`, `files/rename.cpp`, `files/host-stat.cpp` | other calls on files and directories, `stat` |
| `files/extended-attributes.cpp` | extended attributes |
| `memory/` | mappings |
| `process/` | starting programs, `fork`, `waitpid`, process ids and limits |
| `../signals/signal-calls.cpp`, `../signals/timers.cpp` | signals and timers |
| `network/` | sockets, `poll`, `select`, name lookups, network interfaces |
| `events/` | `kqueue` and `kevent` |
| `ipc/` | System V IPC, POSIX semaphores |
| `system/terminals.cpp`, `../support/terminal-settings.cpp` | terminals and pseudo terminals |
| `system/clock.cpp`, `system/system-info.cpp`, `system/cpu-info.cpp`, `system/memory-info.cpp`, `system/system-version.cpp`, `system/proc-files.cpp` | time, `sysctl`, OS version |
| `system/host-math.cpp` | math functions and `gmtime` of the host |
| `system/dyld.cpp`, `system/mach-session.cpp` | `dlopen`, Mach messages between processes |
| `extras.cpp` | chooses the function for an operation of `EXTRAS` |
| `trace.cpp`, `trace-arguments.cpp` | the output of `--trace` |

## Results and errors

The program expects Darwin's error numbers, structures and flags, and Linux uses different ones.  
Never pass a value from the host to the program without translating it.

`fileError`, `processError` and `socketError` translate `errno`.  
They differ because the two systems report some errors differently for files, processes and sockets.

A failed call returns the negative error number, and the C library stores it in `errno`.  
Some older calls return -1 or the positive number instead.  
The table `Calls` in [trace.cpp](../../../src/loader/syscalls/trace.cpp) shows the convention for each call.

## Calls that block or take long

With real threads, the loader holds its lock during a system call. Other threads have to wait for it.

- `blockingCall` ([blocking.h](../../../src/loader/syscalls/blocking.h)) runs a call that can wait for something, such as `accept`.  
  It also handles signals and `SA_RESTART`.
- `unlocked` runs a call that takes long but does not wait, such as a rename on a slow file system.

The code inside must not use the state of the loader. See [Real threads](threads.md#real-threads).

With green threads, `blockingCall` leaves the system call and starts it again on another thread of the loader.  
See [Calls that wait](threads.md#calls-that-wait). Do not change anything before `blockingCall`  
that the second attempt does not expect. If this is not possible, call `beforeWait` earlier.  
A call that is known not to block sets `willNotBlock` and stays on the thread that runs the program.

## Adding a system call

First check whether an existing call with several operations fits,  
for example `FILE_OP`, `NET`, `SYS_INFO` or `EXTRAS`. You then only add an operation and need no new stub.

`renameatx_np` is a small example of a separate call. These places belong to it:

1. `RENAME_FLAGS = 0x1200` in `guest/call-numbers.h`.
2. The stub `_mrun_renamex` in all four files, `sys.S`, `sys-arm64.S`, `sys-x86_64.S` and `sys-i386.S`.  
   In `sys.S`, use `SYSL` for numbers that `SYS` cannot encode.
3. A case in [syscalls.cpp](../../../src/loader/syscalls/syscalls.cpp), in `Syscalls::serveCall` or  
   `Syscalls::serveOtherCall` (this one). It calls `FileCalls::renameFlags`, which is declared in  
   `files/file-calls.h` and implemented in [rename.cpp](../../../src/loader/syscalls/files/rename.cpp).
4. A row in `Calls` in `trace.cpp` and the output of the arguments in `trace-arguments.cpp`.
5. The function for the program in [rename-clone.c](../../../src/macho-runtime/libc/file/rename-clone.c).  
   It fills a block with the arguments, calls the stub and sets `errno`.
6. A test in [tests/selftest](../../../tests/selftest).

Depending on the call, there is more to do:

- **It changes mappings:** add it to `parentRuns` in `process/fork.cpp`, so that it also works in the child of `vfork`.
- **Darwin's kernel would read the arguments from memory itself:** add it to `failsWithEfault` in `syscalls.cpp`,  
  so that an invalid pointer gives `EFAULT` and not a fault of the program.
- **It opens a descriptor for the loader:** move it with [`loaderFd`](processes.md#descriptors).
- **It has more than a few arguments or 64-bit ones:** pass a block of `int64_t`, as in the example.  
  It has the same layout in 32-bit and 64-bit programs.

The loader and the runtime have to match, so rebuild both with `make loader` and `make rt`.
