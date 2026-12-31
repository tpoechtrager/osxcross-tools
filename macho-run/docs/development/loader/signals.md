# Signals

For signals, the loader does the work of the kernel. It keeps the handlers, the signal masks, the alternate stacks  
and the pending signals of the program, and it decides when a handler runs.

The code is in [src/loader/signals](../../../src/loader/signals), and  
[signals.h](../../../src/loader/signals/signals.h) lists what each file does.  
The program only sees Darwin's signal numbers, flags and structures.  
`Signals` translates them to and from those of the host.

- [Where signals come from](#where-signals-come-from)
- [Running a handler](#running-a-handler)
- [Signals during C library calls](#signals-during-c-library-calls)
- [Interrupted system calls](#interrupted-system-calls)
- [The timer thread](#the-timer-thread)
- [How a program ends](#how-a-program-ends)

## Where signals come from

- **Faults:** the CPU backend reports invalid memory accesses, illegal instructions, traps and divisions by zero.  
  `Signals::fault` starts the handler, or the program ends with an error message.
- **The program itself:** `raise`, `pthread_kill`, and `kill` with its own process ID never leave the loader.
- **The host:** the loader installs handlers for signals such as `SIGINT`, `SIGTERM` and `SIGCHLD`.  
  They only note the signal, and the loader delivers it to the program later.
- **Timers:** the timer thread checks `setitimer` and `alarm`.
- **Failed writes:** a write to a pipe or socket without a reader raises `SIGPIPE` in the calling thread.

## Running a handler

1. The loader writes the registers and Darwin's `siginfo_t`, `ucontext_t` and `mcontext` to the stack of the thread,  
   or to its alternate stack.
2. It sets the program counter to `mrun_sigtramp` in the C library, which calls the handler.
3. `mrun_sigtramp` makes the `sigreturn` system call, and the loader restores the registers and the signal mask.

The handler can change the general registers and the program counter in `uc_mcontext`.  
Floating-point and SIMD registers are restored too, but the handler does not see them.

If several signals can be delivered at once, all of them get a frame.  
The handler of the highest signal number runs first, as in xnu.

## Signals during C library calls

The C library uses locks, and a handler may call the C library too.  
If the handler interrupted a thread that holds a lock, it could wait for that lock forever.

A signal from a timer, from another thread or from outside therefore waits until the thread is back in the program's  
own code. This includes the return from a system call that the program called itself, such as `read`.  
Faults and `raise` do not wait.

There is one exception, because some calls can wait for a long time inside the C library.  
A thread that sleeps, waits for a lock or waits for a child runs the handler immediately.  
It then goes on waiting or fails with `EINTR`, depending on the function.

`Signals::asyncOk` makes this decision. It looks at the program counter and at the last system call.

## Interrupted system calls

A blocking system call of the loader runs in `blockingCall` ([blocking.h](../../../src/loader/syscalls/blocking.h)).  
A signal interrupts it there, and the result depends on the call and on `SA_RESTART`:

- `read`, `write`, `recv`, `send`, `accept` and `waitpid` start again after a handler with `SA_RESTART`.  
  Otherwise they fail with `EINTR`.
- `poll`, `select`, `connect` and `sleep` always return early.
- Waiting for a mutex or a dispatch semaphore goes on after the handler. The caller never sees the interruption.

The second argument of `blockingCall` says whether the call may be restarted.

## The timer thread

The host can deliver a signal just before a thread enters a blocking call, which would then miss it.  
The timer thread (`Signals::watch`) solves this.  
It keeps interrupting the thread or its blocking call until the signal is delivered.  
It also runs the timers of the program.

Two rules apply to code that runs in this thread:

- It must never take the lock of the loader. It may take other locks only while it holds `tmu`.  
  `fork` takes `tmu` first, so none of these locks is held at that moment.
- It must not open descriptors.

## How a program ends

If the program does not handle a fault, the loader prints a message and ends with one of the  
[exit statuses](../../using/debugging.md#exit-statuses) from 111 to 122.  
If another program in `macho-run` started it, the loader ends itself with the matching signal instead.  
The parent then sees the same as on macOS.

Other fatal signals always end the loader with the same signal of the host.  
Linux has no `SIGEMT`, so `SIGSTKFLT` stands in for it.

Stop signals such as `SIGTSTP` stop the loader and, in native mode, also the helper.
