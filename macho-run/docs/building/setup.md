# Building macho-run

This page explains the build on Linux step by step and ends with a first program.

- [1. Install the dependencies](#1-install-the-dependencies)
- [2. Add an SDK](#2-add-an-sdk)
- [3. Build](#3-build)
- [4. Run a first program](#4-run-a-first-program)
- [Choosing Unicorn](#choosing-unicorn)
- [Choosing the linker](#choosing-the-linker)
- [Common problems](#common-problems)

## 1. Install the dependencies

On Debian and Ubuntu:

```sh
sudo apt update
sudo apt install build-essential git cmake python3 clang llvm \
  libxml2-dev uuid-dev zlib1g-dev
sudo apt install pkg-config libunicorn-dev  # optional
```

On other systems, install these programs:

- `bash`, `git`, `make`, `cmake` and `python3`
- a C++14 compiler
- Clang and the LLVM tools (`llvm-ar`, `llvm-nm`, `llvm-objcopy` and others) of the same version
- `libatomic`, if the build has to [compile Unicorn](#choosing-unicorn)

Different parts need different versions of Clang:

| Part | Clang |
|---|---|
| loader and native helpers | 10 or later |
| dynarmic (`x86_64` only) | 18 or later |
| runtimes | 16 or later |
| `arm64e` runtime (optional) | 21 or later |

You can run `arm64e` programs without the `arm64e` runtime.  
It is only needed if you want Unicorn to check their [signed pointers](../development/loader/pointer-authentication.md).  
If your Clang is too old for it, the build skips it.

On `x86_64`, the loader includes [dynarmic](../development/loader/dynarmic.md). Its build needs Git, CMake, a compiler  
with C++20 and, if the system has no Boost, about 190 MB of disk space for its headers.  
`make DYNARMIC=0` builds without it.

Use a released version of Clang, not one built from LLVM's development branch.  
The build downloads the source code of LLVM's libraries for exactly that version.

## 2. Add an SDK

Put at least one SDK into `sdks/`, as a directory or as an archive.  
For macOS programs, that is a macOS SDK. See [SDKs](sdks.md) for where to get one.

## 3. Build

```sh
make -j"$(nproc)"
```

This builds the loader, the native helpers and a runtime for each platform and architecture that your SDKs support.  
The first build takes longer, because it downloads and builds other projects in `tmp/`.

`make CORE=1` leaves out Foundation and [libraries such as curl](../development/runtime/dylibs.md#optional-libraries).  
See [Make targets](../development/targets.md) for all options.

## 4. Run a first program

If you have OSXCross, compile a program for macOS and run it:

```sh
x86_64-apple-darwinXX-clang hello.c -o hello
./macho-run ./hello
```

Without OSXCross, you can use `tests/clang-ref`, which runs Clang with an SDK from `sdks/`.  
This example needs an iPhoneOS SDK with `arm64`:

```sh
export MACHO_RUN_ARCH=arm64
tests/clang-ref -O2 tests/selftest/print.c -o tmp/print
./macho-run --clean-env --env TEST=1 tmp/print hello
```

The first line of the output is `argc=2 argv1=hello env=TEST=1`.

On an `x86_64` host, an `arm64` program runs under dynarmic. `macho-run` prints a message about this.

## Choosing Unicorn

Unicorn emulates the CPU when a program cannot run natively.

- **Unicorn 2.1 or newer is installed:** the loader uses it, if `pkg-config` finds it during the build.  
  It loads the library only when it needs it, so native programs also run on a computer without Unicorn.
- **It is not installed:** the build downloads Unicorn 2.1.4 and links it into the loader.

| Setting | Effect |
|---|---|
| `make UNICORN_SYSTEM=0` | Build Unicorn 2.1.4, even if it is installed. |
| `make UNICORN_DLOPEN=0` | Link to the installed Unicorn instead of loading it when needed. |
| `MACHO_RUN_UNICORN_LIB=<path>` | Load Unicorn from this file when running a program. |

The Unicorn that the build compiles has fixes for two errors of Unicorn 2.1.4:

- On 32-bit x86 hosts, some vector instructions give wrong results. Use `UNICORN_SYSTEM=0` there.
- A read that crosses into a page without read access does not fault, see [Known limits](../using/limits.md#unicorn).

## Choosing the linker

The runtimes need `ld64`, the linker from Apple's cctools. `lld` does not work.

- If you have OSXCross with the `stable` or `latest` flavor, the build uses its `ld64`.
- Otherwise, it downloads and builds one.
- `LD64=<path>` selects another one.

## Common problems

| Problem | Solution |
|---|---|
| The build of a runtime fails. | The commands and errors are in `tmp/<runtime>.log`, for example `tmp/arm64-macos.log`. |
| `macho-run` warns that a runtime is missing, or cannot read `libsystem`. | Add the matching [SDK](sdks.md) and run the `make` command of the message. |
| You have installed a new version of Clang. | Run `make rt-all`. `make` does not notice this. |
