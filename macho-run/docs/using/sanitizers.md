# Sanitizers

- [UndefinedBehaviorSanitizer](#undefinedbehaviorsanitizer)
- [AddressSanitizer](#addresssanitizer)

## UndefinedBehaviorSanitizer

Programs that Clang built with `-fsanitize=undefined` (and `-fsanitize=vptr`, `-fsanitize-minimal-runtime`,
`-fsanitize=address,undefined`) use LLVM's `libclang_rt.ubsan_osx_dynamic.dylib` (the minimal runtime:
`libclang_rt.ubsan_minimal_osx_dynamic.dylib`).  
Both need no emulator support beyond what ASan needs.  
The tests in
[tests/ubsan/](../../tests/ubsan/) (signed overflow, shifts, null and misaligned access, array bounds, unreachable, float
casts, division, `nonnull`, `bool` and `enum` values, `vptr`, fatal errors, stack traces, UBSan with ASan) compare
exit status, stdout and report with the same binary on macOS 26; they use the `normalize.py` of the ASan tests.

```sh
MACHO_RUN_ARCH=x86_64 tests/ubsan/run.sh -v [id ...]      # --native by default, MACHO_RUN_NATIVE=0 for Unicorn
MACHO_RUN_ARCH=x86_64 tests/ubsan/run.sh --gen-expected   # rewrite the .expected files on a Mac (ssh)
```

`selftest.sh` runs them like the ASan tests.  
The `.expected` files come from `x86_64`.  
Hardware differences of `arm64`
(an integer division by zero does not trap) are avoided by `halt_on_error=1` in `div-zero`.

## AddressSanitizer

Programs that Clang built with `-fsanitize=address` for macOS use LLVM's `libclang_rt.asan_osx_dynamic.dylib`.  
Put the dylib next to the program (the compiler adds `@executable_path` as an rpath).  
The tests in
[tests/asan/](../../tests/asan/) build about 20 such programs (heap, stack and global overflows, use after
free, double and invalid free, `memcpy` overlap, a null access, threads, C++) and compare exit status,
stdout and the report with the report of the same binary on macOS 26.  
`normalize.py` drops addresses, offsets and the frames of other libraries first.

```sh
MACHO_RUN_ARCH=x86_64 tests/asan/run.sh -v [id ...]      # --native by default, MACHO_RUN_NATIVE=0 for Unicorn
MACHO_RUN_ARCH=x86_64 tests/asan/run.sh --gen-expected   # rewrite the .expected files on a Mac (ssh)
```

LeakSanitizer is part of this runtime.  
It is off by default, as on macOS: `ASAN_OPTIONS=detect_leaks=1` turns it on.

`selftest.sh` runs them for `x86_64` and `arm64`, under Unicorn and with `--native`, and skips them when
the LLVM of `clang` has no ASan runtime.  
Frames are symbolized with `ASAN_SYMBOLIZER_PATH=<llvm-symbolizer>`
(a host program, started with `posix_spawn`) or, without it, with `dladdr`.  
`tests/asan/run.sh` passes the host's
`llvm-symbolizer`; `sym-dladdr` points the variable to a missing program on purpose.  
A test marked `XFAIL` in
[tests/asan/TESTS](../../tests/asan/TESTS) has a known difference and prints `limit`.  
`ASAN_PREBUILT=1` runs programs that
an earlier run built (for a host without SDK and ld64, such as a phone).

All tests pass for `x86_64` (`--native` and Unicorn) and `arm64` (Unicorn).  
On an `aarch64` host with 39-bit
addresses, such as an Android phone, the macOS runtimes do not start: they need 16 TB for their shadow memory and
stop with "Unable to find a memory range for dynamic shadow".

`ASAN_PLATFORM=ios` builds the tests as iOS programs, for the iOS runtime of Xcode's clang.  
They pass under Unicorn and natively on a phone with 39-bit addresses (`aarch64` Linux).  
The runtime puts its shadow memory
below the end of the [address space](../development/memory.md#address-space) of a device program, as on a device whose `max_address` is
at most 448 GB, and does not use the sysctls of the debug memory range (`vm.debug_range_enabled`,
`vm.vm_map_user_range_debug`, `vm.all_map_ranges`), which the emulator does not have.  
The `.expected` files of
macOS are compared after the name of the runtime is changed; `normalize.py` also drops the `.cold` frames and
the spelling `Hint:` of the zero page hint of Xcode's runtime.

```sh
MACHO_RUN_ARCH=arm64 ASAN_PLATFORM=ios ASAN_RT=<Xcode>/usr/lib/clang/21/lib/darwin/libclang_rt.asan_ios_dynamic.dylib \
  ASAN_CFLAGS="-mllvm -asan-guard-against-version-mismatch=0" tests/asan/run.sh -v
```

`ASAN_CFLAGS` is needed when `clang` is newer than Xcode's.  
`selftest.sh` runs them as well when `ASAN_IOS_RT` names that runtime.

The ASan of the GCC fork (`libasan.8.dylib` with `libstdc++.6.dylib` and `libgcc_s.1.1.dylib` next to the program)
runs the same programs: [tests/asan-gcc/](../../tests/asan-gcc/) builds them with the fork's GCC (`GCC_TARGET=<install dir>`),
for `x86_64` and `arm64`, and compares exit status and the error lines (no frames: the Mac symbolizes with `atos`, the
emulator has none) with macOS 26 (`x86_64` programs).  
`selftest.sh` runs them for both; they are skipped without such a GCC.  
All pass for `x86_64` (`--native` and Unicorn) and `arm64` (Unicorn).  
The `arm64` runtime needs 16 TB for its shadow memory,
so it cannot run natively on an `aarch64` host with 39-bit addresses.

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_NATIVE=0 tests/asan-gcc/run.sh [id ...]
```
