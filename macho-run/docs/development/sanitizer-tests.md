# Sanitizer tests

These tests check that a program with a [sanitizer](../using/sanitizers.md) gives the same report as on macOS.

- [Running the tests](#running-the-tests)
- [Expected results](#expected-results)
- [Symbolizer](#symbolizer)
- [iOS programs](#ios-programs)
- [AddressSanitizer of GCC](#addresssanitizer-of-gcc)
- [Address space](#address-space)

## Running the tests

| Directory | What it tests |
|---|---|
| [tests/asan](../../tests/asan) | AddressSanitizer and LeakSanitizer |
| [tests/ubsan](../../tests/ubsan) | UndefinedBehaviorSanitizer, also its minimal runtime and together with AddressSanitizer |
| [tests/tsan](../../tests/tsan) | ThreadSanitizer: threads, C++, libdispatch and `fork`, with and without data races |
| [tests/asan-gcc](../../tests/asan-gcc) | AddressSanitizer of our GCC fork |

`selftest.sh` runs all of them for `x86_64` and `arm64`. You can also run one directly:

```sh
MACHO_RUN_ARCH=x86_64 tests/asan/run.sh -v                      # native mode
MACHO_RUN_ARCH=arm64 MACHO_RUN_NATIVE=0 tests/asan/run.sh -v    # Unicorn
MACHO_RUN_ARCH=x86_64 tests/tsan/run.sh -v -n 20 race           # one test, 20 times
```

Repeat the tests of ThreadSanitizer with `-n` (only `tests/tsan` has this option).  
It needs fixed addresses, but Linux chooses its own at random, so an error may appear only in some runs.

A script skips its tests if Clang has no runtime for the sanitizer or if the SDK is missing.  
`ASAN_RT`, `UBSAN_RT` and `TSAN_RT` select another runtime.

To test on a host without an SDK and a linker, build the programs elsewhere and copy the output directory.  
Then set `ASAN_PREBUILT=1` or `UBSAN_PREBUILT=1`.

## Expected results

The file `TESTS` of each directory lists the programs with their options.  
A test compares the exit status, the output and the report with `<test>.expected`.  
`normalize.py` first removes what differs in every run or system, such as addresses and the frames of other libraries.

The `.expected` files come from the same `x86_64` programs on macOS. To write them again on a Mac:

```sh
MACHO_RUN_ARCH=x86_64 tests/tsan/run.sh --gen-expected <host>    # connects with ssh
```

`arm64` uses the same files. A test must therefore not depend on the CPU.  
For example, an integer division by zero ends the program only on `x86_64`.

Mark a test as `XFAIL` in `TESTS` if it has a known difference. It then prints `limit` and does not count as an error.

## Symbolizer

The sanitizers start `llvm-symbolizer` of the host with `posix_spawn` to find files and lines.  
Without it, they use `dladdr`, which knows only the names of functions.

The scripts pass the path of `llvm-symbolizer` to the program.  
The test `sym-dladdr` passes a wrong path on purpose.

## iOS programs

`tests/asan` can also build iOS programs. They need the runtime from Xcode:

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_NATIVE=0 ASAN_PLATFORM=ios \
  ASAN_RT=<Xcode>/usr/lib/clang/21/lib/darwin/libclang_rt.asan_ios_dynamic.dylib \
  ASAN_CFLAGS="-mllvm -asan-guard-against-version-mismatch=0" tests/asan/run.sh -v
```

`ASAN_CFLAGS` is only needed if your Clang is newer than the one of Xcode.  
`selftest.sh` runs these tests if `ASAN_IOS_RT` contains the path of the runtime.

## AddressSanitizer of GCC

`tests/asan-gcc` builds the programs of `tests/asan` with GCC. Set `GCC_TARGET` to its installation directory:

```sh
MACHO_RUN_ARCH=x86_64 GCC_TARGET=<dir> tests/asan-gcc/run.sh
```

It compares only the exit status and the lines with the error, not the frames.  
On macOS, GCC's runtime gets the names from `atos`, which does not exist here.

## Address space

The sanitizers keep notes about the memory of the program in a very large area, the shadow memory.

- **AddressSanitizer** needs 16 TB for macOS programs on `arm64`.  
  A Linux system with 39-bit addresses offers only 512 GB, and the program stops with  
  `Unable to find a memory range for dynamic shadow`.  
  iOS programs work there, because their runtime uses a smaller area.
- **ThreadSanitizer** uses about 115 TB at fixed addresses for `x86_64`. This needs special handling in native mode:
  - The kernel puts the vDSO of the native helper into this area.  
    The loader removes it when the program maps memory there with `MAP_FIXED`.
  - The loader normally maps the memory of the program in its own process too.  
    It leaves out private mappings of 1 TB or more without access and adds the parts that the program uses later.
