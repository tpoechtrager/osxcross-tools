# The dynarmic backend (experimental)

A prototype that runs `arm64` programs with [dynarmic](https://github.com/darlinghq/dynarmic) instead of Unicorn, on  
x86_64 Linux hosts only. It is not in normal builds. A loader that is built with it uses it by default.

- [Building and using it](#building-and-using-it)
- [Choice of the backend](#choice-of-the-backend)
- [Messages](#messages)
- [Memory](#memory)
- [Running](#running)
- [Limits](#limits)
- [Tests](#tests)

## Building and using it

```sh
make loader DYNARMIC=1
./macho-run ./program
```

The build needs Git, CMake and a compiler with C++20. It also fetches the headers of Boost if the system has none  
(190 MB). A later build without `DYNARMIC=1` leaves dynarmic out again.

As long as the fork changes often, every build with `DYNARMIC=1` asks GitHub for its newest commit and builds that.  
If nothing has changed, nothing is built or linked. Without a network, the build uses the source that is there.

`DYNARMIC_COMMIT` selects a fixed commit, with 7 or more digits of its hash, and does not ask for a newer one:

```sh
make loader DYNARMIC=1 DYNARMIC_COMMIT=6b869675
```

If a new commit does not build, the message names the last one that worked.  
The line that the loader prints at the start of a program contains the commit that it was built with.  
The commands are in [build.sh](../../../src/loader/cpu/dynarmic/build.sh).

## Choice of the backend

Without an option, a loader with dynarmic takes the first of these that can run the program:

1. the native mode, if the CPU of the host can run it
2. dynarmic, if the slice that would run in Unicorn is `arm64`
3. Unicorn

Unicorn also runs an `arm64` program if one of these applies:

- one of the options `--gdb`, `--check-align`, `--cpu` and `--max-insns` is given
- the program has AddressSanitizer, LeakSanitizer or ThreadSanitizer, see [Memory](#memory)
- a segment lies above 64 TB
- the host does not let the loader reserve 64 TB of address space, for example because of `ulimit -v`

The loader recognizes a sanitizer by the name of its runtime in a load command, or by the symbol `__asan_init`,  
`__lsan_init` or `__tsan_init`. It looks at the program and at the dylibs that are loaded with it at the start.  
It does not look at dylibs that the program loads with `dlopen`, or that dyld would find only through  
`DYLD_FALLBACK_LIBRARY_PATH`. Run such a program with `--unicorn`.

`--unicorn` and `MACHO_RUN_UNICORN=1` (binfmt_misc) force Unicorn.  
`--dynarmic` forces dynarmic and never falls back to Unicorn. It is an error for a loader without the backend,  
for programs of other architectures, `arm64e` included, and together with `--gdb`, `--check-align`, `--cpu`  
and `--max-insns`.

Programs that the program starts choose again for their own file. After `--unicorn` or `--dynarmic` they get  
the same option.

## Messages

A program that was given to dynarmic without `--dynarmic` gets one line on standard error:

```text
macho-run: arm64 program on an x86_64 host: running in dynarmic 6b869675 (experimental). If it crashes or gives wrong results, try --unicorn.
```

If it then ends by SIGILL, SIGBUS or SIGSEGV that it does not handle, a second line repeats the hint.  
After a start through binfmt_misc, both name `MACHO_RUN_UNICORN=1` instead of `--unicorn`.  
`MACHO_RUN_QUIET=1` hides both lines. Programs that the program starts do not repeat the first one.

## Memory

The backend reserves 64 TB of address space without access. The address of the program is the offset in it.  
Translated code reads and writes there directly, with the protection of the program on the pages of the host.

An access that the host refuses raises SIGSEGV in the loader. The handler of dynarmic turns it into a call of  
`MemoryRead64` or a similar function, which decides whether the program may do the access.  
If not, the run ends with the registers from before the instruction, and `Signals::fault` goes on as for Unicorn.

dynarmic passes a signal that does not come from translated code on, so a crash of the loader stays one.

The translation has to be dropped when code changes, because dynarmic does not notice writes to it:  
`codeChanged` is called for `mprotect`, `munmap`, writes of the loader, `sys_icache_invalidate` and `ic ivau`.

## Running

Threads are green threads, as with Unicorn. dynarmic counts instructions, but looks at the count only at the end of  
a block. In the C library, where a thread must not be interrupted, the loader then goes on in single steps.

## Limits

Different from Unicorn, and wrong or missing in dynarmic:

- Most vector instructions with half precision, `sqrdmlah`, `sqrdmlsh`, `fmlal`, `fmlsl` and the vector forms of `sqdmlal`  
  and `sqdmlsl` raise SIGILL. `hw.optional` does not report the features that this concerns.
- Scalar half precision ignores FZ16, and gives another NaN for some signaling NaNs.
- The exception flags of the FPSR are not reliable. A conversion of a number that is too large sets none, for example,  
  and the flag for denormal operands (IDC) is never set.
- With FZ, a result just below the smallest normal number can become that number instead of zero.
- `dc zva` clears 64 bytes from the address on, not the aligned block that contains it.
- `ldxr` of a misaligned address does not fault. `stxr` does.
- A jump to an address with a tag in the top byte ignores the tag.

Limits of the backend:

- There is no memory above 64 TB. AddressSanitizer, LeakSanitizer and ThreadSanitizer need it.
- An atomic instruction with an invalid address between 64 and 128 TB can change the memory of the loader.

## Tests

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos MACHO_RUN_DYNARMIC=1 MACHO_RUN_ONLY=. tests/selftest.sh
tests/dynarmic/run.sh
```

The first one runs the self-tests with `--dynarmic`. Without `MACHO_RUN_ONLY`, the larger checks at the end of the  
script run too, and some of them use Unicorn.

[mode.sh](../../../tests/mode.sh) tests the choice of the backend, the messages and the programs that a program starts.

[run.sh](../../../tests/dynarmic/run.sh) tests what a fault leaves behind and compares the results of about 1500  
instructions, and of random sequences of them, with those under Unicorn.  
The self-tests with `MACHO_RUN_DYNARMIC=1` and `run.sh` are skipped if the loader has no dynarmic.  
Without `MACHO_RUN_DYNARMIC=1`, the self-tests use Unicorn with such a loader too.
