# macho-run

`macho-run` runs Mach-O command-line programs on Linux.

It supports two modes:
- **[Native mode](docs/using/native-mode.md)** is the default when the program can run on the host CPU.
- **[Unicorn](docs/using/unicorn.md)** emulates the CPU when a program cannot run natively.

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
- [Building](#building)
- [Running a program](#running-a-program)
- [Compiling a first test](#compiling-a-first-test)
- [Documentation](#documentation)
- [License](#license)

## What it can run

The loader accepts thin and universal binaries for these architectures.

- 32-bit `ARM`: `armv6`, `armv7`, `armv7s` and `armv7k`
- 64-bit `ARM`: `arm64`, `arm64e` and `arm64_32` (32-bit pointers)
- Intel: `i386` and `x86_64`

All of these architectures can run natively with a compatible CPU and kernel.  
Native `arm64` execution needs an `aarch64` CPU (ARMv8.0 or later). ARMv8.4 or later is [recommended](docs/using/native-mode.md#cpu-requirements).

Examples of programs that run in `macho-run` include

- [Xcode command-line tools](docs/using/xcode-tools.md), including `clang`, `ld`, `otool` and `dsymutil`
- [Compiler test programs](docs/using/compiler-testing.md), including GCC's C torture tests and C++ ABI tests.  
  `macho-run` was used extensively to port our [GCC fork](https://github.com/tpoechtrager/gcc-apple-platforms)
  to `arm64_32`, `armv7`, `armv7k`, `armv7s` and `armv6`.
- Command-line programs you compile yourself, such as the [first test below](#compiling-a-first-test)

The runtime provides a subset of the system libraries.  
Apps that require UIKit won't run.

## Building

### Dependencies

- An SDK for each platform you want to use (see [Build](#build))

<!-- Separate lists, so that only the SDK has a gap. -->

- `bash` with `wait -n`, `git`, `make`, `cmake`, `python3` and a C++14 compiler
- `clang`, `clang++` and `llvm-ar` from a recent LLVM release in your `PATH`  
  (Clang 10 for the loader and the helpers, Clang 16 for the runtimes, Clang 21 for arm64e)
- Optional: `pkg-config` and `unicorn`

On Debian and Ubuntu, install the packages with

```sh
sudo apt update
sudo apt install build-essential git cmake python3 clang llvm \
  libxml2-dev uuid-dev zlib1g-dev
sudo apt install pkg-config libunicorn-dev  # optional
```

### Build

- **SDKs:** Put the [SDKs](docs/building/sdks.md) you want to use in `sdks/`, extracted or as a tarball.

  For macOS programs, you can use the [OSXCross Open SDK](https://github.com/tpoechtrager/osxcross-open-sdk), for example.  
  Use the full SDK (`MacOSX26.5-open-sdk-*.tar.xz`) for `x86_64` and `arm64`.  
  For `i386`, use the core SDK of macOS 10.13 (`MacOSX10.13-open-core-sdk-*.tar.xz`).

  For other platforms, you can use our [xc-sdk-gen](../xc-sdk-gen/README.md) utility to extract the SDKs from Xcode.  
  It can also extract macOS SDKs from Xcode and the Command Line Tools.

- **Clang:** Use a released version of Clang, not one built from LLVM's development branch.  
  The build downloads the source code of LLVM's libraries, such as libunwind, for exactly that version  
  (libc++ of LLVM 18.1.8 for Clang older than 18).

- **Unicorn:** If no suitable version of Unicorn is installed, the first build downloads and builds it.

Then run

```sh
make -j"$(nproc)"
```

Add `CORE=1` for a smaller build without [Foundation and libraries such as curl](docs/development/linking.md).  
See the [setup guide](docs/building/setup.md) for details.

## Running a program

```sh
./macho-run ./program
```

`macho-run` runs a compatible slice natively and falls back to Unicorn when needed.  
Use `--unicorn` to force emulation or `--native` to require native execution.  
See [native mode and CPU requirements](docs/using/native-mode.md).

The program inherits the host environment.  
Use `--env NAME=value` to add or replace a variable.  
With `--clean-env`, the program gets only the variables set by `--env`.

## Compiling a first test

This test needs an iPhoneOS SDK with `arm64` support in `sdks/`.  
After `make`, compile and run it with

```sh
export MACHO_RUN_ARCH=arm64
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
| [docs/building/setup.md](docs/building/setup.md) | Dependencies, downloads and a first `arm64` test. |
| [docs/building/releases.md](docs/building/releases.md) | Build and install Linux packages, and check kernel requirements. |
| [docs/building/sdks.md](docs/building/sdks.md) | SDK selection and supported architecture combinations. |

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
| [docs/using/limits.md](docs/using/limits.md) | Known limits of the runtime and native mode. |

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
| [docs/development/targets.md](docs/development/targets.md) | Make targets, runtimes and tests. |
| [docs/development/contributing.md](docs/development/contributing.md) | Source tree and development workflow. |
| [docs/development/licenses.md](docs/development/licenses.md) | Licenses, credits and third-party code. |

## License

`macho-run` uses GPL-2.0-or-later and the runtime uses the MIT license.  
See the [license details and credits](docs/development/licenses.md) for third-party components.
