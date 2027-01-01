# Threads

`macho-run` has two ways to run the threads of a program:

- **Real threads:** every thread of the program is a thread of the host, and they run at the same time.  
  This is the default in native mode.
- **Green threads:** the threads take turns on one CPU, and the loader decides which one runs.  
  Unicorn always works this way, native mode with `--green-threads`.

The C library contains the pthread functions and is the same for both.

- [Real threads](#real-threads)
- [Green threads](#green-threads)
- [Clocks](#clocks)
- [Locks and waiting](#locks-and-waiting)
- [pthread_t and thread data](#pthread_t-and-thread-data)

## Real threads

Every thread of the program runs in the native helper and has a partner thread in the loader.  
The partner waits until the program thread makes a system call, handles the call and sends back the result.  
See [Native mode](native-mode.md) for the protocol between them.

One lock protects the state of the loader. A partner thread holds it while it handles a system call.  
Two rules follow from this:

- **Calls that can block** must release the lock.  
  Otherwise all other threads of the program stop at their next system call.  
  Use `blockingCall` ([blocking.h](../../../src/loader/syscalls/blocking.h)), which also handles signals and `SA_RESTART`.
- **Calls that take long**, such as reading a large file, use `unlocked`.

The code inside `blockingCall` or `unlocked` must not touch the state of the loader.  
Read the arguments before it and store the results after it.

Threads that wait for a lock do not need the loader.  
The helper turns `mrun_fwait` and `mrun_fwake`, the two calls behind all pthread locks, into the host's `futex`.

The loader does not notice when all threads wait for each other. Only `--timeout` ends such a program.

## Green threads

The scheduler ([scheduler.h](../../../src/loader/core/scheduler.h)) runs one thread until one of  
these happens:

- Its turn is over. Under Unicorn, a turn has 20000 instructions (`--slice`).  
  In native mode, a timer ends it after 1000 microseconds (`--slice-us`).
- It waits, sleeps, yields or ends.

The other threads then get their turn, one after another.

If no thread can run and none waits with a timeout, the program is deadlocked and ends with exit status 122.

The only thread of a program can also wait in `pause`, `sigsuspend` or `sigwait` for a signal of another process.  
The loader reports a deadlock there only if no such signal can end the wait, for example for an empty set of `sigwait`.

The scheduler does not switch threads inside the `__mrunlibc` section, which contains most of the C library.  
See [Code that green threads cannot interrupt](../runtime/c-library.md#code-that-green-threads-cannot-interrupt).  
A thread that calls the C library in a tight loop can therefore run much longer than its turn.

### Calls that wait

A system call that waits in the host, such as `read` on an empty pipe, must not stop the other threads.  
One thread of the loader runs the program, so another one, a worker, makes such a call  
([call-workers.cpp](../../../src/loader/core/call-workers.cpp)):

1. `beforeWait` finds that the call may block. It throws `Deferred`, and the program stops at the system call.
2. A worker starts the system call from the beginning. The registers have not changed.  
   The thread that runs the program waits for the worker, so only one of them uses the state of the loader.
3. Around the host call, `HostWait` gives the turn back. The other threads of the program run on.
4. When the host has answered, the scheduler selects the thread again, and the worker finishes the call.

This way, the code of a system call is the same as with real threads.  
It can wait several times, for example when a large `write` transfers only a part.

A worker costs two switches between threads of the host, so calls that cannot block do not use one.  
Before a read or write, the loader asks with `poll`. For locks, it first tries the call that does not wait.

## Clocks

With real threads, the clocks are those of the host, and the helper reads them without the loader.

With green threads, the program has a virtual clock. It follows the host as long as a thread runs.  
When all threads wait, it jumps to the next timeout, so `sleep(3600)` returns at once and an hour has passed.

One call of `mrun_fwait` waits at most about 35 minutes, because a 32-bit program counts its microseconds in 32 bits.  
Longer waits, such as `sleep`, timed condition variables and semaphores, are made of several calls until the whole time has passed.

The clock does not jump in these cases:

- An `alarm` or `setitimer` timer ends first. The clock then only jumps to that point.
- A thread waits in the host, for example in `read`, `poll`, `flock` or `wait`.
- A child process is running.
- A thread waits for a lock in shared memory, which another process can release.
- The next timeout is 100 ms away at most, and the program has a parent in macho-run or has started a process.  
  It may poll for a process that is not its child, as a wait for a lock file does.

With `--fixed-clock`, no time passes in either mode.  
Each call of `clock_gettime` only adds one microsecond, so the output of a test is the same every time.

## Locks and waiting

[pthread-stubs.c](../../../src/macho-runtime/libc/thread/pthread-stubs.c) contains threads, mutexes,  
condition variables and read-write locks. All of them wait with two private system calls:

- `mrun_fwait(addr, value, timeout)` waits as long as the word at `addr` has the given value.
- `mrun_fwake(addr, count)` wakes threads that wait for this address.

They work like Linux's `futex`, so the same rules apply: change the word first, then wake.  
A lock counts its waiting threads and skips the call to `mrun_fwake` if there are none.

`mrun_fwait_sig` also returns when a signal arrives. Functions that fail with `EINTR` need it.

Inside the C library, `mrun_lock` and `mrun_unlock` protect short sections.  
Do not call code of the program while you hold such a lock, for example a comparison function or a callback.

## pthread_t and thread data

`pthread_t` points to a structure of the runtime. It starts with the fields that the macros in Darwin's  
headers use, such as `pthread_cleanup_push`. The other fields are private and differ from Darwin's.

- A 64-bit program can have 4096 threads at a time.  
  Other programs get fewer than 2000, because their stacks share 1 GB of address space with the heap.
- There are 512 thread-specific keys, one of them reserved.
- The stack of a new thread has 512 KB by default, as on macOS.

The C library finds the current thread by its stack pointer.  
`pthread_create` allocates every stack itself and records in a table which thread it belongs to.  
This is why it ignores the address that a program passes to `pthread_attr_setstack`.

A program can also switch to a stack of its own, for example with `sigaltstack` or `makecontext`.  
The number of the thread is therefore also kept in a register: `TPIDR_EL0` on arm64, its counterpart  
on 32-bit ARM, and `%gs` on Intel.
