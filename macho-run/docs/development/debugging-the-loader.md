# Debugging the loader

This page is about errors in `macho-run` itself.  
See [Debugging](../using/debugging.md) for the options that help with an error in the program.

- [Narrowing it down](#narrowing-it-down)
- [Reading the trace](#reading-the-trace)
- [Debug build](#debug-build)
- [Thread errors](#thread-errors)
- [Heap errors](#heap-errors)

## Narrowing it down

First run the program in the other modes:

```sh
./macho-run --native ./program
./macho-run --native --green-threads ./program
./macho-run --unicorn ./program
```

- **It fails everywhere:** the error is probably in the runtime or in a system call.
- **It fails with real threads only:** look for a missing lock or a race.
- **It fails in native mode only:** look at the native helper and at memory mappings.  
  On arm64, an emulated instruction can also be the reason.
- **It fails under Unicorn only:** Unicorn may not support an instruction or a CPU feature.

The [exit status](../using/debugging.md#exit-statuses) also helps.  
118 is a problem while loading the program, 120 an unknown system call and 122 a deadlock of green threads.  
119 is usually an error of the loader or of its installation.

If a program hangs, use `--timeout` to end it, and `--green-threads` to find out if it is a deadlock.

## Reading the trace

`--trace` prints every system call with its thread, arguments and result:

```sh
./macho-run --trace=trace.txt ./program
```

The last lines before the error often show what went wrong, for example a call that returned an unexpected error.  
Compare the trace of a program that works with one that fails.

In native mode with real threads, the calls that the native helper handles itself do not appear.  
These are waiting for locks and reading the clock. With `--unicorn`, the trace contains them.

## Debug build

Build a second loader with debug information and without optimization:

```sh
make -C src/loader CXXFLAGS="-std=c++14 -O0 -g" OUT=../../build/loader-debug
gdb --args build/loader-debug/macho-run --unicorn ./program
```

The directory has to be directly below `build/`, because the loader looks for the runtimes relative to its own path.

- `catch throw` in GDB stops where the loader reports an error with `Fail`.
- With `--unicorn`, the program and the loader run in one process.  
  In native mode, GDB only shows the loader. The program runs in the native helper, a separate process.
- To debug the program instead of the loader, use [`--gdb`](../using/debugging.md#using-lldb).

The self-tests can use this loader too:

```sh
MACHO_RUN_LOADER=build/loader-debug/macho-run MACHO_RUN_ARCH=x86_64 tests/selftest.sh
```

## Thread errors

ThreadSanitizer finds missing locks in the loader:

```sh
make -C src/loader CXX=clang++ CXXFLAGS="-std=c++14 -O1 -g -fsanitize=thread" OUT=../../build/loader-tsan
export TSAN_OPTIONS=die_after_fork=0
MACHO_RUN_LOADER=build/loader-tsan/macho-run MACHO_RUN_ARCH=x86_64 MACHO_RUN_NATIVE=1 tests/selftest.sh
```

It checks the loader only, not the C library of the runtime.

An error that appears only sometimes is easier to find if you [repeat the test](testing.md#selecting-tests) many times.

## Heap errors

If a program crashes in `malloc` or `free`, it may have written beyond a block.  
Try [AddressSanitizer](../using/sanitizers.md) first.

If the error is in the heap of the C library itself, link a static test with the objects in `heapcheck/`  
of the runtime directory. The tests with `+heapcheck` in their name in `selftest.sh` do this.
