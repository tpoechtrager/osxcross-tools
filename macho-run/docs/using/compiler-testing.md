# Test a compiler

Start with the same source, target and optimization level in GCC and Clang.  
If both builds
fail the same way, check the runtime and the test's assumptions before investigating code
generation.  
If only GCC fails, check whether switching from libgcc to compiler-rt changes the result.

The scripts that run GCC's own tests need its sources: set `G=<dir>`.

- [run-torture.py](../../tests/run-torture.py) runs GCC's C torture tests.  
  Its `compare` command
  compares two result files.
- [run-dejagnu.sh](../../tests/run-dejagnu.sh) and [run-dejagnu-cxx.sh](../../tests/run-dejagnu-cxx.sh)
  run GCC's DejaGnu tests with the `macho-run` board.
- [abi/](../../tests/abi/) and [abi-cxx/](../../tests/abi-cxx/) mix GCC and Clang callers and callees
  on 32-bit `ARM`.  
  The C++ tests also pass exceptions across that boundary.
- [run-helpers-test.sh](../../tests/libgcc/run-helpers-test.sh) compares libgcc with compiler-rt.  
  [dylib-tests.sh](../../tests/dylib-tests.sh) compares static and dynamic links.

For example, to run GCC's `execute.exp` for `arm64_32`, adjust the SDK and library paths below.  
Use `execute.exp=2000*` in single quotes to narrow the run to matching tests.

```sh
G=/path/to/gcc MACHO_RUN_LOADER=macho-run MACHO_RUN_ARCH=arm64_32 MACHO_RUN_VERSION_MIN=10.2 \
  GCC_UNDER_TEST="arm64_32-apple-darwin27.3-gcc -mwatchos-version-min=10.2 -isysroot $PWD/sdks/WatchOS27.3.sdk" \
  MACHO_RUN_HELPERS="/path/to/libgcc.a /path/to/libemutls_w.a" \
  tests/run-dejagnu.sh -o "$PWD/tmp/dg" execute.exp
```

In an earlier `arm64` run, 8,326 of 8,332 GCC test programs produced the same output here and in
the iOS Simulator.  
The other six printed stack addresses.
