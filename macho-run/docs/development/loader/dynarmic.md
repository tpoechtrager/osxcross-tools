# The dynarmic backend (experimental)

A prototype that runs `arm64` programs with [dynarmic](https://github.com/darlinghq/dynarmic) instead of Unicorn, on  
x86_64 Linux hosts only. It is not in normal builds, and Unicorn stays the default where it is built in.

- [Building and using it](#building-and-using-it)
- [Memory](#memory)
- [Running](#running)
- [Limits](#limits)
- [Tests](#tests)

## Building and using it

```sh
make loader DYNARMIC=1
./macho-run --dynarmic ./program
```

The first build fetches dynarmic, at the commit that the [Makefile](../../../src/loader/Makefile) names, and the headers  
of Boost if the system has none (190 MB). It needs Git, CMake and a compiler with C++20.

`--dynarmic` never falls back to Unicorn. It is an error for a loader without the backend and for programs of other  
architectures, `arm64e` included. Programs that the program starts get the option too.  
It does not work together with `--gdb`, `--check-align`, `--cpu` and `--max-insns`.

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
- The exception flags of the FPSR are not reliable. Some conversions never set them,  
  and translating a block can set the inexact flag.
- With FZ, a result just below the smallest normal number can become that number instead of zero.
- `dc zva` clears 64 bytes from the address on, not the aligned block that contains it.
- `ldxr` of a misaligned address does not fault. `stxr` does.
- A jump to an address with a tag in the top byte ignores the tag.

Limits of the backend:

- There is no memory above 64 TB. AddressSanitizer needs it.
- An atomic instruction with an invalid address between 64 and 128 TB can change the memory of the loader.

## Tests

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos MACHO_RUN_DYNARMIC=1 MACHO_RUN_ONLY=. tests/selftest.sh
tests/dynarmic/run.sh
```

The first one runs the self-tests with `--dynarmic`. Without `MACHO_RUN_ONLY`, the larger checks at the end of the  
script run too, and some of them use Unicorn.

[run.sh](../../../tests/dynarmic/run.sh) tests what a fault leaves behind and compares the results of about 1500  
instructions, and of random sequences of them, with those under Unicorn.  
Both are skipped if the loader has no dynarmic.
