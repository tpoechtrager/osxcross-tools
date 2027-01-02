# Differences from macOS

This page collects what a program can notice when it runs in `macho-run` instead of on macOS.  
Read it when a program behaves differently, or before you compare its output with a Mac.

It does not list missing functions. The loader binds all imports at startup, so a program that needs  
a function the runtime lacks does not start, and the message names the function.

- [Processes](#processes)
- [Threads](#threads)
- [Signals](#signals)
- [Memory](#memory)
- [Files](#files)
- [Terminals](#terminals)
- [Sockets and events](#sockets-and-events)
- [Dynamic linking](#dynamic-linking)
- [C library](#c-library)
- [Locales and text](#locales-and-text)
- [Math](#math)
- [System services](#system-services)
- [Mach messages](#mach-messages)
- [libdispatch](#libdispatch)
- [Objective-C and Foundation](#objective-c-and-foundation)
- [System information](#system-information)
- [Pointer authentication](#pointer-authentication)

## Processes

- In native mode, `fork` copies all memory that the program has written before it returns.  
  With a lot of memory, this takes a while. `fork` fails with `ENOMEM` if there is no room for the copy.
- In native mode, the child of `vfork` shares the memory of its parent,  
  which waits until the child calls `exec` or `_exit`.  
  Current macOS versions copy the memory instead and do not wait.  
  Only a program that changes variables in the child notices this.
- `dlopen` and `dlclose` fail in the child of such a `vfork`.
- `posix_spawn` fails with `ENOTSUP` for some flags, such as `POSIX_SPAWN_START_SUSPENDED`.
- An `execve` that Linux refuses at the last moment ends the program with status 119, with real threads.
- The CPU time of a child that was ended by `SIGKILL` lacks the time of its native helper.
- `kill` with pid 0 or -1 only reaches the program itself, not its process group or other processes.
- The nice value, I/O policies, thread priorities and QoS classes are stored but have no effect on scheduling.
- The native helper of a program shows up as one of its child processes.  
  The list of open descriptors includes those of the loader.
- `KERN_PROCARGS2` returns the command line of `macho-run` for another program that runs in `macho-run`.

## Threads

- `pthread_attr_setstack` only uses the size. The runtime always allocates the stack itself.
- `pthread_cancel` is always deferred, and blocking system calls such as `read` are not cancellation points.
- On Intel, `%gs` gives access to `pthread_self` and `errno` only.  
  Darwin keeps more data there, including the values of `pthread_getspecific`.
- With green threads, the [clock](loader/threads.md#clocks) jumps ahead when all threads wait.

## Signals

- A signal from outside, from a timer or from another thread waits until the thread leaves the C library  
  or blocks in a system call.
- A fault ends the program if its signal is blocked or ignored. On macOS, it repeats forever.
- `uc_mcontext` contains no floating-point or SIMD registers.  
  In native mode, the segment registers of an Intel program read as 0.
- A program that a signal ends never writes a core file.
- The parent sees the exit status of `macho-run` instead of the signal when a host program started the child,  
  for example a shell through [binfmt_misc](loader/binfmt-misc.md).

## Memory

- `mmap` ignores the address hint, except with `MAP_FIXED`.
- A private mapping of a file above 16 KB shows changes of the file in pages that the program has not written.  
  On macOS, it keeps the contents from the time of the `mmap`. When another process cuts the file,  
  the program gets `SIGBUS` for the pages that are gone. A mapping up to 1 MB keeps its contents  
  if the program itself changes the file, or if the mapping was writable from the start.
- Memory can be writable and executable at the same time. `MAP_JIT` has no effect.
- A system call can write into a read-only page of the program. On macOS, it fails with `EFAULT`.
- `mlock` and `minherit` have no effect.
- `vm_remap` copies the pages instead of sharing them.
- `vm_map` only maps anonymous memory, and `mach_make_memory_entry` fails with `KERN_NOT_SUPPORTED`.
- All malloc zones of the C library share one heap.  
  `malloc_destroy_zone` therefore does not free the blocks of a zone, and the statistics describe the whole heap.
- Under AddressSanitizer, its zone is not the first one in `malloc_zones`.
- Purgeable memory is never purged.
- `ftruncate` can change the size of a POSIX shared memory object more than once and does not round it to pages.
- The end of the [address space](loader/memory.md#address-space) depends on the host.  
  Programs for iOS, tvOS, watchOS and visionOS devices always get 63 GB.

## Files

- Extended attributes are Linux attributes in the `user.` namespace.  
  Symbolic links cannot have any, and some file systems do not support them (`ENOTSUP`).
- `clonefile` fails with `ENOTSUP`, and `copyfile` copies neither directories nor ACLs.
- Access control lists exist in memory only. Setting one on a file fails with `ENOTSUP`.
- `getattrlist` lacks some attributes, for example the UUID of a volume.  
  It reports the capabilities of APFS for every volume.
- `renameatx_np` supports `RENAME_SWAP` and `RENAME_EXCL` only.
- `statfs` returns the file system number of Linux in `f_type`.
- `nftw` does not support `FTW_CHDIR`.
- `F_NOCACHE`, `F_RDAHEAD` and similar `fcntl` commands succeed without an effect.
- Asynchronous I/O (`aio_read` and others) can report its end by signal, but `si_value` is not set.

## Terminals

- Pseudo-terminals have the names of the host, such as `/dev/pts/3`, and always use 8 bits without parity.
- The outermost `macho-run` restores the [terminal settings](loader/processes.md#terminals) when it ends.  
  A Mach-O `stty` started from a host shell therefore has no lasting effect.

## Sockets and events

- Network interfaces have the names of the host, such as `lo` and `eth0`.
- Socket options that the loader does not translate fail with `ENOPROTOOPT`.
- `kqueue` accepts `NOTE_FORK`, `NOTE_EXEC` and `NOTE_SIGNAL` but never reports them.
- `poll` and `select` never report a kqueue descriptor as ready.
- With `EV_CLEAR`, space that a peer frees in a pipe or TCP socket can be noticed up to 50 ms late.  
  An event can also come once more than on macOS.
- `EV_EOF` does not include the error of the socket in `fflags`.  
  A listening socket reports 1 in `data` instead of the number of waiting connections.

## Dynamic linking

- There is no dyld and no shared cache. The loader does their work before the program starts.
- `RTLD_LAZY` behaves like `RTLD_NOW`.
- `DYLD_INSERT_LIBRARIES` has no effect.
- Only dylibs that are loaded at startup can replace functions with `__interpose`, not the program itself.  
  Calls inside the C library only reach the replacement for the functions in  
  [interposable.c](../../src/macho-runtime/dyld/interposable.c), such as `malloc`.
- Symbols with a resolver function are reported as not found.

## C library

- `printf` ignores the `'` flag, which groups thousands.
- The atomic queues of `<libkern/OSAtomic.h>` use a lock, so a signal handler must not call them.
- A child of `fork` can use the `__atomic_*` functions even if another thread was in one of them. On macOS it can hang.
- `getcontext` does not store the registers in Darwin's layout.
- `strptime` with `%z` can give another time if `TZ` is not UTC.
- Daylight saving time can differ before 1970 and in years far in the future.
- CommonCrypto lacks CAST, RC2, Blowfish, the CCM and XTS modes, `CCCalibratePBKDF` and `CC_MD2`.
- `sandbox_check` allows everything.

## Locales and text

- Month names, day names and formats come from FreeBSD and CLDR and differ in some locales.
- Chinese, Japanese and Korean locales sort only ASCII characters by language rules and compare the others by value.
- The characters of the legacy Asian encodings have the classes of FreeBSD, not those of macOS.
- `iconv` lacks ISO-2022-JP-1, ISO-2022-JP-2, ISO-2022-CN, UTF-8-MAC, EBCDIC and other rare encodings.
- `REG_ENHANCED` supports `\|`, `\+`, `\?`, `\d`, `\w` and `\s`.  
  `regcomp` rejects the rest of the enhanced syntax, such as non-greedy repetition.
- If a regular expression can split a match among its groups in several ways, the groups can differ.  
  The match as a whole is the same.
- `[[=e=]]` in a regular expression only matches `e`, not the accented letters.

## Math

- The functions come from musl, so the last digits can differ.  
  Near their zeros, `lgamma` and `y0` are less accurate.
- The SIMD functions of `<simd/simd.h>` that need libsystem_m and the half-precision functions are missing.
- Unicorn does not set floating-point exception flags for Intel programs, so `fetestexcept` always returns 0.

## System services

- `syslog`, `os_log` and `asl_log` drop their messages. On macOS, these go to the system log.
- `notify_post` only reaches registrations in the same process, and the system posts nothing.
- Users and groups come from `/etc/passwd` and `/etc/group` of the host. There is no directory service.

## Mach messages

- Only the processes started by one `macho-run` can exchange Mach messages.
- There are no system services. `bootstrap_look_up` finds only names that one of these processes registered.
- A receive right sent to another process still depends on the old one, which forwards the messages.  
  They are lost when it ends.
- No-senders notifications do not count send rights of other processes.
- The queue limit does not stop a sender in another process.
- A sender blocks while the socket of the receiving process is full, even below the queue limit.  
  On Linux, `net.unix.max_dgram_qlen` sets how many messages fit: with 10, the 12th one waits.
- Vouchers and guarded port descriptors are not supported.

## libdispatch

- Sources for signals, processes and vnodes can be created but never fire.
- `DISPATCH_MACH_SEND_POSSIBLE` is never reported, and `dispatch_mach_create` returns `NULL`.
- The pool starts another worker only when one blocks in libdispatch itself.  
  A worker that blocks in `read`, `sleep` or a mutex is not replaced.
- `dispatch_write` to a pipe without a reader raises `SIGPIPE`.
- A program that has used a queue and leaves `main` with `pthread_exit` ends when its work is done  
  and its workers have been idle for 5 seconds. An active timer or source keeps it running.  
  On macOS 27.3.1 this depends on the number of workers that the kernel has started.  
  The same program can end at once and lose its blocks, end after 5 seconds, or never end.

## Objective-C and Foundation

- `-forwardInvocation:` is not supported. `-forwardingTargetForSelector:` works.
- Weak references to a block are not cleared when the block is freed.
- CoreFoundation is built without ICU.  
  Localized comparison, calendars other than the Gregorian one, time zone names and formatters do not work.
- `CoreFoundation` without `Foundation` has no bridging, so do not pass Objective-C objects to its functions.
- [Frameworks](runtime/frameworks.md#foundation) lists what the Foundation of the runtime lacks.

## System information

- macOS programs see macOS 26.0 by default. See [OS version](runtime/system-information.md#os-version).
- `SystemVersionCompat.plist` does not exist.  
  Programs built with an older SDK also see the real version, not 16.0.
- `hw.model` is a fixed identifier, such as `Mac14,2`, that says nothing about the host.  
  `hw.product` is the same on macOS. `hw.busfrequency` does not exist, also not for `x86_64` programs.
- There is [no GPU](runtime/frameworks.md#computers-without-a-gpu). Metal has a device that can do nothing  
  (`MACHO_RUN_GPU=0` removes it), so a program can take it for a GPU and then fail when it uses it.
- The registry of IOKit has no entries.
- `phys_footprint` is the resident size of the process.
- `thread_info` knows the CPU time of the calling thread only.

## Pointer authentication

- Native mode does not check pointers. Unicorn checks them in programs for macOS only.
- The keys are constants, so a signature is the same in every run.

See [Pointer authentication](loader/pointer-authentication.md).
