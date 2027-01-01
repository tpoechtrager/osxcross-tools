# macho-run

`macho-run` runs Mach-O command-line programs on Linux.

It supports two modes:
- **[Native mode](docs/using/native-mode.md)** is the default when the program can run on the host CPU.
- **Emulation** is used when a program cannot run natively:
  - **[dynarmic](docs/development/loader/dynarmic.md)** runs `arm64` programs on `x86_64` hosts. It is the default there because it is much faster than Unicorn.  
    dynarmic itself is still in development, so it is marked as experimental.
  - **[Unicorn](docs/using/unicorn.md)** runs everything else.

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
- [Finding bugs with sanitizers](#finding-bugs-with-sanitizers)
- [Compiling a first test](#compiling-a-first-test)
- [Documentation](#documentation)
- [License](#license)

## What it can run

The loader accepts thin and universal binaries for these architectures.

- 32-bit `ARM`: `armv6`, `armv7`, `armv7s` and `armv7k`
- 64-bit `ARM`: `arm64`, `arm64e` and `arm64_32` (32-bit pointers)
- Intel: `i386` and `x86_64`

All of these architectures can run natively with a compatible CPU and Linux kernel.  
Native `arm64` execution needs an `aarch64` CPU (ARMv8.0 or later). ARMv8.4 or later is [recommended](docs/using/native-mode.md#cpu-requirements).

Examples of programs that run in `macho-run` include

- [Xcode command-line tools](docs/using/xcode-tools.md), including `clang`, `ld`, `otool` and `dsymutil`
- [GCC's test suites](docs/development/gcc-tests.md), including the C torture tests and C++ ABI tests.  
  `macho-run` was used extensively to port our [GCC fork](https://github.com/tpoechtrager/gcc-apple-platforms)
  to `arm64_32`, `armv7`, `armv7k`, `armv7s` and `armv6`.
- Command-line programs for macOS, such as python, node, go, cmake and ripgrep
- Command-line programs you compile yourself, such as the [first test below](#compiling-a-first-test)

See the [list of tested programs](docs/using/tested-programs.md) for more.

The runtime provides a subset of the system libraries.  
Apps that require UIKit won't run.

## Building

### Dependencies

- An SDK for each platform you want to use (see [Build](#build))

<!-- Separate lists, so that only the SDK has a gap. -->

- `bash` with `wait -n`, `git`, `make`, `cmake`, `python3` and a C++14 compiler
- Clang and the LLVM tools (`llvm-ar`, `llvm-nm` and others) from a recent LLVM release in your `PATH`  
  (Clang 10 for the loader and the helpers, Clang 16 for the runtimes, Clang 21 for arm64e)
- Optional: `pkg-config` and `unicorn`
- For dynarmic, which is built on `x86_64` Linux: a compiler with C++20 (Clang 18 or later), and about 190 MB of disk  
  space for the headers of Boost if the system has none. `DYNARMIC=0` builds without it.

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

  The SDKs for other platforms, such as iOS, are part of Xcode.  
  You can extract them with our [xc-sdk-gen](../xc-sdk-gen/README.md) utility.  
  If you prefer Apple's macOS SDK to the Open SDK, the smaller Command Line Tools download is enough.

- **Clang:** Use a released version of Clang, not one built from LLVM's development branch.  
  The build downloads the source code of LLVM's libraries, such as libunwind, for exactly that version.

- **Unicorn:** If no suitable version of Unicorn is installed, the first build downloads and builds it.

- **dynarmic:** On `x86_64` Linux, the build includes it, and it runs `arm64`, `arm64e` and `arm64_32` programs.  
  Add `DYNARMIC=0` to the command below to leave it out.

Then run

```sh
make -j"$(nproc)"
```

Add `CORE=1` for a smaller build without [Foundation and libraries such as curl](docs/development/runtime/dylibs.md#optional-libraries).  
See the [setup guide](docs/building/setup.md) for details.

## Running a program

```sh
./macho-run ./program
```

`macho-run` runs a compatible slice natively and emulates the CPU when needed.  
Use `--unicorn` to force emulation or `--native` to require native execution.  
See [native mode and CPU requirements](docs/using/native-mode.md).

The program inherits the host environment.  
Use `--env NAME=value` to add or replace a variable.  
With `--clean-env`, the program gets only the variables set by `--env`.

`./macho-run --version` prints the commit and the date of the build, and the versions of Unicorn and dynarmic.

## Finding bugs with sanitizers

`macho-run` runs programs built with Clang's sanitizers, so you can check macOS code on Linux  
for memory errors, leaks, undefined behavior and data races.  
Here, `overflow.c` writes behind the end of an array:

```sh
x86_64-apple-darwinXX-clang -g -fsanitize=address overflow.c -o overflow
./macho-run ./overflow
```

The report names the error and the line that caused it (shortened):

```text
ERROR: AddressSanitizer: heap-buffer-overflow on address 0x602000000020
WRITE of size 4 at 0x602000000020 thread T0
    #0 0x0001000006d7 in main overflow.c:5:13
```

See [Sanitizers](docs/using/sanitizers.md) for the setup, more examples and limits.

## Compiling a first test

This test needs an iPhoneOS SDK with `arm64` support in `sdks/`.  
After `make`, compile and run it with

```sh
export MACHO_RUN_ARCH=arm64
tests/clang-ref -O2 tests/selftest/print.c -o tmp/print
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
| [docs/building/setup.md](docs/building/setup.md) | Building step by step, up to a first program. |
| [docs/building/releases.md](docs/building/releases.md) | Installing and building the Linux packages. |
| [docs/building/sdks.md](docs/building/sdks.md) | Where to get an SDK, and which platforms and architectures work. |

### Running programs

| Guide | Covers |
|---|---|
| [docs/using/tested-programs.md](docs/using/tested-programs.md) | Which macOS programs work, and which do not. |
| [docs/using/xcode-tools.md](docs/using/xcode-tools.md) | Using Clang, ld and other tools from Xcode. |
| [docs/using/native-mode.md](docs/using/native-mode.md) | When programs run natively, and which CPU they need. |
| [docs/using/unicorn.md](docs/using/unicorn.md) | Running programs for another architecture, and CPU models. |
| [docs/using/binfmt.md](docs/using/binfmt.md) | Starting Mach-O files without `macho-run` in front. |
| [docs/using/debugging.md](docs/using/debugging.md) | Tracing execution and attaching LLDB or GDB. |
| [docs/using/sanitizers.md](docs/using/sanitizers.md) | Finding memory errors, leaks, undefined behavior and data races. |
| [docs/using/limits.md](docs/using/limits.md) | What does not work, in general, in native mode and under Unicorn. |

### Development

| Guide | Covers |
|---|---|
| [docs/development/overview.md](docs/development/overview.md) | How `macho-run` works, the source tree and a list of all development pages. |
| [docs/development/making-changes.md](docs/development/making-changes.md) | Adding functions, system calls, libraries and tests. |
| [docs/development/differences.md](docs/development/differences.md) | What a program can notice compared with macOS. |
| [docs/development/licenses.md](docs/development/licenses.md) | Licenses, credits and third-party code. |

## License

`macho-run` uses GPL-2.0-or-later and the runtime uses the MIT license.  
See the [license details and credits](docs/development/licenses.md) for third-party components.
