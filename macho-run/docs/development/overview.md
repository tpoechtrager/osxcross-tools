# How it works

```text
 Mach-O program: thin or universal, static or dyld-linked
 armv6, armv7, armv7s, armv7k, arm64, arm64e, arm64_32, x86_64, i386; iOS,
 watchOS, tvOS, visionOS, their simulators, Mac Catalyst, macOS

 $ macho-run [--arch A] [--cpu C] [--native] program [args]
                                       │
                                       ▼
 ┌──────────────────────────── macho-run: loading ─────────────────────────────┐
 │ 1. pick the slice of a universal binary (--arch, --cpu or the host)       │
 │ 2. map the segments of the program                                        │
 │ 3. dyld-linked: map libsystem and the dylibs of /usr/lib and              │
 │    /System/Library that the runtime has (libc++, libz, libresolv,         │
 │    stand-ins), all from build/macho-runtime/<variant>/, and the program's │
 │    own dylibs (@rpath, @loader_path, --lib-dir), each in the program's    │
 │    slice                                                                  │
 │ 4. rebase and bind (opcodes or chained fixups), lazy imports up front;    │
 │    an unresolved import stops here with exit 118                          │
 │ 5. publish images, initializers, TLS and unwind info to the runtime       │
 │ 6. stack with argv and envp (host, plus --env); start in the startup     │
 │    code of the runtime, which runs the initializers and calls main        │
 └─────────────────┬───────────────────────────────────────┬─────────────────┘
                   │ fallback or --unicorn                 │ Linux default or --native
                   ▼                                       ▼
 ┌───────────── Unicorn ─────────────┐   ┌───────────── native ──────────────┐
 │ Emulates the CPU. Runs on any     │   │ Linux only, on the host's own     │
 │ host (Linux or macOS) and runs    │   │ architecture: x86_64 and i386 on  │
 │ every guest architecture above.   │   │ x86_64; arm64, arm64_32 and       │
 │                                   │   │ 32-bit ARM on aarch64.            │
 │ CPU models: 1176, a8, a15, a7,    │   │                                   │
 │ max, haswell and others.          │   │ A helper process (helper32,       │
 │ --check-align checks alignment.   │   │ helper64, helper-x86_64,          │
 │                                   │   │ helper-i386) maps the program     │
 │ Threads take turns on one CPU:    │   │ from shared memfds and runs it on │
 │ each runs N instructions          │   │ the host CPU. seccomp turns each  │
 │ (--slice), then the next one. A   │   │ system call into SIGSYS, and the  │
 │ switch never happens inside the C │   │ handler sends the registers to    │
 │ library. Waits advance the clock. │   │ the loader.                       │
 │ If all threads wait, the program  │   │                                   │
 │ ends with exit 122.               │   │ By default every guest thread     │
 │                                   │   │ runs on its own host thread, so   │
 │                                   │   │ all threads run in parallel on    │
 │                                   │   │ several CPUs. With                │
 │                                   │   │ --green-threads they take turns   │
 │                                   │   │ on one CPU instead, switched by a │
 │                                   │   │ timer.                            │
 └─────────────────┬─────────────────┘   └─────────────────┬─────────────────┘
                   │ svc, syscall, int $0x80               │ SIGSYS
                   └───────────────────┬───────────────────┘
                                       ▼ Darwin system calls and Mach traps
 ┌────────────────────────── macho-run: system calls ──────────────────────────┐
 │ Files: open, read, stat and the rest, with Darwin's struct layouts and    │
 │ errno values.                                                             │
 │ Processes: posix_spawn and exec. A Mach-O program runs through macho-run    │
 │ again; a host program starts directly.                                    │
 │ Memory: mmap of anonymous memory and of files, mprotect, munmap (64-bit   │
 │ programs get up to 188 GB), Mach vm_allocate. Also time and threads.      │
 │ An unsupported call stops the program with exit 120.                      │
 └─────────────────────────────────────┬─────────────────────────────────────┘
                                       ▼
                              Linux or macOS host
```
