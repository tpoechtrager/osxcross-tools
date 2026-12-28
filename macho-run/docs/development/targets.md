# Make targets

`make` builds the loader, the native helpers and a runtime for every SDK in `sdks/`.  
See [Setup](../building/setup.md) for the requirements.

- [Targets](#targets)
- [Build options](#build-options)
- [When a runtime is built again](#when-a-runtime-is-built-again)
- [Building a single variant](#building-a-single-variant)

## Targets

| Command | What it does |
|---|---|
| `make loader` | builds the loader, and the symlinks `macho-run` and `macho-binfmt` |
| `make native` | builds the native helpers for this machine: x86_64 and i386, or arm64 and 32-bit ARM |
| `make rt` | builds the runtimes that are missing or out of date |
| `make rt-all` | builds all runtimes again |
| `make check` | runs the [tests](testing.md) |
| `make clean` | removes `build/` and the symlinks, but keeps downloads and tools in `tmp/` |

`make`, `make rt` and `make check` first unpack the SDK archives in `sdks/`.

## Build options

For all targets:

- `V=0` hides the output of the runtime builds and the commands of `make native`.

For the loader:

- `CXX=g++` builds with GCC instead of Clang.
- `UNICORN_SYSTEM=0` builds Unicorn from source, even if the system has it.
- `UNICORN_DLOPEN=0` links to Unicorn instead of loading it when it is needed.
- `UNICORN=0` builds a loader without Unicorn.
- `STATIC=1` builds a static loader.

For the native helpers:

- `CC=<path>` and `LD=<path>` select the compiler and the linker. The defaults are `clang` and `ld`.
- `NATIVE_ARCHS="arm arm64" LD=ld.lld` builds the helpers for another machine.

For the runtimes:

- `CORE=1` leaves out the [optional libraries](runtime/dylibs.md#optional-libraries).
- `OPTLIBS=<names>` selects the optional libraries.
- `LIBCXX=0` (also the libstdc++ of `armv6`), `ZLIB=0`, `OBJC=0` and `COREFOUNDATION=0` leave out these [libraries](runtime/dylibs.md#always-built).
- `LD64=<path>` selects the linker. It has to be ld64, `lld` does not work.
- `MACHO_RUN_SDK_DIR=<dir>` is the directory of the SDKs, `sdks/` by default.

## When a runtime is built again

`make rt` builds a runtime in these cases:

- It is missing, or its last build failed.
- A file in `src/macho-runtime` or `env.sh` has changed.
- The SDK or one of the options above is different from the last build.

It does not notice a new compiler. Use `make rt-all` in this case.

The commands and errors of each build are in `tmp/<variant>.log`.

## Building a single variant

`MACHO_RUN_VARIANTS` limits `make rt` to the variants that you name.  
For 32-bit ARM and arm64_32, only name the architecture:

```sh
MACHO_RUN_VARIANTS="arm64:macos arm64:ios armv7" make rt
```

`build.sh` always builds, and it builds exactly one:

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos src/macho-runtime/build.sh
```

If only `cxx/cxx-libc64.c` has changed, `relink-system.sh` is faster for arm64.  
It compiles this file and links `libsystem` again.
