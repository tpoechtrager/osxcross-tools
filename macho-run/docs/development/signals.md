# Signals

`sigaction`, `signal`, `sigprocmask`, `pthread_sigmask`, `raise`, `kill`, `pthread_kill`, `sigpending`,
`sigsuspend`, `sigwait`, `pause`, `sigaltstack`, `alarm`, `ualarm` and `setitimer` work in both modes, with Darwin's
signal numbers and flags.  
As on Darwin, there is no `sigtimedwait`, `sigwaitinfo` or `sigqueue`.  
The loader delivers a signal as the kernel does: the handler gets Darwin's `siginfo_t` and
`ucontext_t`, and `uc_mcontext` holds the general registers and the pc.  
A handler can change them; sigreturn takes them from there.  
`setjmp`, `sigsetjmp(env, 1)` and `siglongjmp` save and restore the signal mask, so a
handler can leave with `siglongjmp`.  
See [signals.c](../../tests/selftest/signals.c), [sigflags.c](../../tests/selftest/sigflags.c)
and [sigdefault.c](../../tests/selftest/sigdefault.c) for the tests; the last two compare with the output of macOS 26.

- The rules of xnu apply: signals that become deliverable at once all get a frame, and the handler of the highest
  number runs first.  
  A signal that is ignored, by `SIG_IGN` or by its default action, is dropped even while it is
  blocked (except `SIGCONT`).  
  `sigaction` reports the flags as xnu does (no `SA_RESETHAND`; `SA_NOCLDSTOP` and
  `SA_NOCLDWAIT` only for `SIGCHLD`, where `SIG_IGN` implies `SA_NOCLDWAIT`), and `SA_RESETHAND` does not reset
  `SIGILL` and `SIGTRAP`.  
  `uc_onstack`, `uc_stack` and `si_addr` (the pc for a signal that is no fault) and
  `si_status` (the signal number for `kill`, `raise`, `pthread_kill` and the timer) have the values of xnu.

- Faults go to a handler with `si_addr`, `si_code` and the pc of the faulting instruction: `SIGSEGV` for an
  unmapped address, `SIGBUS` for a protected one (as on Darwin), `SIGILL`, `SIGTRAP`, and `SIGFPE` for an integer
  division by zero on `x86_64`.  
  Without a handler the program ends with the [exit status](../using/debugging.md#debug-a-failing-test)
  of the fault.  
  The exception state in `uc_mcontext` has the fault address and, for `x86_64` and `arm64`, whether
  the access read or wrote: `__err` (4 for a read, 6 for a write, as on macOS) and `__trapno` 14 on `x86_64`,
  the class of a data abort and the WnR bit in `__esr` on `arm64` (its fault status code is 0).
- Signals from the host, such as `SIGINT`, `SIGTERM`, `SIGHUP`, `SIGUSR1` and `SIGCHLD`, reach a
  handler of the program.  
  `kill` of another process sends the host's signal, and `waitpid` reports the Darwin
  number of the signal that ended a child.  
  As on Darwin, `si_code` is 0 for `kill`, `raise` and `pthread_kill`,
  with `si_pid` and `si_uid` of the sender.  
  `SIGCHLD` has `CLD_EXITED`, `CLD_KILLED` or `CLD_STOPPED`, `si_pid`,
  and `si_status` (the exit status, or the Darwin number of the signal); as on Darwin, a child that continues
  sends none, and with `SA_NOCLDWAIT` no child sends one and `waitpid` fails with `ECHILD`.
- A child that ends by a fault reports the Darwin signal to its parent: `SIGSEGV` for an unmapped address,
  `SIGBUS` for a protected one or a misaligned access, `SIGILL`, `SIGFPE` or `SIGTRAP`.  
  On macOS 26, a fault
  whose signal the program ignores or blocks repeats forever; here it ends the program.  
  A child that the host
  starts, such as a Mach-O program that a host shell runs through binfmt_misc, reports the exit status of
  `macho-run` instead.
- A write to a pipe or socket without a reader fails with `EPIPE` and sends `SIGPIPE` to the thread, as on
  Darwin: a program without a handler ends by `SIGPIPE`.  
  `send` with `MSG_NOSIGNAL` and a socket with
  `SO_NOSIGPIPE` give only the error.
- A signal whose default action ends the program ends the loader by the same signal of the host (a shell
  shows 128 plus the Linux number), without a core file.  
  `SIGEMT`, which Linux lacks, ends it by `SIGSTKFLT`, which
  a parent under the emulator sees as `SIGEMT`.  
  `abort()` ends the program by `SIGABRT` (134 in a shell) after a
  handler of `SIGABRT`, or without one, also when the signal is blocked or ignored.  
  The stop
  signals (`SIGSTOP`, `SIGTSTP`, `SIGTTIN`, `SIGTTOU`) stop the loader by the same signal, and with `--native` its
  helper.

Limits:

- A signal from a timer, from the host or from another thread waits until the thread is outside the C library
  or in a call that blocks.  
  Such a call is interrupted as on Darwin: `read`, `write`, `recv`, `send`, `accept`
  and `waitpid` fail with `EINTR`, or start again after a handler with `SA_RESTART`.  
  A `read` or `write` of a regular file and a call with `MSG_DONTWAIT` do not block: the handler runs, and the call  
  keeps its result.  
  `poll`, `select`, `connect`,
  `sem_wait`, `sleep`, `usleep` and `nanosleep` always fail with `EINTR` (`sleep` returns the seconds left), and the wait of
  a condition variable returns 0.  
  `semop`, `msgsnd` and `msgrcv` return `EINTR` after a signal handler, even with `SA_RESTART`.  
  `flock` and `fcntl(F_SETLKW)` follow `SA_RESTART`.  
  A thread waiting for a mutex, read-write lock, unfair lock, Mach message or semaphore, or a dispatch semaphore, group or `dispatch_sync`, runs the handler and resumes its wait.
- Under Unicorn and with `--green-threads`, the timer of `setitimer` follows the [clock](threads.md#time-and-cpus) of the
  program.  
  With `--native`, the segment registers in `uc_mcontext` read as 0.  
  The FP and SIMD registers are not
  in `uc_mcontext` in either mode, but they are restored.  
  A handler cannot change the segment registers of `i386`.
- `ITIMER_VIRTUAL` counts the user time of the program and `ITIMER_PROF` its user and system time: with `--native`
  that of the helper, under Unicorn that of the loader.  
  The loader looks at them every 2 ms; the user time of the
  helper comes in clock ticks (10 ms on most hosts).  
  `kill` with pid 0 or -1 only
  reaches the program itself.
