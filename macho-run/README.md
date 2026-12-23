# macho-run

`macho-run` runs Mach-O command-line programs on Linux and macOS.

It supports two modes:
- **[Native mode](docs/using/native-mode.md)** is the default on Linux when the program can run on the host CPU.
- **[Unicorn](docs/using/unicorn.md)** emulates the CPU on macOS and when a program cannot run natively on Linux.

`macho-run` runs binaries for the following platforms:

- macOS
- Mac Catalyst
- iOS (device and simulator)
- iPadOS (device and simulator)
- tvOS (device and simulator)
- watchOS (device and simulator)
- visionOS (device and simulator)

## Contents

- [What it can run](#what-it-can-run)
- [Building on Linux](#building-on-linux)
- [Running a program](#running-a-program)
- [Compiling a first test](#compiling-a-first-test)
- [Documentation](#documentation)
- [License](#license)

## What it can run

The loader accepts thin and universal binaries for these architectures.

- 32-bit `ARM`: `armv6`, `armv7`, `armv7s` and `armv7k`
- 64-bit `ARM`: `arm64`, `arm64e` and `arm64_32` (32-bit pointers)
- Intel: `i386` and `x86_64`

All of these architectures can run natively on Linux with a compatible CPU and kernel.  
Native `arm64` execution needs an `aarch64` CPU (ARMv8.0 or later). ARMv8.4 or later is recommended.

Examples of programs that run in `macho-run` include

- [Compiler test programs](docs/using/compiler-testing.md), including GCC's C torture tests and C++ ABI tests
- Command-line programs you compile yourself, such as the [first test below](#compiling-a-first-test)
- [Xcode command-line tools](docs/using/xcode-tools.md), including `clang`, `ld`, `nm` and `clang-format`

The runtime provides a subset of the system libraries.  
Apps that require UIKit won't run.

**Only run programs you trust.**  
They can read and write your files and start programs
on the host with your privileges, even under emulation.

## Building on Linux

You need `bash` with `wait -n`, `git`, `make`, `cmake`, `python3` and a C++14 compiler.  
Put `clang`, `clang++` and `llvm-ar` from a recent LLVM release in your `PATH`.  
Building the bundled version of `unicorn` also requires `libatomic`.

On Debian and Ubuntu, install the build dependencies with

```sh
sudo apt update
sudo apt install build-essential git cmake python3 clang llvm lld \
  libxml2-dev uuid-dev zlib1g-dev
```

Use a released version of `clang`.  
The first build downloads runtime sources and, if needed, Unicorn and linker tools.  
See the [Linux setup](docs/building/linux.md) for details or
follow the [macOS instructions](docs/building/macos.md).

```sh
make -j"$(getconf _NPROCESSORS_ONLN)" loader
```

## Running a program

Dynamically linked programs need a runtime for their target platform and architecture.  
On Linux, put the [matching SDK](docs/building/sdks.md) in `sdks/` and run `make rt` before starting the program.  
On macOS, follow the [runtime setup instructions](docs/building/macos.md).

```sh
./macho-run ./program
```

On Linux, `macho-run` runs a compatible slice natively and falls back to Unicorn when needed.  
Build the native helpers with `make helpers` if you built only the loader.  
Use `--unicorn` to force emulation or `--native` to require native execution.  
See [native mode and CPU requirements](docs/using/native-mode.md).

The program inherits the host environment.  
Use `--env NAME=value` to add or replace a variable.  
With `--clean-env`, the program gets only the variables set by `--env`.

## Compiling a first test

Put an unpacked iPhoneOS SDK with `arm64` support in `sdks/` or create a symbolic link there.  
Build the runtime, then compile and run the included test.

```sh
export EMU_ARCH=arm64
src/macho-runtime/build.sh

tests/clang-ref -O2 -c tests/selftest/print.c -o tmp/print.o
tests/link-static -o tmp/print tmp/print.o
./macho-run --clean-env --env TEST=1 tmp/print hello
```

The first line should read `argc=2 argv1=hello env=TEST=1`.  
The last line, `atexit`, comes from
a handler that [print.c](tests/selftest/print.c) registers before it calls `printf`.

To try your own code, replace `tests/selftest/print.c` with your source file.

## Documentation

### Building

| Guide | Covers |
|---|---|
| [docs/building/linux.md](docs/building/linux.md) | Linux dependencies, downloads and a first `arm64` test. |
| [docs/building/releases.md](docs/building/releases.md) | Build and install Linux packages, and check kernel requirements. |
| [docs/building/macos.md](docs/building/macos.md) | Host setup and restrictions on macOS. |
| [docs/building/sdks.md](docs/building/sdks.md) | SDK selection and supported architecture combinations. |
| [docs/building/targets.md](docs/building/targets.md) | Make targets, runtimes and tests. |

### Running programs

| Guide | Covers |
|---|---|
| [docs/using/xcode-tools.md](docs/using/xcode-tools.md) | Using Clang, ld and other tools from Xcode. |
| [docs/using/native-mode.md](docs/using/native-mode.md) | When programs run natively, and which CPU they need. |
| [docs/using/unicorn.md](docs/using/unicorn.md) | Running programs for another architecture, and the limits of emulation. |
| [docs/using/binfmt.md](docs/using/binfmt.md) | Starting Mach-O files without `macho-run` in front. |
| [docs/using/debugging.md](docs/using/debugging.md) | Tracing execution and attaching LLDB or GDB. |
| [docs/using/sanitizers.md](docs/using/sanitizers.md) | Finding undefined behavior and memory errors. |
| [docs/using/compiler-testing.md](docs/using/compiler-testing.md) | Comparing compiler output and running test suites. |
| [docs/using/limits.md](docs/using/limits.md) | Known limits of the runtime, native mode and macOS hosts. |

### Development

| Guide | Covers |
|---|---|
| [docs/development/overview.md](docs/development/overview.md) | How the loader, CPU and runtime fit together. |
| [docs/development/loader.md](docs/development/loader.md) | Image loading, CPU backends and system calls. |
| [docs/development/native-mode.md](docs/development/native-mode.md) | Mode selection, emulated instructions and binfmt_misc entries. |
| [docs/development/linking.md](docs/development/linking.md) | Dynamic linking, optional libraries and C++ exceptions. |
| [docs/development/frameworks.md](docs/development/frameworks.md) | Objective-C, CoreFoundation and Foundation. |
| [docs/development/processes.md](docs/development/processes.md) | Child processes, terminals, file attributes and mounts. |
| [docs/development/architectures.md](docs/development/architectures.md) | Universal binaries and `arm64e` pointer authentication. |
| [docs/development/threads.md](docs/development/threads.md) | Thread scheduling, clocks and CPU counts. |
| [docs/development/system.md](docs/development/system.md) | System queries, OS versions and Mach messages. |
| [docs/development/signals.md](docs/development/signals.md) | Signal delivery and handlers. |
| [docs/development/memory.md](docs/development/memory.md) | Memory mappings and address layout. |
| [docs/development/libc.md](docs/development/libc.md) | C library behavior and coverage. |
| [docs/development/libraries.md](docs/development/libraries.md) | Files, math, regular expressions, dispatch and backtraces. |
| [docs/development/locales.md](docs/development/locales.md) | Locales and wide characters. |
| [docs/development/malloc.md](docs/development/malloc.md) | Allocation and malloc zones. |
| [docs/development/contributing.md](docs/development/contributing.md) | Source tree and development workflow. |
| [docs/development/licenses.md](docs/development/licenses.md) | Licenses, credits and third-party code. |

## License

`macho-run` uses GPL-2.0-or-later and the runtime uses the MIT license.  
See the [license details and credits](docs/development/licenses.md) for third-party components.
