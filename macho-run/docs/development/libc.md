# C library notes

- [Files, processes and IPC](#files-processes-and-ipc)
- [Strings, numbers and memory](#strings-numbers-and-memory)
- [Sockets and events](#sockets-and-events)
- [Standard I/O and related functions](#standard-io-and-related-functions)
- [Unsupported operations](#unsupported-operations)
- [File descriptors and process state](#file-descriptors-and-process-state)

The C library in [src/macho-runtime/](../../src/macho-runtime/) is small.  
It covers the functions that the
tests and the Clang and GCC drivers need, and the ones that the tools of OSXCross (`codesign`,
`xc-sdk-gen`, `xcodebuild`) call.  
Its sources are in [libc/](../../src/macho-runtime/libc/), in directories by subject (`string/`, `stdio/`,
`stdlib/`, `malloc/`, `locale/`, `file/`, `process/` and so on).  
`system/` also holds the files that
mix several subjects, `arch/` the code for one architecture, and `bsd/`, `db/`, `libm/` and `regex/`
the third party code.  
The linker takes whole members of `libc.a`, so a program that defines its own `strcpy` must not
get a second one.  
[tools/split-libc.py](../../src/macho-runtime/tools/split-libc.py) therefore cuts the
files that `build.sh` lists for it (`string/string.c`, `malloc/malloc.c` and others) into one unit per
global function, each with [libc/libc-shared.h](../../src/macho-runtime/libc/libc-shared.h); the variables
that they share are in [libc/libc-data.c](../../src/macho-runtime/libc/libc-data.c).

The functions of `<string.h>` that programs call most have a file each in
[libc/string/](../../src/macho-runtime/libc/string/): `memcpy`, `memmove`, `memset`, `memcmp`, `bcmp`,
`memchr`, `memmem`, `memset_pattern4`, `8` and `16`, `strlen`, `strnlen`, `strcpy`, `stpcpy`,
`strncpy`, `strcmp`, `strncmp`, `strchr`, `strrchr` and `strstr`.  
They work on vectors (up to SSSE3 on `x86_64`, SSE3 on `i386`, NEON on `ARM`; `ARMv6` has none).  
On `x86_64` they use AVX2 when the CPU has it and the system saves the
YMM registers, which [cpu-`x86_64`.c](../../src/macho-runtime/libc/string/cpu-x86_64.c) checks at the first
call.  
Unicorn has no AVX2, so the baseline runs there.

- `memcpy` copies like `memmove`: overlapping areas are copied correctly, as on macOS.
- The functions for strings read past the NUL, at most to the end of its page.

## Files, processes and IPC

- Files: `open` and `openat` (with the flags of Darwin and its errno values), `read`, `write`, `readv`,
  `writev`, `pread`, `pwrite`, `lseek`, `rename`, `unlink`, `mkdir`, `rmdir`, `chdir`, `fchdir`, `mkstemp`,
  `mkstemps`, `mkostemp`, `mkostemps`, `mkdtemp`, `mkfifo`, `mkfifoat`, `chmod`, `chown`, `truncate`, `ftruncate`, `utimes`, `lutimes`, `futimes`, `futimens`, `umask`, `dup`,
  `dup2`, `pipe`, `fsync`, `flock`, `realpath`, `access`.  
  `stat`, `lstat`, `fstat` and `fstatat` fill every field of `struct stat` of the SDK, including the
  nanoseconds and the birth time (the modification time on a host without it).  
  `statfs`, `fstatfs`,
  `statvfs` and `fstatvfs` report the file system of the host (`f_type` is the number of the host,
  `f_fssubtype` is 0).  
  The `*at` calls (`mkdirat`, `unlinkat`, `renameat`, `symlinkat`, `readlinkat`, `linkat`, `fchmodat`,
  `fchownat`, `utimensat`, `faccessat`) take `AT_FDCWD` or a directory descriptor, and the flags
  `AT_SYMLINK_NOFOLLOW`, `AT_SYMLINK_FOLLOW`, `AT_REMOVEDIR` and `AT_EACCESS`; other flags give `EINVAL`.  
  `fcntl` handles `F_DUPFD`, `F_DUPFD_CLOEXEC`, `F_GETFD`, `F_SETFD`, `F_GETFL`, `F_SETFL` (`O_APPEND`,
  `O_NONBLOCK`, `O_ASYNC`), `F_GETOWN`, `F_SETOWN`, `F_GETLK`, `F_SETLK`, `F_SETLKW`, the `F_OFD_` locks,
  `F_GETPATH`, `F_FULLFSYNC` and `F_BARRIERFSYNC`.  
  `F_NOCACHE`, `F_RDAHEAD`, `F_NODIRECT`,
  `F_GLOBAL_NOCACHE` and `F_FLUSH_DATA` succeed without effect.  
  Other commands give `EINVAL`.  
  Record
  locks belong to the emulator process, so two guest processes conflict as two host processes.  
  `open` accepts `O_NONBLOCK`, `O_APPEND`, `O_SYNC`, `O_DSYNC`, `O_NOFOLLOW`, `O_NOFOLLOW_ANY` (as
  `O_NOFOLLOW`), `O_DIRECTORY`, `O_NOCTTY`, `O_ASYNC`, `O_CLOEXEC`, `O_SHLOCK`, `O_EXLOCK`, `O_EVTONLY`
  and `O_SYMLINK` (Linux hosts).
- Processes: `fork`, `execve`, `execv`, `execvp`, `execl`, `execle`, `execlp`, `posix_spawn`,
  `posix_spawnp`, `waitpid`, `wait3`, `wait4`, `system`.  
  `execvp` searches `PATH` of the current
  environment (default `/usr/bin:/bin`).
- Ids and limits from the host: `getuid`, `geteuid`, `getgid`, `getegid`, `getgroups`, `setgroups` (fails with `EPERM`, the list cannot be changed), `issetugid`, `getpgrp`,
  `getpgid`, `setpgid`, `getsid`, `setsid`, `getrlimit` and `setrlimit` (with Darwin's resource
  numbers; `RLIMIT_STACK` is the stack of the program, `--stack-mb`, and cannot be changed), `getrusage`
  (with `--native` only the time of the loader, not of the helper that runs the program).  
  `setuid`, `seteuid`, `setreuid` and the `gid` calls succeed for the current ids and fail with `EPERM`
  otherwise, as for a user without privileges.  
  `getpriority` and `setpriority` keep the nice value of the
  process in the C library, without effect on the host; other processes report 0.  
  `getdtablesize`
  is `RLIMIT_NOFILE`.
- Directories: `opendir`, `fdopendir`, `readdir`, `readdir_r`, `rewinddir`, `telldir`, `seekdir`, `closedir`, `dirfd`
  with `d_type`, `d_namlen`, `d_ino` and `d_seekoff` (the host lists the whole directory when it is opened),
  `scandir`, `alphasort`, `ftw`, `nftw` (without `FTW_CHDIR`), and `symlink`, `readlink`, `link`.  
  `fts` is
  missing.
- Environment: `getenv`, `setenv`, `unsetenv`, `putenv` (they change `environ` of the program only).  
  `setenv`
  writes over or frees the strings that it allocated itself.  
  A pointer that `getenv` returned for such a variable
  is not valid after the variable has changed.  
  The strings of `putenv` and of the initial environment are never
  changed or freed.
- System V IPC: `ftok`, `semget`, `semop`, `semctl`, `shmget`, `shmat`, `shmdt`, `shmctl`, `msgget`, `msgsnd`,
  `msgrcv` and `msgctl`.  
  The semaphore sets, segments and queues are those of the host (see `ipcs`), with its
  limits, and they stay there until the program removes them.
- Mach: `mach_task_self`, `mach_host_self`, `host_page_size` (16 KiB on `arm64` and `arm64_32`,
  4 KiB on `x86_64`, `i386` and 32-bit `ARM`), the host and task queries and the semaphores of
  [System queries](system.md#system-queries), [Mach messages](system.md#mach-messages), `vm_allocate`, `vm_deallocate`,
  `vm_remap`, `vm_protect` and the `mach_vm_*` variants of the first three, `vm_map`, `mach_vm_map` and
  `mach_vm_remap`.  
  Two addresses cannot share their pages: `mach_vm_remap` copies, and fails with `KERN_NOT_SUPPORTED` for writable pages
  unless the caller asks for a copy.  
  See [Memory](memory.md#memory) for `mmap` and the other memory calls.

## Strings, numbers and memory

- Strings: `string.h` and `strings.h` as on macOS 26, including `strlcpy`, `strlcat`, `strsep`, `strnstr`,
  `strcasestr`, `strndup`, `stpcpy`, `memmem` (NULL for an empty needle, as on Darwin), `memccpy`, `memset_s`,
  `fls` and `swab`.  
  `strcmp`, `memcmp` and their relatives return the difference of the first differing
  bytes (as unsigned values), not -1 and 1; Clang folds calls with constant arguments to -1 and 1.  
  `strerror`, `strerror_r`, `perror`, `strsignal`, `sys_errlist` and `sys_siglist` have the texts of macOS 26.
- Formatting and numbers: the `printf` family (`%a`, positional arguments, `%ls`, `%lc` and `long double`
  included), the `scanf` family, `strtod`, `strtof`, `strtold` (hexadecimal floats, `inf`, `nan`), `strtol`
  and the other integer conversions, `strtonum`, `atof`, `atoi`.  
  Output and input of floating point numbers are exact and
  rounded to nearest, ties to even.  
  The decimal point of `printf`, `scanf` and `strtod` is the one of `LC_NUMERIC`
  (`,` in `de_DE`), and the `'` flag of `printf` separates the thousands as that locale does.  
  `ecvt`, `fcvt` and `gcvt` round like `printf`; their results for zero, infinity, NaN and negative digit counts are those of macOS 26.  
  On `x86_64`, `%La` of a `long double` prints the top nibble of the 64-bit mantissa before the point (`0xcp-2`
  for 3.0L), as Darwin does.  
  `arc4random` and `arc4random_uniform` come from the host.  
  The math functions are in [Math library](libraries.md#math-library).  
  `rand`, `rand_r`, `random`, `initstate`, `setstate` and the `*rand48` functions give the same numbers as macOS for a seed.  
  `qsort`, `qsort_r`,
  `qsort_b`, `heapsort` and `mergesort` sort like macOS.  
  `qsort`, `qsort_r`, `qsort_b` and `heapsort` call the
  comparison function in the order of macOS 26, so equal elements end up in the same order.
- Patterns and ids: `fnmatch` with Darwin's flags, multibyte characters, classes and the ranges of the locale (an invalid
  pattern, such as a `[` without its `]`, returns 2 once a character is left to match, as on macOS), `getdate` with `DATEMSK` and `getdate_err`, `uuid_generate`, `uuid_generate_random`, `uuid_generate_time` (version 1 with a random node),
  `uuid_parse`, `uuid_unparse` and its `_lower` and `_upper` forms, `uuid_compare`, `uuid_copy`, `uuid_clear`,
  `uuid_is_null`.  
  The regular expressions are in [Regular expressions](libraries.md#regular-expressions).
- The `*_l` variants of the `printf` and `scanf` families, `strtol_l` and the other integer conversions,
  `ato*_l`, `wcsto*_l`, `strptime_l`, `tolower_l` and `toupper_l` run their function with the given locale
  as the locale of the thread (a null locale is the C locale, as on Darwin).
- Limits: `sysconf`, `pathconf`, `fpathconf` and `confstr` return the values of macOS 26, except
  `_PC_CASE_SENSITIVE`, which is 1.
- Memory: `malloc_size` of a pointer that malloc did not return is 0, `realloc(p, 0)` returns a minimum-size block,
  `aligned_alloc` needs a power of two and a size that is a multiple of it, and `valloc`, `reallocf` and the
  `malloc_zone_*` calls exist (see [Malloc zones](malloc.md#malloc-zones)).  
  `mincore` never fails: a page is 0x87 (resident) when it has
  been written, else 0x80 (a page that was only read looks like one that was not touched).  
  `malloc_size` and `malloc_good_size` follow Darwin's size classes on 64-bit targets: 16 byte steps up to 1008, 512
  byte steps up to 32768 and whole pages above.  
  `free` clears blocks of up to 1008 bytes, as on macOS 26, where programs can depend on it without knowing.  
  It does so
  for every platform.  
  A second `free` ends the program with `SIGABRT` while the block is still free and mapped, unless two
  threads free it at the same moment.  
  Very large blocks are unmapped by `free`.

## Sockets and events

- Sockets: `socket`, `socketpair` (AF_UNIX), `bind`, `listen`, `accept`, `connect`, `send`, `sendto`, `sendmsg`, `recv`,
  `recvfrom`, `recvmsg` (with `SCM_RIGHTS` over AF_UNIX and `IP_PKTINFO` and `IPV6_PKTINFO` for datagrams), `shutdown`, `getsockname`, `getpeername`, `setsockopt`,
  `getsockopt`, `poll`, `select` (also `select$DARWIN_EXTSN`), `sendfile`, `sendmsg_x`, `recvmsg_x`, `connectx`, `dup`, and `fcntl` (`F_GETFL`, `F_SETFL` with `O_NONBLOCK`, `F_DUPFD`) and `ioctl`
  (`FIONBIO`, `FIONREAD`).  
  A socket is a host socket: AF_UNIX, AF_INET and AF_INET6 work like on the host, and the loader
  converts `sockaddr` (with `sa_len`), `msghdr`, the constants and the errno values to Darwin's.  
  `getaddrinfo`,
  `getnameinfo`, `gethostbyname`, `gethostbyname2` and `gethostbyaddr` resolve through the host, so they see the
  host's `/etc/hosts` and DNS configuration.  
  `getservbyname`, `getservbyport`, `getprotobyname` and `getprotobynumber` read the host's `/etc/services` and
  `/etc/protocols`.  
  `inet_pton` and `inet_ntop` handle IPv6, and there are `inet_aton`,
  `inet_addr` and `inet_ntoa`.  
  The options are those of `SOL_SOCKET` that programs set (`SO_REUSEADDR`, `SO_REUSEPORT`,
  `SO_KEEPALIVE`, `SO_LINGER`, `SO_SNDBUF`, `SO_RCVBUF`, `SO_SNDTIMEO`, `SO_RCVTIMEO`, `SO_ERROR`, `SO_TYPE`,
  `SO_NOSIGPIPE`), `TCP_NODELAY`, `TCP_MAXSEG`, `TCP_KEEPALIVE`, `TCP_KEEPINTVL`, `TCP_KEEPCNT`, `IPV6_V6ONLY` and the IP
  and IPv6 TTL, TOS and multicast options (also
  source-specific ones and the `MCAST_*` options of RFC 3678), and `LOCAL_PEERCRED` (with one group),
  `LOCAL_PEERPID` and `LOCAL_PEEREPID` of local sockets on a Linux host.  
  Other options fail with `ENOPROTOOPT`.  
  A blocking call waits in the host
  with real threads (`--native`), so only its thread waits.  
  With Unicorn and `--green-threads` the thread gives its turn
  to the others until the descriptor is ready, so a server thread and a client thread in one program work.  
  A write to a closed connection fails with `EPIPE` and sends `SIGPIPE`, unless the socket has `SO_NOSIGPIPE` or
  `send` has `MSG_NOSIGNAL`.  
  Where Darwin differs from Linux: `shutdown` fails with `ENOTCONN` for a side that is shut already (also when the
  peer's end of the stream has arrived) and for a socket without a peer; `getsockopt(SO_ACCEPTCONN)` fails with
  `ENOPROTOOPT`; an accepted socket has `O_NONBLOCK` when the listening socket has it; `select` ignores a
  descriptor that is not open and lies beyond the descriptor table (25 entries, then 50, 100, 200, ...) and fails with
  `EBADF` for one inside it.  
  `getifaddrs`, `if_nametoindex`, `if_indextoname` and `if_nameindex` report the interfaces of the host (their names,
  such as `lo` and `eth0`, too) in the layouts of Darwin: `AF_LINK` with `if_data`, `AF_INET` and `AF_INET6` with the
  scope id of link-local addresses.
- `kqueue`, `kevent` and `kevent64` ([syscalls/kqueue.cpp](../../src/loader/syscalls/kqueue.cpp)), with the filters
  `EVFILT_READ` and `EVFILT_WRITE` (pipes, sockets, terminals and files, with the byte counts in `data` and
  `EV_EOF`), `EVFILT_TIMER` (all units, `NOTE_ABSOLUTE`, periodic timers count the expirations),
  `EVFILT_SIGNAL` (signals sent to the process with `kill`, a timer or from the host, also when blocked or
  ignored; `raise` and `pthread_kill` don't count, as on Darwin), `EVFILT_PROC` with `NOTE_EXIT` and
  `NOTE_EXITSTATUS`, `EVFILT_VNODE` (Linux: inotify, `NOTE_DELETE`, `NOTE_WRITE`, `NOTE_EXTEND`, `NOTE_ATTRIB`,
  `NOTE_LINK`, `NOTE_RENAME`) and `EVFILT_USER`, and the flags `EV_ADD`, `EV_DELETE`, `EV_ENABLE`, `EV_DISABLE`,
  `EV_ONESHOT`, `EV_CLEAR`, `EV_DISPATCH` and `EV_RECEIPT`.  
  Failed changes come back as `EV_ERROR` events, as on
  Darwin.  
  As there, a kqueue takes either `kevent` or `kevent64` (the other fails with `EINVAL`), and it is not
  inherited by `fork`.  
  Missing: the other filters (`EINVAL`), `NOTE_FORK`, `NOTE_EXEC`
  and `NOTE_SIGNAL` of `EVFILT_PROC` (accepted, never reported), `kevent_qos`, and `poll` or `select` on a kqueue
  descriptor (never ready).  
  `EV_CLEAR` on a socket reports again when the byte count grew since the last `kevent`,
  so data that arrives after a read of the same amount is missed.  
  On a pipe any change of the count reports, as
  on Darwin.  
  The `fflags` of `EV_EOF` are 0, not the error of the socket.  
  A listening socket reports 1 in `data`, not the number of
  connections that wait.

## Standard I/O and related functions

- Standard I/O (`FILE`, [libc/stdio/stdio.c](../../src/macho-runtime/libc/stdio/stdio.c) and
  [libc/stdio/stdio-extra.c](../../src/macho-runtime/libc/stdio/stdio-extra.c)), as in the BSD libc of Darwin: a buffer
  per stream, fully buffered for files and pipes, line buffered for a terminal, unbuffered for `stderr`.  
  `exit` and a return from `main` write out the buffers, `_exit` and `abort` don't.  
  The inline `getc`
  and `putc` of `<stdio.h>` work on the same structure.  
  A stream locks itself; `flockfile`,
  `ftrylockfile` and `funlockfile` are recursive, so threads get whole lines from `fprintf`.  
  Besides `fopen` (modes `r`, `w`, `a`, `+`, `b`, `x`, `e`), `fdopen`, `freopen`, `fclose`, `fflush` (also
  `fflush(NULL)` and on input), `setvbuf`, the character, line and block functions, `ungetc` (any number of
  characters), `fseek`, `fseeko`, `ftell`, `ftello`, `fgetpos`, `fsetpos` and `rewind`, there are
  `getline`, `getdelim`, `fgetln`, `tmpfile`, `popen` and `pclose` (the command runs with `/bin/sh -c` of the
  host), `fmemopen`, `open_memstream`, `funopen` (and `fropen`, `fwopen`), `dprintf` and `fpurge`.  
  The wide character functions of `<wchar.h>` are there as well, with their `_l` variants: `fwide`,
  `fgetwc`, `fputwc`, `ungetwc`, `fgetws`, `fputws`, `fgetwln`, the `wprintf` and `wscanf` families and
  `open_wmemstream`.  
  A stream converts with the locale that is current at each call.
- `mach_absolute_time`, `ldexp`, `exp2`, `uuid_unparse`, `getentropy`.
- `iconv` ([libc/locale/iconv.c](../../src/macho-runtime/libc/locale/iconv.c)) with these encodings and the names that macOS
  accepts for them. The `libiconv_*` names exist too.
  - Unicode: UTF-7, UTF-8, UTF-16, UTF-32 (with `LE` and `BE`), UCS-2, UCS-4, WCHAR_T (little endian).
    As on macOS, `UTF-16` and `UTF-32` write a byte order mark and big endian, and read a mark, else
    big endian; `UCS-2` and `UCS-4` are big endian without a mark.
  - ASCII, ISO-8859-1 to -11 and -13 to -16, CP1250 to CP1258, KOI8-R, KOI8-U, CP437, CP850, CP866,
    MacRoman.
  - Japanese: EUC-JP, Shift_JIS, CP932, ISO-2022-JP. Chinese: EUC-CN, GBK, GB18030, Big5, CP950,
    Big5-HKSCS. Korean: EUC-KR, CP949, ISO-2022-KR.
  - `//TRANSLIT` and `//IGNORE` work as on macOS, and like macOS some single byte code sets write a
    similar character for one they lack, without a suffix.
  - Differences from macOS 26: the encoders of BIG5-HKSCS and ISO-2022-KR, which are broken there, work
    here. Three BIG5 codes (C87A, C87C, C8A4) give characters of plane 2. The encoders of ISO-8859-2
    and -3 have no words such as `gal.` for characters they lack. After `E2BIG`, `*outbuf` is always
    behind what was written, which macOS 26 did not do in all cases that were tried. GB18030 has no characters beyond U+FFFF, as on macOS. ISO-2022-JP-1,
    ISO-2022-JP-2, ISO-2022-CN, UTF-8-MAC, EBCDIC and the other encodings of macOS are missing.
  - The tables in [libc/locale/iconv-tables.h](../../src/macho-runtime/libc/locale/iconv-tables.h) are written by
    [tools/gen-iconv-tables.py](../../tools/gen-iconv-tables.py).
- Atomics: the functions of `<libkern/OSAtomic.h>` (`OSAtomic*`, `OSMemoryBarrier`, `OSSpinLock*` and the atomic
  queues; the FIFO queues for macOS).  
  The queues take a lock, so unlike Apple's they are not safe in a signal
  handler.
- `wcscasecmp`, `wcsncasecmp`, `wcpcpy`, `wcpncpy`, `wcstoimax`, `wcstoumax`, `a64l`, `l64a`, and `digittoint`,
  `isascii` and `toascii` as functions.
- `strfmon` and `strfmon_l` (FreeBSD's).
- The vis(3) family: `vis`, `nvis`, `svis`, `snvis`, the `strvis`, `strnvis`, `strsvis` and `strunvis` variants
  and `unvis` (NetBSD's).
- `fmtcheck` and `fparseln`.
- `<search.h>`: `hsearch` (with `hcreate`, `hdestroy`), `lsearch`, `lfind`, `insque`, `remque`, besides the
  `tsearch` family; the red-black trees of `<sys/rbtree.h>` (NetBSD's).
- `psort`, `psort_r`, `psort_b` (in the calling thread), `radixsort` and `sradixsort` (FreeBSD's).
- `err`, `warn` and their relatives, `errc`, `warnc`, `err_set_file`, `err_set_exit` and `err_set_exit_b`.
- `setmode`, `getmode`, `strtofflags`, `fflagstostr`, `getbsize` (FreeBSD's), `devname`, `devname_r`, `getwd`,
  `sranddev`, `user_from_uid` and `group_from_gid`.
- The `cgetent(3)` family of capability files (FreeBSD's; `<file>.db` is not read).
- `dispatch_assert_queue$V2`, `dispatch_assert_queue_not$V2` and `dispatch_queue_create_with_target$V2`, the names
  that newer SDK headers use.
- `vm_copy` and `vm_map` (anonymous memory only, no memory objects).  
  `mach_make_memory_entry` and
  `mach_make_memory_entry_64` fail with `KERN_NOT_SUPPORTED`; on macOS they succeed.
- `mach_msg_server` and `mach_msg_server_once` (not on tvOS and watchOS), with `NDR_record`.
- `pthread_attr_setstackaddr` and `pthread_attr_getstackaddr`.  
  As with `pthread_attr_setstack`, the address is
  kept, but a thread runs on a stack of the runtime.
- `proc_listallpids`, `proc_listchildpids` and `proc_listpgrppids` where the SDK has `<libproc.h>`.  
  The emulator's
  own helper process shows up as a child.
- `getiopolicy_np` and `setiopolicy_np`: the policies are kept, no I/O behaves differently.
- `gethostid` (0), `getdomainname` (empty), `adjtime` (`EPERM`), `sbrk` (a region of its own of 4 MB that does not
  shrink) and `brk` (`ENOMEM`), as for an unprivileged program on macOS 26.
- On Intel macOS also `finite`, `drem`, `gamma` (`tgamma`, as on Darwin), `significand` and `nlist`.
- `inet_network`, `inet_netof`, `inet_lnaof`, `inet_makeaddr`, `inet_net_pton`, `inet_net_ntop` and the IPv6
  option and routing header calls `inet6_opt_*`, `inet6_rth_*` and `inet6_option_*` (FreeBSD's).
- `dbopen` (btree, hash, recno) and the `dbm_*` calls of `<ndbm.h>` (FreeBSD's).
- `asl_*` within one process: messages and queries in memory, output to stderr (`ASL_OPT_STDERR`) and to files
  (`asl_add_log_file`, `asl_add_output_file`).  
  There is no log daemon and no store: a message that goes to no file
  is dropped and `asl_search` finds nothing.
- `mbr_*` without a directory service: a user or group has the UUID that macOS gives one without a directory record,
  names and group members come from the user database of the host, and the calls that need a SID return `ENOENT`.
- `getsectdatafromFramework`, `getsectbynamefromheaderwithswap(_64)` (converts the segment commands and sections
  in place) and `NXCombineCpuSubtypes`.

## Unsupported operations

Stubs that fail like a system without the feature (no abort, the errno values of Darwin):

| Functions                                                      | Result                           |
|----------------------------------------------------------------|----------------------------------|
| `clonefile`, `fsctl`, `kdebug_trace`                           | -1, `ENOTSUP`                    |
| `tcgetattr`, `tcsetattr`                                       | -1, `ENOTTY`                     |

## File descriptors and process state

Guest file descriptors are host descriptors.  
The loader keeps its own at 32768 and above (half of
the host's hard limit when that is lower), which is also the hard limit that the program sees, so
that for the program they are closed.  
On the host, descriptors above 2 always have `FD_CLOEXEC`.  
The loader keeps the flag of the guest (`O_CLOEXEC`, `fcntl` with `F_SETFD`,
`F_GETFD`, `F_DUPFD` and `F_DUPFD_CLOEXEC`, `dup`) and applies it when the guest starts a program.  
The errno values of the host that differ from Darwin (`EAGAIN`, `ENAMETOOLONG`, `ENOTEMPTY`, `ELOOP`,
`EOVERFLOW`, `ENOTSUP`, the socket errors and others) are translated on Linux hosts.  
`unlink` of a directory gives `EPERM`, as on Darwin.  
`st_rdev` of `/dev/null`, `/dev/zero`, `/dev/random`, `/dev/urandom`, `/dev/tty`, `/dev/console`, `/dev/ptmx` and the pseudo
terminals has the major and minor numbers of Darwin (`/dev/null` is 3, 2).

`fork` copies the process in all modes.  
As on macOS, the child has only the thread that called `fork`, no pending
signal, no timer and no kqueue, and the functions of `pthread_atfork` run in both processes.  
The locks of the C library and of the malloc zones are free in the child.  
If another thread was using a [cache of `malloc`](memory.md#memory) at the moment of
the `fork`, this cache and its free blocks are lost in the child, which uses the heap instead.  
The statistics of `malloc` in the child can be off by the calls that were running in other threads.  
`vfork` makes such a copy with Unicorn, and the parent does not wait for the child.

With `--native`:

- `fork` copies the memory that the program has written at once, not page by page on the first write.  
  Creating the child and waiting for it took about 12 ms with 10 MB, 90 ms with 200 MB and 300 ms with 1 GB on a PC,
  and 27 ms, 160 ms and 890 ms on a Dimensity 9000 (both under load).  
  `posix_spawn` and `vfork` copy nothing.
- `vfork` shares the memory with the child until it calls `exec` or `_exit`, and the calling thread of the parent waits
  until then. macOS 26 copies the memory, and the parent does not wait.  
  A program that uses `vfork` as POSIX allows (only
  `exec` or `_exit` in the child) does not notice the difference, only one that changes variables in the child does.  
  `vfork` and `exec` took 2 to 7 ms on the PC and 7 ms on the Dimensity 9000, with 10 MB as with 1 GB.
- `vfork` copies like `fork` with `--green-threads` when the program has more than one thread, in the child of another
  `vfork`, and on a host without `pidfd_open` (Linux before 5.3).
- In the child of `vfork`, `dlopen` and `dlclose` fail until `exec`.
- The CPU time of a child (`wait4`, `getrusage(RUSAGE_CHILDREN)`) includes that of the process that ran its
  program.  
  A child that `SIGKILL` ends reports only that of its loader.
- `fork` fails with `ENOMEM` without memory for the copy, and with `EAGAIN` without processes or descriptors.  
  The parent goes on as before.
- `execve` ends the program with exit status 119 when the host cannot start the file for a reason that the loader does
  not find before (real threads only).  
  It checks the permission, the interpreter of a `#!` line and for a text
  file without one (`ENOEXEC`).
- `shm_nattch` of System V shared memory does not count the child.
