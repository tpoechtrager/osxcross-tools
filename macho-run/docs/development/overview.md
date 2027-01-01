# Overview

`macho-run` runs Mach-O programs on Linux. This page explains its parts and where to find them.  
Read it first if you want to change something.

## The three parts

- **The loader** (`src/loader`, C++14) reads the program, loads its dylibs and handles its system calls.
- **The CPU backend** runs the code of the program. There are two of them:
  - In native mode, the program runs on the host CPU, inside a small process called the native helper  
    (`src/native-runner`, C and assembly).
  - Otherwise, Unicorn emulates the CPU.
- **The runtime** (`src/macho-runtime`, mostly C) takes the place of the libraries of macOS.  
  It contains the C library, libdispatch, an Objective-C runtime and several dylibs.  
  There is one variant for each architecture and platform, for example `arm64-macos`.

```text
            macho-run program
                   │
                   ▼
    ┌─────────────────────────────┐
    │ Loader                      │
    │ select the slice and mode,  │
    │ map images, bind imports    │
    └──────────────┬──────────────┘
                   ▼
    ┌─────────────────────────────┐
    │ Program + runtime           │
    │ on the CPU (native helper)  │
    │ or in Unicorn               │
    └──────────────┬──────────────┘
                   │ system call
                   ▼
    ┌─────────────────────────────┐
    │ Loader                      │
    │ translate the call to Linux │
    │ and the result to Darwin    │
    └──────────────┬──────────────┘
                   ▼
              Linux kernel
```

## Loader or runtime?

A function of macOS can be implemented in the loader, in the runtime or in both.  
The runtime is the better place if it can do the work alone.  
Code there runs at full speed in native mode, and a call to the loader costs a signal and two messages.

The loader is needed for everything that involves the host, such as files, processes and memory mappings,  
and for the images.

The two talk through [system calls](loader/system-calls.md). Many of them are private and do not exist on macOS.  
A program that makes system calls directly, without the C library, can therefore only use the basic ones.

## Terms

- **Program:** the Mach-O program that `macho-run` runs. Some names in the source call it the guest.
- **Host:** the Linux system.
- **Image:** a Mach-O file in memory, which is the program or a dylib.
- **Real threads and green threads:** two ways to run [threads](loader/threads.md).
- **`mrun_` and `MRUN_`:** the prefix of internal functions and macros.

## Source tree

| Directory | Content |
|---|---|
| `src/loader` | `main.cpp`; the directories below are the parts of the loader |
| `src/loader/support` | helpers without knowledge of macOS: bytes, paths, the loader's own descriptors, terminals |
| `src/loader/guest` | Darwin's numbers and layouts: architectures, address space, system call numbers, errors, flags |
| `src/loader/cpu` | the interface of the CPU backends, `native/`, `unicorn/` and `dynarmic/` |
| `src/loader/macho` | Mach-O files, dylibs, `dlopen` |
| `src/loader/core` | the program run, green threads, the calls that wait |
| `src/loader/signals` | signals and timers of the program |
| `src/loader/syscalls` | system calls |
| `src/loader/debugger` | the stub for LLDB and GDB (`--gdb`) |
| `src/loader/driver` | options and mode selection |
| `src/native-runner` | the native helper and the emulated arm64 instructions |
| `src/macho-runtime` | the runtime and its build scripts |
| `tests` | self-tests and scripts for other test suites |
| `tools` | packages, SDK archives, binfmt_misc, table generators |

The directories of the loader are layers, in the order of the table from `support` to `driver`.  
A file includes headers of its own directory and of the ones above it.  
`core`, `signals`, `syscalls` and `debugger` need each other: the order holds for their headers,  
and their `.cpp` files may include all four. `check_coding_style.sh` checks this.

Each file starts with a comment on what is in it. In most cases, the header of a directory also  
says which file does what.

Generated files are in `build/` (the result) and `tmp/` (downloads, logs and test output).

## All pages

General:

- [From the command line to main](program-start.md): what happens before the program runs.
- [Making changes](making-changes.md): how to add functions, system calls, libraries and tests.
- [Debugging the loader](debugging-the-loader.md): how to find an error in `macho-run` itself.
- [Make targets](targets.md): what `make` builds, and the build options.
- [Tests](testing.md): how to run the tests and add new ones.
- [Sanitizer tests](sanitizer-tests.md): how the reports are compared with macOS.
- [Testing GCC](gcc-tests.md): how to run the test suites of GCC.
- [Differences from macOS](differences.md): what a program can notice.
- [Licenses](licenses.md): licenses, credits and code from other projects.

Loader:

- [Loading images](loader/images.md): slices, dylib search, binding, `dlopen`.
- [System calls](loader/system-calls.md): how a call is handled, and how to add one.
- [Memory](loader/memory.md): address space and mappings.
- [Threads](loader/threads.md): real and green threads, clocks, locks.
- [Signals](loader/signals.md): when and how handlers run.
- [Processes](loader/processes.md): starting programs, `fork`, `vfork`, terminals.
- [Native mode](loader/native-mode.md): mode selection, the native helper, emulated instructions.
- [Pointer authentication](loader/pointer-authentication.md): signed pointers of arm64e programs.
- [Debugger support](loader/debugger-support.md): the GDB remote protocol of `--gdb`.
- [dynarmic](loader/dynarmic.md): the default emulator for arm64 and arm64_32 programs on x86_64 Linux hosts.
- [binfmt_misc](loader/binfmt-misc.md): the entries that let Linux start Mach-O files directly.

Runtime:

- [C library](runtime/c-library.md): structure, build rules, locks, heap.
- [Dylibs of the runtime](runtime/dylibs.md): libc++, libstdc++, optional libraries, stand-ins.
- [Objective-C and frameworks](runtime/frameworks.md): Objective-C, CoreFoundation and Foundation.
- [libdispatch](runtime/libdispatch.md): how it is built and what is different.
- [Mach messages](runtime/mach-messages.md): ports and messages, also between processes.
- [System information](runtime/system-information.md): `sysctl`, OS version, processes.
- [Locales](runtime/locales.md): locale data, encodings, generated tables.
