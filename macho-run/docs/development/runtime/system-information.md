# System information

Programs ask for the OS version, the CPU and the memory with `sysctl`, `uname`, `host_info` and similar functions.  
Some answers come from the host, others have to look like an Apple system.

- [Where the values come from](#where-the-values-come-from)
- [OS version](#os-version)
- [Processes and threads](#processes-and-threads)

## Where the values come from

[sysctl.c](../../../src/macho-runtime/libc/system/sysctl.c) contains a table with all `sysctl` names and their types.  
Values that depend on the host come from [system-info.cpp](../../../src/loader/syscalls/system/system-info.cpp) in the loader.

| Value | Source |
|---|---|
| Number of CPUs | the CPUs that the loader may use, or 1 with green threads |
| CPU features (`hw.optional`, `machdep.cpu`) | the host in native mode, the CPU model under Unicorn |
| Memory, caches, load, boot time | the host |
| Page size | the page size of the program, 16 KB or 4 KB |
| `hw.machine`, `hw.cputype` | the architecture of the program |
| `hw.model` | a fixed name for each platform |
| `kern.osrelease`, `kern.osproductversion` | the [OS version](#os-version) |

An unknown name fails with `ENOENT`, as on macOS.  
To add a value, extend the table. If it comes from the host, also change `system-info.cpp`,  
`cpu-info.cpp` or `memory-info.cpp`  
and [mrun-sysinfo.h](../../../src/macho-runtime/include/mrun-sysinfo.h), which both sides include.

`mach_timebase_info` returns 125/3 on arm64, as on Apple silicon, and 1/1 on the other architectures.

## OS version

macOS programs see macOS 26.0. Set `MACHO_RUN_OS_VERSION` to change it:

```sh
MACHO_RUN_OS_VERSION=15.5 ./macho-run ./program
```

The loader reads this variable from its own environment, not from `--env`.  
Programs for other platforms see the version of the SDK that the runtime was built with.

The version appears in several places, which all have to agree:

- `sysctl` and `uname`, where the Darwin version is calculated from it (macOS 15.5 is Darwin 24.5.0)
- `@available` in Objective-C and `__builtin_available` in C
- `/System/Library/CoreServices/SystemVersion.plist`

[system-version.cpp](../../../src/loader/syscalls/system/system-version.cpp) creates the plist for macOS programs.  
The file only exists for functions that open exactly this path. It does not appear in a directory listing.

`/System/Library/Frameworks` exists as well if a program asks for exactly this path, because `ld` warns without it.  
It is the directory of the runtime, so a listing shows the files there.

The default is `MRUN_MACOS_VERSION` in `mrun-sysinfo.h`.

## Processes and threads

Information about processes comes from `/proc` of the host  
([libproc.c](../../../src/macho-runtime/libc/process/libproc.c)).  
`task_info` describes the process that runs the program, which is the native helper in native mode.

`thread_suspend`, `thread_get_state` and similar functions work for all threads of the program.  
If a program suspends all of its threads, it hangs until `--timeout`.  
With green threads, the loader reports a deadlock.
