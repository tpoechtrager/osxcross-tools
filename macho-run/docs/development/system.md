# System information and Mach IPC

- [System queries](#system-queries)
- [Mach messages](#mach-messages)

## System queries

`sysctl`, `sysctlbyname`, `sysctlnametomib`, `uname`, `gethostname` and the Mach host and task calls answer
with values of the host where the host has them, and with fixed values of Darwin otherwise.  
A size query
(`oldp` is NULL) returns the length, a buffer that is too short gives `ENOMEM`, an unknown name `ENOENT`,
and setting a value `EPERM`.  
`sysctlnametomib` returns the Darwin numbers for the names that have one
(`hw.ncpu` is `{6, 3}`) and numbers of its own for the others.

| Query | Value |
|-------|-------|
| `hw.ncpu`, `hw.activecpu`, `hw.logicalcpu` and `_max` | The CPUs that the loader may run on with `--native` and real threads (the affinity of the process, as `nproc` counts them). Under Unicorn and with `--green-threads`: 1. |
| `hw.physicalcpu` and `_max`, `machdep.cpu.core_count` | The cores among those CPUs (the topology in `/sys`), else the CPU count. |
| `hw.nperflevels`, `hw.perflevelN.*` | CPUs grouped by `cpu_capacity` in `/sys` (`Arm`) or the core and atom sets of hybrid Intel CPUs, the fastest group first. One level when the host does not tell. |
| `hw.memsize`, `hw.physmem`, `hw.usermem` | `MemTotal` and `MemAvailable` of the host. |
| `hw.pagesize`, `hw.pagesize32` | The page size of the program: 16 KiB for `arm64` and `arm64_32`, 4 KiB otherwise. |
| `hw.cachelinesize`, `hw.l1icachesize`, `hw.l1dcachesize`, `hw.l2cachesize`, `hw.l3cachesize` | The host's caches from `/sys`. A host without them gives 64, 32 KiB, 32 KiB and 256 KiB, and no L3. |
| `hw.cpufrequency` | The highest frequency of the host's CPUs. It does not exist for `arm64` and `arm64_32`, as on Apple silicon. |
| `hw.optional.*` | `arm64` and `arm64_32`: `neon`, `AdvSIMD`, `armv8_*` and `arm.FEAT_*` from `AT_HWCAP` and `AT_HWCAP2` of the host with `--native`. Under Unicorn a fixed set that matches the CPU model `max` (AES, PMULL, SHA1, SHA2, SHA3, SHA512, CRC32, LSE, RDM, FP16, FHM, DotProd), which was not checked against the model. 32-bit `ARM`: `floatingpoint` and `neon`. `x86_64`: `cpuid`. |
| `machdep.cpu.*` | `x86_64`: `cpuid` (`brand_string`, `vendor`, `family`, `model`, `stepping`, `features`, `leaf7_features`), the CPU of the host with `--native` and the CPU model of Unicorn otherwise. Other architectures: `brand_string` (`/proc/cpuinfo`, else the name of an `Arm` core, else "Unicorn <model>"), `core_count`, `thread_count`. |
| `hw.machine`, `uname().machine` | `arm64`, `arm64_32`, `x86_64`, `arm` |
| `hw.model` | A fixed identifier for the platform (`Mac14,2`, `D63AP`, ...). The emulator is none of these machines. |
| `hw.cputype`, `hw.cpusubtype` | The architecture of the program. |
| `hw.tbfrequency` | 24 MHz on `arm64` and `arm64_32`, 1 GHz otherwise (see `mach_timebase_info`). |
| `kern.ostype`, `kern.osrelease`, `kern.version`, `uname()` | `Darwin`, and the Darwin release of the [OS version](#os-version). macOS 26.0 has its own `kern.version` (`Darwin Kernel Version 25.0.0: Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308/RELEASE_X86_64`, `RELEASE_ARM64` for `arm64`); other versions get fixed text for the date and `xnu` build. |
| `kern.osproductversion`, `kern.osversion` | The [OS version](#os-version) (`18.4`). `kern.osversion` is `25A5279m` for macOS 26.0, else the Darwin release with the letter `A` and `0` (`24A0`). |
| `kern.hostname`, `gethostname`, `uname().nodename` | The host name. |
| `kern.boottime`, `vm.loadavg`, `vm.swapusage` | Boot time, load average and swap of the host. |
| `kern.maxproc`, `kern.maxfiles` | `pid_max` (at most 99999) and `file-max` of the host. `kern.argmax` is `ARG_MAX` of the SDK. |
| `kern.maxfilesperproc`, `kern.maxprocperuid` | The hard limit for open files, and two thirds of `kern.maxproc`. |
| `kern.ipc.somaxconn`, `kern.safeboot`, `kern.hv_vmm_present` | 128, 0 and 0. |
| `kern.proc.pid.<pid>` | `struct kinfo_proc` with pid, parent, name, status, user, group and start time of the process. Of another process, only if it is a host process. `P_TRACED` is never set. |

`security.mac.*` and the other names are not there.

`host_info` (`HOST_BASIC_INFO`, `HOST_SCHED_INFO`), `host_statistics` and `host_statistics64`
(`HOST_VM_INFO`, `HOST_VM_INFO64`, `HOST_CPU_LOAD_INFO`, `HOST_LOAD_INFO`) and `host_processor_info`
(`PROCESSOR_BASIC_INFO`, `PROCESSOR_CPU_LOAD_INFO`) take their numbers from the host.  
In `vm_statistics`,
`free_count` is the memory that the host has available (free and reclaimable), and the other fields are
`Active`, `Inactive`, the kernel's unevictable and slab memory and the counters of `/proc/vmstat`.  
The CPU time is that of all CPUs of the host, in ticks of 10 ms.

`task_info` (`TASK_BASIC_INFO`, `MACH_TASK_BASIC_INFO`, `TASK_VM_INFO`, `TASK_THREAD_TIMES_INFO`) describes the
process that runs the program: the loader, or with `--native` the helper process.  
Memory and CPU times come from `/proc`.  
`phys_footprint` is the resident size.  
`thread_info(THREAD_BASIC_INFO)` knows the CPU time of
the calling thread only, `THREAD_IDENTIFIER_INFO` the `thread_id` of `pthread_threadid_np`.

`task_threads` lists the threads of the program.  
`thread_suspend` and `thread_resume` stop and continue a thread,
and `thread_get_state` and `thread_set_state` read and write its general registers (`x86_THREAD_STATE64`,
`x86_THREAD_STATE32`, `ARM_THREAD_STATE64`, `ARM_THREAD_STATE`; `x86_THREAD_STATE` too), in all modes.  
As on Darwin,
a thread that is suspended in a system call has the registers of the call, the calls of `thread_suspend` are counted,
and a signal for a suspended thread runs its handler after the last `thread_resume`.  
With `--native`, registers that
`thread_set_state` gives to a thread in a wait or a system call take effect when that call ends, and the segment
registers read as 0.  
If all threads are suspended, a run with `--native` and real threads hangs until `--timeout`;
the other modes report a deadlock.  
`thread_policy_set` and `thread_policy_get` keep the policies of a thread and give them back as macOS 26 does; they
change nothing about how the host schedules it.

`mach_timebase_info` returns 125/3 on `arm64` and `arm64_32` and 1/1 otherwise, and `mach_absolute_time` counts in
that unit.  
The other clocks stay in nanoseconds.  
Mach semaphores (`semaphore_create`, `semaphore_destroy`,
`semaphore_signal`, `semaphore_signal_all`, `semaphore_wait`, `semaphore_timedwait`, `semaphore_wait_signal`)
work with real and green threads; a wait that nothing ends is a deadlock for the scheduler like any other.

### OS version

macOS programs see macOS 26.0, whatever SDK the runtime was built with.  
Set the environment variable
`MACHO_RUN_OS_VERSION` of the loader (not of the program) to `MAJOR[.MINOR[.PATCH]]` to change it, for example
`MACHO_RUN_OS_VERSION=15.5 macho-run ./program`.  
MAJOR is 10 to 99.  
A malformed value is an error. iOS, tvOS,
watchOS, visionOS and Mac Catalyst programs see the version of the SDK and ignore the variable.

The Darwin release follows from it (macOS 26.0 is 25.0.0, 15.5 is 24.5.0, 10.15.6 is 19.6.0), and
`__builtin_available` and `@available` compare with it (`_availability_version_check`).  
There is no `Gestalt`.

macOS programs also find `/System/Library/CoreServices/SystemVersion.plist` with that version.  
The loader
makes the file (`ProductName`, `ProductVersion`, `ProductUserVisibleVersion`, `ProductBuildVersion`, from 26
on `iOSSupportVersion`); on a macOS host it replaces the host's.  
It is read-only and owned by root: opening
it for writing and `access` with `W_OK` fail with `EPERM`.  
Only this absolute path names it.  
It does not show
in a listing of the directory, and `posix_spawn_file_actions_addopen` does not find it.  
Not there:
`SystemVersionCompat.plist` and the version `16.0` that macOS 26 shows to programs built with an SDK before
26 (`SYSTEM_VERSION_COMPAT`).  
Other platforms get no such file from the loader.  
A static program counts as
macOS only with a version load command (`ld -version_load_command`), or for `i386`.

## Mach messages

The C library has Mach IPC within one process and between the processes of one run (the first `macho-run`,
its children and their children).  
It covers port rights and their reference counts
(`mach_port_allocate`, `mach_port_allocate_name`, `mach_port_construct`, `mach_port_destruct`,
`mach_port_insert_right`, `mach_port_extract_right`, `mach_port_mod_refs`, `mach_port_deallocate`,
`mach_port_destroy`, `mach_port_get_refs`, `mach_port_type`, `mach_port_names`, `mach_reply_port`) and
`mach_msg` and `mach_msg_overwrite` with timeouts, queue limits, `MACH_RCV_LARGE` and the trailers up to
the audit token.  
Messages can carry port rights, out-of-line memory and port arrays.  
Port sets, dead names,
the send-once, no-senders and dead-name notifications, `mach_msg_destroy` and the MIG reply port
(`mig_get_reply_port`) work too, as do the timer ports of `mk_timer_create`.  
The return codes and reference counts match macOS 26 and 27 ([mach-ipc.c](../../tests/selftest/mach-ipc.c),
[mach-sets.c](../../tests/selftest/mach-sets.c), [mach-timeout.c](../../tests/selftest/mach-timeout.c)).

`bootstrap_port`, `task_get_special_port` and `bootstrap_check_in`, `bootstrap_register` and
`bootstrap_look_up` form a name service for the processes of the run, so that a program can talk to itself
or to its children ([mach-ipc-proc.c](../../tests/selftest/mach-ipc-proc.c)).  
There are no system services: a name that no process of the run has registered is unknown.  
A child that `fork` creates has no rights of the parent, as on Darwin, and keeps the bootstrap port.

Between processes, each process that takes part has a socket in the directory `$TMPDIR/macho-run-mach-<pid>`
(`/tmp/macho-run-mach-<pid>` if the path is too long for a socket address), where `<pid>` is the first
`macho-run`.  
A registered name is a file there.  
The first `macho-run` removes the directory when it ends, unless it is killed.  
Limits:

- A receive right sent to another process keeps its old process as a relay: messages from other processes
  still go there and are forwarded, so they are lost when the old process ends.
- A process notices that another one has ended when it sends to it (the send fails with
  `MACH_SEND_INVALID_DEST` and the name becomes a dead name) or, for ports with a dead-name request, within
  about 50 ms while one of its threads waits in `mach_msg` or libdispatch watches a port.  
  No-senders notifications do not count the rights
  that other processes hold.
- The queue limit does not hold up a sender in another process.
- Vouchers and guarded port descriptors are not supported.
