# Tests

- [Running the tests](#running-the-tests)
- [Selecting tests](#selecting-tests)
- [Tests that run at the same time](#tests-that-run-at-the-same-time)
- [Results](#results)
- [Adding a test](#adding-a-test)
- [Testing on another host](#testing-on-another-host)
- [Checking the downloads](#checking-the-downloads)
- [Other test suites](#other-test-suites)

## Running the tests

`make check` runs the self-tests under Unicorn for arm64, arm64e, armv7, x86_64 and i386.  
It also runs them in native mode for the architectures of the host. Architectures without an SDK are skipped.  
It builds the loader, but not the native helpers and the runtimes. Run `make` first.

For one architecture, call [selftest.sh](../../tests/selftest.sh) directly:

```sh
tests/selftest.sh
```

This tests the architecture of the host with the macOS runtime, in native mode on Linux and under Unicorn  
on other hosts. A 32-bit `ARM` host tests `armv7` for iOS.

With `MACHO_RUN_ARCH`, the test runs under Unicorn and uses the default platform of that architecture,  
which is `ios-sim` for `x86_64`:

```sh
MACHO_RUN_ARCH=arm64 tests/selftest.sh                          # Unicorn
MACHO_RUN_ARCH=arm64 MACHO_RUN_NATIVE=1 tests/selftest.sh       # native mode
```

It compiles each program in [tests/selftest](../../tests/selftest), links it with the runtime and runs it.  
Many programs crash on purpose, and the script compares the exit status with the expected one.

These variables control it:

| Variable | Meaning |
|---|---|
| `MACHO_RUN_ARCH=<arch>` | architecture |
| `MACHO_RUN_PLATFORM=<platform>` | platform, for example `macos` or `ios` |
| `MACHO_RUN_NATIVE=1` | native mode, `0` selects Unicorn |
| `MACHO_RUN_GREEN=1` | green threads, together with `MACHO_RUN_NATIVE=1` |
| `MACHO_RUN_LOADER=<path>` | the loader to test |
| `MACHO_RUN_HOSTTESTS=1` | also test files, error numbers and processes of the host |
| `MACHO_RUN_JOBS=<num>` | most tests that run at the same time |
| `SELFTEST_OUT=<dir>` | output directory |

`-v` also prints the tests that pass.

## Selecting tests

`MACHO_RUN_ONLY` is a regular expression for the names of the tests.  
The larger checks at the end of the script do not run then.

```sh
MACHO_RUN_ARCH=x86_64 MACHO_RUN_ONLY='^fork' tests/selftest.sh -v
```

`MACHO_RUN_REPEAT` runs each test many times, which helps with errors that depend on timing.  
`MACHO_RUN_JOBS` sets how many of these runs happen at the same time (default 6), and the tests  
then run one after the other:

```sh
MACHO_RUN_ARCH=x86_64 MACHO_RUN_NATIVE=1 MACHO_RUN_ONLY='^thr-' \
  MACHO_RUN_REPEAT=200 MACHO_RUN_JOBS=16 tests/selftest.sh
```

## Tests that run at the same time

The script runs the tests of the table in three groups, one after the other:

| Group | Tests | At the same time |
|---|---|---|
| parallel | all that are in no list | half of the CPUs, at most 16 |
| timed | `TIMED_TESTS`: they depend on short delays | a quarter of the CPUs, at most 4 |
| alone | `ALONE_TESTS`: they measure or use up something of the whole system | 1 |

`MACHO_RUN_JOBS` lowers these numbers. With `MACHO_RUN_JOBS=1` all tests run one at a time, in the same  
order, so the output can be compared. The report of a test appears when all tests before it have ended.  
The checks after the table run one at a time.

More than one test at a time needs Bash 5.1 or later. Older versions, such as the Bash 3.2 of macOS,  
run everything one after the other.

Each run of a program gets a new directory below `run.*` in the output directory, with a copy of the  
program. It is the current directory of the program. The directory is removed after a successful run  
and stays after a failure.

Two runs of the script must not share an output directory. Set `SELFTEST_OUT` for the second one.

If the process of a test ends without a result, for example because it was killed, the script starts  
no more tests, skips the checks after the table and fails. `INT` and `TERM` end the running tests.

## Results

- `FAIL` means that the exit status or the output is wrong, or that the program does not build.
- `limit` means that the test could not check something, for example because the host lacks a feature.  
  It does not count as an error.

The output is in `tmp/selftest-<arch>/`, or in `tmp/selftest-<arch>-native/` for native mode.  
For each test it contains the program and these files:

- `.cc.log` and `.ld.log`: messages of the compiler and the linker
- `.out` and `.err`: output of the program and messages of the loader

You can run the program again by hand, for example with `--trace`.

## Adding a test

1. Write a program in `tests/selftest`. It should check its results itself and return 0 if they are correct.  
   A small program goes into the collection of its topic, see below.
2. Add a line to the table in `selftest.sh`: a name, the source file without `.c` and the expected exit status.  
   Options for the loader follow after `--`.

   ```text
   guards guards 112
   loop loop 117 -- --timeout 1
   ```

3. Make sure that the test can run beside the others:
   - Create files in the current directory, next to `argv[0]`, or with the process id or a random  
     part in the name. The same applies to ports, names of semaphores and shared memory, and keys.
   - Do not set upper time limits.
   - A test that depends on short delays goes into `TIMED_TESTS`, and one that measures or uses up  
     something of the whole system into `ALONE_TESTS`, both in `selftest.sh`. When in doubt, take  
     the later group.

4. If the output matters, save it as `<source>.expected`. The script compares it with the output of the test.  
   Create this file on a Mac, so that the test checks the behavior of macOS and not our own.  
   Add `<source>.expected32` if the output is different for 32-bit programs.

A collection is a file `<topic>.split.c` (or `.split.m`, `.split.cpp`) with several files, in the format  
of LLVM's `split-file`. A line `//--- <name>` starts a part, which is everything up to the next such  
line. Text before the first part is a comment. The name ends in `.c`, so that editors show C, and the  
`.split` in it keeps scripts from taking it for a program. This collection has two tests, the second  
with its expected output:

```c
/* Exit statuses of programs that return. */
//--- exit3.c
#include <stdlib.h>
int main(void) { exit(3); }
//--- greeting.c
#include <stdio.h>
int main(void) { puts("hello"); return 0; }
//--- greeting.expected
hello
```

[split-tests.sh](../../tests/split-tests.sh) writes the parts into `src/` in the output directory, next to  
links to the other files of `tests/selftest`. The table and the scripts use the names of the parts, and  
compiler messages point to the files in `src/`. To change an expected output, edit its part.

- A test with an expected output of up to about 30 lines is a collection of its own, `<name>.split.c`,  
  or part of a topic. Longer outputs and large programs are files of their own.
- Small tests that belong together share a collection. Keep a collection below about 600 lines.
- A name must be unique among all parts and files. A file that a part includes with `#include "..."`  
  can be a header of `tests/selftest` as before.

Print a first line that starts with `limit: ` if the host lacks something that the test needs.  
The script then skips the comparison.

A test that needs several programs, dylibs or special options gets a function of its own.  
The functions whose name ends with `_check` in `selftest.sh` are examples.

## Testing on another host

The host that runs the tests does not need an SDK or a linker.  
Build the programs on one host, copy the output directory and the runtime, and run them on the other one:

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_NATIVE=1 MACHO_RUN_PREBUILT=1 tests/selftest.sh
```

## Checking the downloads

The builds download source archives and clone Git repositories. This script checks that they are still there:

```sh
tools/check-downloads.sh
```

It downloads every URL, fallbacks included, and checks its SHA-256. Of Boost, it only requests the URL.  
For Git repositories, it checks that the tag or branch exists.  
A [weekly GitHub Actions workflow](../../../.github/workflows/weekly.yml) runs it.

It reads the pins from `env.sh`, `Makefile` and the `.sh` files and Makefiles in `src/`.  
Download files with `fetch_archive` or `opt_fetch`, and write variables that the URL or checksum uses  
as `NAME=value` with a literal value. A URL that the script cannot check makes it fail.

## Other test suites

| Script in `tests/` | What it tests |
|---|---|
| `command-line.sh` | `--version` and files that are no Mach-O binary |
| `mode.sh` | selection of native mode or Unicorn |
| `runtime-choice.sh` | messages about a missing runtime |
| `lto-bridge/run.sh` | [the bridge to the libLTO of the host](lto-bridge.md), without Apple's tools |
| `native-emulate/run.sh` | emulated arm64 instructions |
| `native-messages/run.sh` | messages to the native helper |
| `arm64e/run.sh` | pointer authentication |
| `binfmt-magic.sh`, `binfmt-run.sh` | [binfmt_misc](loader/binfmt-misc.md#tests) entries |
| `split-libc-test.py`, `symbol-variants-test.py` | build tools of the runtime |
| `dylib-tests.sh` | programs with the dylibs of GCC, compared with static links |
| `asan/`, `asan-gcc/`, `tsan/`, `ubsan/` | [sanitizers](sanitizer-tests.md) |

`make check` runs the first five, `binfmt-magic.sh` and the tests of the build tools.  
See [Testing GCC](gcc-tests.md) for the test suites of GCC.
