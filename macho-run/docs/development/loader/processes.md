# Processes

This page describes how a program starts other programs, how `fork` and `vfork` work, and how  
`macho-run` treats the terminal.

- [Starting programs](#starting-programs)
- [fork](#fork)
- [vfork](#vfork)
- [Changing the fork code](#changing-the-fork-code)
- [Terminals](#terminals)

## Starting programs

`posix_spawn` and `execve` end up in class `ProcessStart`  
([start-process.cpp](../../../src/loader/syscalls/process/start-process.cpp)).  
It looks at the file and decides who runs it:

- **Mach-O programs:** run in a new `macho-run` process.
- **Scripts whose `#!` line names a Mach-O program:** also run in a new `macho-run` process.
- **Everything else:** the host runs the file directly, for example an ELF program or a shell script.

The new `macho-run` gets the options that its parent was started with, such as `--timeout`, `--env`, `--lib-dir`  
and `--green-threads`. It selects native mode or Unicorn for the new file itself, unless the user forced a mode.  
The environment, the working directory and the open descriptors come from the program.

Some options only exist for this case and are not in the output of `--help`:

- `--guest-child` tells the new process that its parent also runs in `macho-run`.  
  A fault then ends the process with the matching signal, so `waitpid` reports it as on macOS.
- `--unicorn-noted`, `--cpu-warned` and `--ptrauth-noted` suppress messages that the user has already seen.
- `--terminal-fd` passes the connection for the [terminal settings](#terminals).

With `POSIX_SPAWN_SETEXEC`, class `ExecActions` applies the file actions to a view of the descriptors and  
the working directory. Only its `commit`, which runs once the program has been looked up and checked,  
changes the process. A new check that can make the start fail belongs before that call.

A new option that changes how a program runs usually has to be passed on too, in  
[loader-arguments.cpp](../../../src/loader/syscalls/process/loader-arguments.cpp).

### Descriptors

A descriptor of the program is the host descriptor with the same number.  
The loader needs descriptors of its own and moves them out of the way with `loaderFd`,  
to numbers from 32768 on, or from half of the hard limit if that is lower ([own-descriptors.h](../../../src/loader/support/own-descriptors.h)).  
Use it for every descriptor that stays open while the program runs.  
`getaddrinfo` of a macOS host keeps its connection to the system open. `LowFdsTaken` gives it a high number too.

All host descriptors above 2 have the close-on-exec flag set.  
This way, no descriptor of the loader leaks into another program.  
The flag that the program sees is kept in a table and applied when it starts a program.  
The table is class `Descriptors` ([descriptors.h](../../../src/loader/syscalls/files/descriptors.h)).

The table also keeps `SO_NOSIGPIPE` and the sides that `shutdown` was called on, which Linux does not  
have. On macOS they belong to the socket. The copies that `dup`, `dup2` and `fcntl(F_DUPFD)` make in  
one process share them. A forked child gets its own copy of the values, and a socket that arrives with  
`SCM_RIGHTS` or stays open over `exec` or `posix_spawn` starts without them.

`open` with `O_SHLOCK` or `O_EXLOCK` has no form on Linux. The loader opens the file, takes the lock  
with `flock` and only then cuts it for `O_TRUNC`. While it waits, the number is reserved, so that  
`dup2` of another thread cannot put another file under it before the cut. The file actions of  
`posix_spawn` drop the two flags: they take no lock, and `O_TRUNC` cuts the file at once.

`posix_spawn` returns only after the file actions, and the open of a FIFO in them waits for the other  
end. With real threads, the loader releases its lock for that call. It first copies the descriptors to  
numbers that only it knows, so that the child gets them as they were at the call. Other opens that can  
wait are not detected. A program that ends while such a call waits leaves the child behind.

## fork

Under Unicorn, `fork` copies the loader, which contains the whole program.

In native mode, the program lives in the native helper, so two processes have to be copied.  
Its memory is also shared between the loader and the helper, and `fork` does not copy shared memory.  
[fork.cpp](../../../src/loader/cpu/native/fork.cpp) therefore does the following (the copies of the  
memory are in [fork-memory.cpp](../../../src/loader/cpu/native/fork-memory.cpp)):

1. Stop all other threads of the program.
2. Copy the memory that the program has written to new memfds.
3. Tell the helper to fork itself.
4. Fork the loader.
5. Map the copies over the old memory in both new processes.
6. Let the other threads of the parent go on.

The new helper is not a child of the new loader, so the loader cannot wait for it.  
It sends signals to the helper through a pidfd.  
A pipe that only the loader holds open ends the helper when the loader ends.

### Locks in the C library

Another thread can hold a lock of the C library at the moment of the `fork`.  
The child would then wait for that lock forever, because the thread does not exist there.  
`fork` in the runtime takes these locks first and releases them in both processes.

Every such lock is registered with its rank:

```c
MRUN_FORK_LOCK(my_lock, MRUN_RANK_VALUE);
```

The ranks are in [mrun-fork.h](../../../src/macho-runtime/include/mrun-fork.h). `fork` takes the locks from the lowest rank to the highest.  
Code that holds a lock may therefore only take locks with a higher rank, otherwise it can deadlock with `fork`.

### Caches of the heap

Another thread can also be in the middle of `malloc` with its cache. `fork` does not wait for it.  
The child loses the free blocks of such a cache, and the threads with this cache use the heap directly there.

A thread that has a cache for itself marks it as busy with a plain store, which other CPUs can see late.  
`fork` therefore sets `heap_closed` first and then calls `membarrier`, which completes the stores of all threads.  
After that, `fork` sees each cache that is busy, and every other thread sees `heap_closed` and leaves its cache alone.  
If `membarrier` fails, the child gives up all these caches.

`membarrier` reaches all running programs of macho-run that have registered for it, not only this process:  
the child of `vfork` is another process that uses the same memory.

## vfork

In native mode, the child of `vfork` uses the memory of its parent instead of a copy.  
This makes starting programs fast for large processes such as compilers.  
It needs `pidfd_open` (Linux 5.3). Without it, and with several green threads, `vfork` works like `fork`.

The child gets a loader and a helper of its own, but the parent still manages the address space:

- System calls that change mappings, such as `mmap`, run in the parent.  
  The calling thread of the parent waits for the child and handles them in the meantime.  
  It answers when the helper of the parent has applied the change, so other threads can use the memory at once.
- Other threads of the parent go on and can change mappings too.  
  A counter in shared memory tells the child to update its helper.
- Addresses that are freed during this time are only used again if no other address is free.
- `dlopen` and `dlclose` fail in the child, because the list of images belongs to the parent.

If the parent ends while its child still needs a new mapping, the child ends with exit status 119.

The code is in two files, [vfork.cpp](../../../src/loader/cpu/native/vfork.cpp) of the native backend  
and [fork.cpp](../../../src/loader/syscalls/process/fork.cpp), which also has the part of `fork`.

## Changing the fork code

- **New lock in the C library:** register it with `MRUN_FORK_LOCK`.
- **New system call that changes mappings:** add it to `parentRuns` in `syscalls/process/fork.cpp`.
- **New state in the loader:** decide what the child keeps, and reset the rest after the fork.  
  `ProcessCalls::forkProgram` does this for the system calls and `Scheduler::forkChild` for the threads.  
  The comment of [fork.cpp](../../../src/loader/syscalls/process/fork.cpp) lists all of these steps.
- **New thread in the loader:** it does not exist in the child.  
  The child must not depend on it or on a lock that it held.

The tests are `fork-*.c`, `children.split.c` and `vfork.c` in [tests/selftest](../../../tests/selftest).

## Terminals

A program can change the settings of the terminal that `macho-run` was started on.  
It could end or crash without restoring them, and the user's shell would then no longer echo its input.

The outermost `macho-run` therefore saves the settings before the first change.  
It restores them when it ends, and while it is stopped with Ctrl+Z.  
After `fg`, the program gets its own settings back.

A program started by another program leaves the settings as they are, as on macOS.  
So `stty` works in a Mach-O shell until that shell ends.  
Its `macho-run` only reports the old settings to the outermost one, through the descriptor of `--terminal-fd`.

The settings cannot be restored if the outermost `macho-run` is killed with `SIGKILL`.  
Run `stty sane` or `reset` in this case.

The code is in [terminal-settings.cpp](../../../src/loader/support/terminal-settings.cpp).  
[terminals.cpp](../../../src/loader/syscalls/system/terminals.cpp) translates the settings between Darwin and the host.
