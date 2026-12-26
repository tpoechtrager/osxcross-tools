# Sanitizers

Clang's sanitizers find memory errors, undefined behavior and data races while a program runs.  
With `macho-run`, you can use them on Linux and do not need a Mac.

- [Which sanitizer finds what?](#which-sanitizer-finds-what)
- [Quick start](#quick-start)
- [AddressSanitizer](#addresssanitizer)
- [LeakSanitizer](#leaksanitizer)
- [UndefinedBehaviorSanitizer](#undefinedbehaviorsanitizer)
- [ThreadSanitizer](#threadsanitizer)
- [Setting options](#setting-options)
- [Getting file names and lines](#getting-file-names-and-lines)
- [iOS programs](#ios-programs)
- [Limits](#limits)

## Which sanitizer finds what?

| Sanitizer | Programs for | Finds | Option |
|---|---|---|---|
| AddressSanitizer | macOS, iOS, iOS Simulator | reads and writes outside of a block, use after `free`, double `free` | `-fsanitize=address` |
| LeakSanitizer | macOS | memory that is never freed | `-fsanitize=address` or `-fsanitize=leak` |
| UndefinedBehaviorSanitizer | macOS, iOS, iOS Simulator | signed overflow, invalid shifts, misaligned access, wrong array indexes | `-fsanitize=undefined` |
| ThreadSanitizer | macOS | two threads that use the same memory without a lock | `-fsanitize=thread` |

The programs can be built for `x86_64` or `arm64`. Other platforms and architectures have not been tested.  
For iOS, you need the [sanitizers from Xcode](#ios-programs).

You can combine the first three, for example with `-fsanitize=address,undefined`.  
ThreadSanitizer and AddressSanitizer do not work together.

## Quick start

You need [compiler-rt](https://github.com/tpoechtrager/osxcross/blob/master/docs/building/compiler-rt.md) for macOS, which contains the sanitizers.  
With OSXCross, `build_compiler_rt.sh` builds and installs it.

This program writes behind the end of an array:

```c
#include <stdlib.h>

int main(void) {
  int *values = malloc(4 * sizeof(int));
  values[4] = 1;
  free(values);
}
```

Compile it with `-g` and the option of the sanitizer, then run it:

```sh
x86_64-apple-darwinXX-clang -g -fsanitize=address overflow.c -o overflow
./macho-run ./overflow
```

The report names the error, the line that caused it and the line that allocated the memory (shortened):

```text
ERROR: AddressSanitizer: heap-buffer-overflow on address 0x602000000020
WRITE of size 4 at 0x602000000020 thread T0
    #0 0x0001000006d7 in main overflow.c:5:13

0x602000000020 is located 0 bytes after 16-byte region [0x602000000010,0x602000000020)
allocated by thread T0 here:
    #0 0x00030005d972 in malloc
    #1 0x000100000691 in main overflow.c:4:17
```

To run the program on another computer, copy the sanitizer's dylib from Clang's `lib/darwin` directory  
next to the program, for example `libclang_rt.asan_osx_dynamic.dylib`.  
Copy the `.dSYM` directory as well, or the report does not show the lines.

## AddressSanitizer

The program stops at the first error with status 134, as on macOS.

## LeakSanitizer

LeakSanitizer is part of AddressSanitizer. As on macOS, it is off by default:

```sh
x86_64-apple-darwinXX-clang -g -fsanitize=address leak.c -o leak
./macho-run --env ASAN_OPTIONS=detect_leaks=1 ./leak
```

It prints the leaks when the program ends:

```text
Direct leak of 100 byte(s) in 1 object(s) allocated from:
    #0 0x00030005d972 in malloc
    #1 0x000100000698 in main leak.c:4:16
```

If you only want to look for leaks, use `-fsanitize=leak`. It needs no option at run time.

If the program would end with status 0, a leak changes the status:

- to 1 with AddressSanitizer
- to 23 with `-fsanitize=leak`

You can set another one with `exitcode`, for example `ASAN_OPTIONS=detect_leaks=1:exitcode=5`.

## UndefinedBehaviorSanitizer

```sh
x86_64-apple-darwinXX-clang -g -fsanitize=undefined undefined.c -o undefined
./macho-run ./undefined
```

```text
undefined.c:6:9: runtime error: signed integer overflow: 2147483647 + 1 cannot be represented in type 'int'
```

The program continues after an error, and its exit status does not change.  
To stop at the first error, compile with `-fno-sanitize-recover=undefined`.

## ThreadSanitizer

```sh
x86_64-apple-darwinXX-clang -g -fsanitize=thread race.c -o race
./macho-run ./race
```

The report shows both accesses and where the threads were created (shortened):

```text
WARNING: ThreadSanitizer: data race
  Write of size 4 at 0x000100003040 by thread T2:
    #0 count race.c:6:10

  Previous write of size 4 at 0x000100003040 by thread T1:
    #0 count race.c:6:10

  Location is global 'counter' of size 4 at 0x000100003040
```

The program continues after a data race. At the end, it stops with status 134, as on macOS.  
With `TSAN_OPTIONS=abort_on_error=0`, the status is 66.

## Setting options

Each sanitizer reads its options from an environment variable. Separate several options with a colon:

```sh
./macho-run --env UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./undefined
```

| Variable | Useful options |
|---|---|
| `ASAN_OPTIONS` | `detect_leaks=1`: also look for leaks |
| `UBSAN_OPTIONS` | `halt_on_error=1`: stop at the first error<br>`print_stacktrace=1`: show the calls that led to the error |
| `TSAN_OPTIONS` | `halt_on_error=1`: stop at the first data race<br>`abort_on_error=0`: end with status 66 instead of 134 |

## Getting file names and lines

If a report shows only addresses or function names, check two things:

- **Debug information:** compile with `-g`. Clang creates a `.dSYM` directory if it compiles and links in one step.  
  Otherwise, run `x86_64-apple-darwinXX-dsymutil` on the program after linking.
- **`llvm-symbolizer`:** this program of LLVM finds the lines and has to be in `PATH`.  
  You can also set `ASAN_SYMBOLIZER_PATH`, or `TSAN_SYMBOLIZER_PATH` for ThreadSanitizer, to its full path.

## iOS programs

`build_compiler_rt.sh` builds the sanitizers only for macOS. For iOS, take them from Xcode.  
The dylibs are in `XcodeDefault.xctoolchain/usr/lib/clang/<version>/lib/darwin`.  
Copy the one that you need next to your program and pass it to the linker:

```sh
arm64-apple-ios-clang -g -fsanitize=address -c overflow.c -o overflow.o
arm64-apple-ios-clang overflow.o libclang_rt.asan_ios_dynamic.dylib -Wl,-rpath,@executable_path -o overflow
arm64-apple-ios-dsymutil overflow
```

If your Clang is newer than Xcode's, add `-mllvm -asan-guard-against-version-mismatch=0` to the first command.

AddressSanitizer needs a variable for programs for the iOS Simulator: `--env SIMULATOR_RUNTIME_VERSION=18.0`.

## Limits

- On many Android phones, macOS programs with AddressSanitizer do not start, because they need more address space.
- If a data race is on the stack of the main thread, ThreadSanitizer also prints `Location is global '??'`.  
  You can ignore this line.

The [sanitizer tests](../development/sanitizer-tests.md) compare the reports with those of macOS.
