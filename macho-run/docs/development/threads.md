# Thread scheduling and clocks

- [Threads](#threads)
- [Time and CPUs](#time-and-cpus)

## Threads

Unicorn runs `pthread_create` and `std::thread` on a single emulated CPU.  
Threads take turns in round-robin order.  
A blocking call gives up the rest of the turn.  
If all threads are waiting,
the clock jumps to the next timeout, so a lone `sleep(3600)` returns immediately.  
It does not jump
past the timer of `setitimer` or `alarm`, whose signal can end the sleep, and not at all while a child
process of the program runs.  
If no thread has a timeout, the loader reports a deadlock.

Try a smaller `--slice` to change how threads interleave.  
The scheduler avoids switching threads inside the C library.  
Tests that depend on two cores executing simultaneously won't reproduce that behaviour here.

With `--native`, every guest thread runs on a thread of the host and the threads run at the
same time: atomics, memory ordering and contention are real.  
`--timeout` is then the only limit
for a program that deadlocks (exit 117; the loader cannot see that all threads wait), and
`sleep` and timed waits take their real time.  
The C library and the pthread functions use locks and
atomic operations for this, so a program that is correct on a real Mac is correct here.  
`fork` stops the other threads, copies the process and lets them go on.  
The child has only the thread that called it.

`--native --green-threads` keeps the behavior of Unicorn on the host CPU.  
The threads take turns on one CPU.  
A timer ends each turn instead of an instruction count, so the threads interleave
differently than under Unicorn.  
Use `--slice-us` to set the length of a turn.  
A thread that blocks or yields gives up the rest of its turn.  
The helper keeps the registers, the flags and the FP and
SIMD registers of each thread that does not run.  
The other rules of the scheduler apply as under
Unicorn: no switch inside the C library, the virtual clock and exit 122.  
The turn also ends where a system call that the program made itself returns.  
A thread that calls functions of the C library back
to back is only switched when its turn ends in its own code, which can take some hundred milliseconds
on a loaded host.

`pthread_t` is a pointer to the thread's structure, as on Darwin, so `pthread_cleanup_push` and
`pthread_cleanup_pop` work.  
`pthread_cancel` takes effect at a cancellation point: `pthread_testcancel`,
`pthread_cond_wait` and `pthread_cond_timedwait`, `pthread_join`, `sleep`, `usleep` and `nanosleep`.  
A thread blocked in one of them is woken.  
The cleanup handlers and the key destructors run, and `pthread_join` returns `PTHREAD_CANCELED`.  
`PTHREAD_CANCEL_ASYNCHRONOUS` is accepted but behaves like the deferred type, and a blocking
system call such as `read` is no cancellation point.  
`pthread_kill` with signal 0 checks that the thread exists;
a signal reaches the thread it names (see [Signals](signals.md#signals)).  
`pthread_attr_setstack` uses the size and ignores the address.  
There are up to 510 thread-specific keys for a program, 258 to 767 as on macOS.  
The hook of `pthread_introspection_hook_install` gets the events of Apple's libpthread: create and destroy
on the creating or joining thread, start and terminate on the thread itself, and destroy of a detached
thread on the thread itself.  
The address and size are those of the stack.  
On `i386` and `x86_64`, `%gs` of each thread points at Darwin's thread data, a word per key: `%gs:0` is the
`pthread_t`, the next word (`%gs:4`, `%gs:8`) the address of `errno`, and word 6 is where Go keeps its goroutine.  
On `arm64` it is `TPIDRRO_EL0`, which a program for Linux cannot set. When the loader maps a dyld-linked program or a dylib,
it changes the instructions that read this register to read `TPIDR_EL0` instead
([thread-register.cpp](../../src/loader/macho/thread-register.cpp)).  
Code that the program writes itself and static programs read 0 from `TPIDRRO_EL0`.  
Test: [thr-fixed-slots.c](../../tests/selftest/thr-fixed-slots.c).

POSIX semaphores are named ones, as on Darwin: `sem_open`, `sem_close`, `sem_unlink`, `sem_post`, `sem_wait` and
`sem_trywait` use a named semaphore of the host (a file in `/tmp` when the host has no `/dev/shm`), so other guest processes share
it.  
`sem_init`, `sem_getvalue` and `sem_destroy` fail with `ENOSYS`, as on macOS.  
A name has up to 30 characters, a value up to 32767.  
A handler ends `sem_wait` with `EINTR`, also with `SA_RESTART`.  
`pthread_setschedparam` and `pthread_getschedparam` store the
policy and the priority without effect; `sched_get_priority_min` and `sched_get_priority_max` return 15 and 47.

A POSIX shared memory object (`shm_open`) is a file in `/dev/shm` of the host.  
A host without it gets a directory
of the user, `/tmp/macho-run-shm.<uid>` with mode 0700, so only processes of the same user see those objects.  
Unlike on macOS, `ftruncate` can change the size of an object again and does not round it up to whole pages.

Mutexes, condition variables and read-write locks using `PTHREAD_PROCESS_SHARED` work across processes.  
Under Unicorn, concurrent operations by different processes may fail because their atomics do not synchronize across processes.  
With green threads, a waiter polls for changes from another process at intervals of up to 0.5 ms.  
The virtual clock does not jump ahead while a thread waits on a shared lock.

A green thread that stays inside C library calls can delay its next switch.  
A loop calling `getaddrinfo` held the CPU for more than 100 seconds in testing.

## Time and CPUs

`time`, `gettimeofday`, `clock_gettime`, `mach_absolute_time` and the timed waits (`pthread_cond_timedwait`,
`dispatch_semaphore_wait`, `dispatch_group_wait` with `dispatch_time` or `dispatch_walltime`) follow the clocks
of the host.  
Under Unicorn and with `--green-threads`, the clocks also include the time that the scheduler
skipped when all threads waited for a timeout.  
A lone `sleep(3600)` still returns at once, and the clocks have moved by that hour.  
With `--native` and real threads, the helper reads the clock itself, without asking the loader.  
`--fixed-clock` stops the clocks.

`localtime`, `mktime`, `timelocal`, `tzset`, `tzname`, `timezone` and `daylight` use the time zone as Darwin
does: the environment variable `TZ` (a POSIX string such as `CET-1CEST,M3.5.0,M10.5.0/3`, `:Area/City`,
`Area/City` or a file path), else the host's `/etc/localtime`.  
Zone files are the TZif files of
`/usr/share/zoneinfo` on the host, including the rule string of their footer for dates after the last
transition.  
The zone is read again when `TZ` changes.  
Without a usable zone, the local time is UTC.  
The guest inherits `TZ` from the host. Use `--env TZ=<zone>` to override it.  
`tm_gmtoff` and `tm_zone` are filled in.  
`gettimeofday` returns 0 for the time zone argument.

`strftime`, `strptime`, `mktime`, `asctime`, `tzname` and `clock_getres` follow macOS 26 where it differs from
glibc.  
`%z` of `strftime` is the offset of the zone for `tm_isdst`, not `tm_gmtoff`.  
`mktime` with `tm_isdst` 0
or 1 takes the offset of that kind even when it is not in effect, `timelocal` ignores `tm_isdst`,
and `mktime` and `timegm` fail for times before 1900.  
`%p` of `strptime` changes the hour parsed so far: `%I %p` works, `%p %I` loses the PM.  
`clock_settime` and `settimeofday` fail with `EPERM`.  
Known differences from macOS: before the first transition
of a `TZ` rule in 1970, macOS uses standard time; `strptime` with `%z` and a `TZ` other than UTC can give
another time; for years such as 33658, macOS stops applying daylight saving time.
