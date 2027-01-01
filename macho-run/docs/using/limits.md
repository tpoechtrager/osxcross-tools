# Known limits

## General

- **C library:** some functions of the macOS C library are missing.  
  Others behave slightly differently, see [Differences from macOS](../development/differences.md).
- **Threads:** a 64-bit program can run up to 4096 threads at the same time, a 32-bit program fewer than 2000.  
  `pthread_cancel` does not interrupt a thread that waits in a system call such as `read`.  
  `__thread` variables do not work in `armv6`, `armv7` and `armv7s` programs.
- **Dylibs:** a program can load up to 254 dylibs.  
  With more, `macho-run` prints a warning, and the program may not work correctly.
- **Memory mappings:** Linux allows a process 65530 mappings (`vm.max_map_count`), and every range of pages with its own  
  protection needs one. Above this limit, `mmap` and `mprotect` fail with `ENOMEM`, and `macho-run` prints a warning.  
  Unicorn only needs one for each `mmap`.
- **Certificates:** `Security.framework` checks TLS certificates against the CA certificates of the host.  
  It does not check whether a certificate has been revoked.  
  Without the optional library `security`, for example after `make CORE=1`, it rejects every certificate.
- **`arm64e`:** pointer signatures are only checked under Unicorn, and only in macOS programs.  
  Everywhere else, `arm64e` programs run without these checks.
- **Programs started by the host:** a macOS program that a shell of the host or another Linux program starts  
  needs [binfmt_misc](binfmt.md). Without it, the shell reports `Exec format error`.
- **Long arguments:** a Linux host limits one argument or environment variable to 32 pages (128 KiB with  
  4 KiB pages), and all of them together to a quarter of the stack limit (`ulimit -s`),  
  at least 128 KiB and at most 6 MiB.  
  Above these limits `execve` and `posix_spawn` fail with `E2BIG`, although macOS allows up to 1 MiB.
- **`POSIX_SPAWN_SETEXEC`:** a call that fails leaves the descriptors, the working directory and the process  
  group as they were, as on macOS. If `execve` of the host fails after all checks have passed, they are already  
  changed. An open action drops the `fcntl` locks that the process holds on its file, even when the call fails.  
  So can a `dup2` action that is followed by the open of a FIFO.

## Native mode

- **Open files:** `macho-run` keeps half of the hard limit (`ulimit -Hn`) for itself and needs up to two descriptors for  
  each thread of the program. A hard limit below about 100 is too low for programs with many threads, such as `ld`.  
  A low soft limit (`ulimit -Sn`) only counts for the program itself, as on macOS.
- **32-bit ARM programs** need a CPU with 32-bit support (AArch32).  
  A 64-bit kernel also needs `CONFIG_COMPAT`. It is enough if some of the CPU cores support AArch32.
- **`i386`, `armv6` and `armv7` programs without PIE** are loaded at a fixed low address.  
  If `vm.mmap_min_addr` is higher than this address, `macho-run` uses Unicorn instead.

- **Unaligned exclusive accesses** (`arm64`): where the CPU faults on them, the helper emulates them.  
  It does not see a `clrex` or an aligned exclusive load in between, so the next unaligned `stxr`  
  to the same address can still succeed if the value there is unchanged.

## Unicorn

- **`x86_64h`** programs do not run, because Unicorn lacks AVX.
- **Threads** take turns on one CPU of the host.
- **Reads across a page border:** with an installed Unicorn, an unaligned read that starts in a page with  
  read access and ends in one without succeeds instead of faulting.  
  The Unicorn that the build compiles has a fix for it (`make UNICORN_SYSTEM=0`).
- **Atomic accesses that are not aligned** end an `arm64` program with an alignment fault.  
  Apple's CPUs, native mode and dynarmic allow them inside a block of 16 bytes.
- **Unaligned memory accesses** that crash on a real CPU can go unnoticed on `ARM` and with `movaps` on `x86_64`.  
  `--check-align` finds some of them, but only in 32-bit `ARM` programs.
