# Malloc zones

`malloc_default_zone`, `malloc_create_zone`, `malloc_destroy_zone`, the `malloc_zone_*` calls,
`malloc_set_zone_name`, `malloc_default_purgeable_zone` and the list of registered zones (`malloc_zones`,
`malloc_num_zones`, `malloc_zone_register`, `malloc_zone_unregister`) and `mstats` are in
[libc/malloc/malloc-zone.c](../../src/macho-runtime/libc/malloc/malloc-zone.c).  
All zones of the C library allocate from the one heap, so `free` takes a block of any of them.  
`malloc_zone_from_ptr` therefore names the first registered
zone of the C library for such a block, not the zone it came from, and `malloc_destroy_zone` does not free
the blocks of the zone.  
A zone that the program registers itself (AddressSanitizer registers its own) gets
the calls through its function pointers, and `malloc_size` and `malloc_zone_from_ptr` ask it for pointers
that the heap did not return.  
`malloc_zone_statistics` reports the whole heap for every zone.  
`blocks_in_use` and `size_in_use` are exact while no other thread allocates or frees.  
`max_size_in_use` and `size_allocated` are approximate: they can be too low or too high by what the
[caches of `malloc`](memory.md#memory) hold.  
As in libmalloc, `malloc_zone_register` makes the list read-only
with `mprotect` after it adds a zone.  
Purgeable memory is never purged.  
`aligned_alloc` allocates from
`malloc_default_zone()`, which a dylib can interpose for the calls inside the C library too: under
AddressSanitizer its blocks come from ASan's zone, as on macOS, where ASan's zone is the default zone.  
The order of `malloc_zones` differs from macOS: there ASan's zone is the first one, here the C
library's zone is.

`os_log` and its variants and `asl_log` drop the message: on macOS it goes to the system log, not to stdout or
stderr.  
`os_log_type_enabled` is false for debug messages only, as on macOS 26.

`syslog` drops the message for the same reason.  
With `LOG_PERROR` it also writes it to stderr, in the form of macOS 26.  
`setlogmask` applies to that copy.

`getcontext`, `setcontext`, `makecontext` and `swapcontext` switch the callee-saved registers, the stack and the
signal mask ([libc/thread/ucontext.c](../../src/macho-runtime/libc/thread/ucontext.c)).  
The registers in `uc_mcontext` are not in Darwin's layout.

The user and group databases (`getpwnam`, `getpwuid`, `getpwent`, their `_r` variants, `getgrnam`, `getgrgid`,
`getgrent` and theirs) read `/etc/passwd` and `/etc/group` of the host for every lookup
([libc/user/passwd.c](../../src/macho-runtime/libc/user/passwd.c)), so users of NIS or LDAP are missing.  
`pw_passwd` is `********`
for an account with a login shell and `*` for the others, as macOS shows it, and `gr_passwd` is `*`.  
`initgroups` fails with `EPERM`, and `getusershell` reads `/etc/shells`.

`getmntinfo` lists the mounts of the host (`/proc/self/mounts`, else only `/`) as `statfs` reports them.  
The `getfsent` calls find nothing, as on a Mac without `/etc/fstab`.  
On macOS `x86_64`, `stat`, `lstat`, `fstat`,
`statfs`, `fstatfs` and `getmntinfo` also exist under their plain names, with the structs of 32-bit inode
numbers (`_DARWIN_NO_64_BIT_INODE`).  
`realpath` also exists without `$DARWIN_EXTSN` on every platform.

`wordexp` lets `/bin/sh` of the host expand the words, as Darwin runs its `/bin/sh`.

Other calls that AddressSanitizer wraps: `tsearch`, `tfind`, `tdelete` and `twalk`
([libc/stdlib/tsearch.c](../../src/macho-runtime/libc/stdlib/tsearch.c)); `waitid` (through `waitpid`, so without `WNOWAIT`);
`sigwait`; `times` and `ftime`; `tempnam`; `ttyname` and `ttyname_r` (the name of the host's terminal);
`getpass` (without turning off the echo); the Ethernet address calls with `/etc/ethers` of the host
([libc/net/network-databases.c](../../src/macho-runtime/libc/net/network-databases.c)).  
`getutxent` and the other utmpx
calls and `gethostent` find no entries; `if_indextoname` fails with `ENXIO`, and `mlockall` and
`munlockall` with `ENOSYS`, as on macOS 26.  
For the ASan runtime of Xcode's clang: `sandbox_check` allows
everything, `_dyld_get_image_uuid` gives the `LC_UUID` of a loaded image, and `pthread_atfork` registers
handlers that `fork` runs.

`daemon` forks as `fork` does (also with `--native`), and the first process leaves with `_exit(0)`.  
`readpassphrase` cannot switch off the echo of the user's terminal (nor of `/dev/tty`), like `getpass`.

The quality of service classes of macOS (`pthread_set_qos_class_self_np` and the other `qos` calls) are stored and
answered, nothing schedules by them; a thread without a requested class has `QOS_CLASS_DEFAULT`.  
`dlopen_preflight` loads and binds as `dlopen` would and unmaps again, without running initializers.

`aio_*` and `lio_listio` ([libc/io/aio.c](../../src/macho-runtime/libc/io/aio.c)) run `pread`, `pwrite` and `fsync` on up to four
threads of the program.  
A refused request (a pipe, a socket, a bad descriptor or
argument) fails with `EAGAIN` and a failed one returns 0 from `aio_return`, as on macOS 26.  
A completion is notified with `SIGEV_SIGNAL` only, and the signal carries no `sigev_value`.

The `notify_*` calls of `<notify.h>` ([libc/log/notify.c](../../src/macho-runtime/libc/log/notify.c)) work within one process:
`notify_post` reaches only the registrations of the process itself, not other processes, and the system posts nothing.
