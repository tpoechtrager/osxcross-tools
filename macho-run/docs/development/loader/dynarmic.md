# The dynarmic backend

Runs `arm64`, `arm64e` and `arm64_32` programs with [dynarmic](https://github.com/darlinghq/dynarmic) instead of  
Unicorn, on x86_64 Linux hosts only. It is the default there because it is much faster.

It is marked as experimental because dynarmic itself is still in development.  
If a program crashes or gives wrong results, try `--unicorn`.

- [Building and using it](#building-and-using-it)
- [Choice of the backend](#choice-of-the-backend)
- [arm64_32](#arm64_32)
- [Messages](#messages)
- [Memory](#memory)
- [Running](#running)
- [Translations on disk](#translations-on-disk)
- [Pointer authentication](#pointer-authentication)
- [Limits](#limits)
- [Tests](#tests)

## Building and using it

```sh
make loader
./macho-run ./program
```

The build includes dynarmic if the loader is for the x86_64 Linux host that builds it, and not with `STATIC=1`.  
`DYNARMIC=0` leaves it out. `DYNARMIC=1` fails where dynarmic cannot be built.

It needs Git, CMake and Clang 18 or later or a GCC with C++20. The first build fetches dynarmic, and also the headers  
of Boost if the system has none (190 MB). Later builds need no network.

The build uses one fixed commit of the fork, which changes often. The commit is set in  
[build.sh](../../../src/loader/cpu/dynarmic/build.sh). `DYNARMIC_COMMIT` selects another one, with 7 or more digits of  
its hash:

```sh
make loader DYNARMIC_COMMIT=6b869675
```

The line that the loader prints at the start of a program contains the commit that it was built with.

### Moving the pinned commit

Build the new commit with `DYNARMIC_COMMIT` and run the [tests](#tests). `run.sh` compares the results of instructions  
with those of Unicorn. Set the new commit in `build.sh` only when all tests pass.

## Choice of the backend

Without an option, the loader chooses in this order:

1. native mode, if the CPU of the host can run the program
2. dynarmic, for `arm64`, `arm64e` and `arm64_32` programs
3. Unicorn, for everything else

It uses Unicorn instead of dynarmic

- with `--gdb`, `--check-align`, `--cpu` or `--max-insns`
- for 64-bit programs built with AddressSanitizer, LeakSanitizer or ThreadSanitizer, see [Memory](#memory)
- for programs with a segment above 64 TB
- if it cannot reserve 64 TB of address space, for example because of `ulimit -v`

The loader recognizes a sanitizer by the name of its runtime in a load command, or by the symbol `__asan_init`,  
`__lsan_init` or `__tsan_init`. It looks at the program and at the dylibs that are loaded with it at the start.  
It does not look at dylibs that the program loads with `dlopen`, or that dyld would find only through  
`DYLD_FALLBACK_LIBRARY_PATH`. Run such a program with `--unicorn`.

`--unicorn` and `MACHO_RUN_UNICORN=1` (binfmt_misc) force Unicorn.  
`--dynarmic` forces dynarmic and never falls back to Unicorn. It is an error for a loader without the backend,  
for programs of other architectures, and together with `--gdb`, `--check-align`, `--cpu`  
and `--max-insns`.

Programs that the program starts choose again for their own file. After `--unicorn` or `--dynarmic` they get  
the same option.

## arm64_32

`arm64_32` programs are AArch64 code with pointers of 4 bytes, so all their memory is below 4 GB.  
Two things differ from `arm64`:

- **Jumps above 4 GB:** Clang loads some constants of 4 bytes with an 8-byte `ldr` and jumps to the result, for  
  example with an indirect `goto`. Apple's CPUs take only the low 32 bits. The backend goes on there if the low  
  half is mapped, as Unicorn does (`DynarmicCpu::ExceptionRaised`). Each such jump leaves the translated code.  
  Data accesses above 4 GB fault.
- **System calls:** the upper half of an argument register is undefined. The calls that do not need the loader cut  
  their arguments to 32 bits (`DynarmicCpu::localCall`). A time limit of -1 stays no limit.

A universal watchOS program with an `armv7k` slice runs that slice in Unicorn on an x86_64 host.  
`--arch arm64_32` selects the other one, also together with `--dynarmic`.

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

By default, every thread of the program is a thread of the loader, and they run at the same time.  
With `--green-threads`, they take turns on one CPU, as with Unicorn. That helps to find out whether an error  
has to do with threads.

### Real threads

Each thread has a `Jit` of dynarmic with its registers. All of them share one set of translations.  
The rules are those of [native mode](threads.md#real-threads), but there is no second process:

- A thread runs translated code without the lock of the loader.
- For a system call, it leaves the translated code, takes the lock and calls `Syscalls::dispatch` itself.  
  Waiting for locks, waking threads and reading the clock need no lock (`DynarmicCpu::localCall`).
- `HaltExecution` interrupts a thread for a signal, `thread_suspend` or `fork`. Translated code looks for that at  
  every jump. A thread that waits in `mrun_fwait_sig` gets a signal of the host as well.
- `fork` stops the other threads first, so that none of them holds a lock of dynarmic at that moment.
- An `execve` of the host ends the other threads only if it succeeds. The program goes on after a failure.

**Mappings:** the list of the regions has a lock of its own (`Reading` and `Changing`).  
Translated code does not need it. Only the callbacks after a fault, and those that read code, look at the list.  
The thread that changes it waits until no callback is running.

**Changed code:** the loader tells dynarmic after every change. A thread that is inside the old translation finishes  
its current block. On an arm64 CPU, a program cannot expect more either.

**Cold code:** a block runs in the interpreter of dynarmic the first 16 times, and is translated after that.  
Most code at the start of a program runs only a few times. Python starts in 0.25 instead of 0.39 seconds with it.

**Space:** translations are only dropped all together, when 8 of the 256 MB for them are left.  
The thread that notices it stops the others first (`DynarmicCpu::resetCode`).

**Memory order:** x86_64 keeps the order of loads and of stores, and dynarmic does not change it.  
Only a store and a later load can change places. `dmb`, `dsb`, `stlr`, exclusives and atomics prevent that.

- An exclusive store compares the word with the value that the exclusive load has read.  
  It does not notice a word that has changed and changed back in between (ABA). QEMU works the same way.
- `ldp` and `stp` are two accesses, but one on Apple's CPUs. Compilers use them with a barrier for atomic variables of  
  16 bytes. The backend recognizes these two forms and makes one access (`DynarmicCpu::atomicPair`).

### Green threads

There is one `Jit`, which the scheduler loads with the registers of the next thread.  
dynarmic counts instructions, but looks at the count only at the end of a block.  
In the C library, where a thread must not be interrupted, the loader then goes on in single steps.  
Counting does not work together with shared translations.

## Translations on disk

With real threads, the loader keeps the translations of a program in a file for its next start.  
The code is in [cache.cpp](../../../src/loader/cpu/dynarmic/cache.cpp). dynarmic has the format of the file.

| Variable | Meaning |
|---|---|
| `MACHO_RUN_CODE_CACHE=0` | no files |
| `MACHO_RUN_CODE_CACHE_DIR=<dir>` | the directory, by default `$XDG_CACHE_HOME/macho-run` or `~/.cache/macho-run` |
| `MACHO_RUN_CODE_CACHE_SIZE=<MB>` | the size of all files together, 1024 by default |
| `MACHO_RUN_CODE_CACHE_STATS=1` | print at the end how many translations came from the file |

Programs that the program starts use the same directory, also with `--clean-env`.

### What is in a file

There is one file for each program. Its name consists of the commit of dynarmic and a key, which contains:

- the code of the program and its address
- the build ID of the loader and the features of the CPU
- the settings that change translations, such as checked pointers

The file also has the address and a hash of every image whose translations it holds.  
The loader computes the hash of an image when it is loaded, and uses the translations only if both are the same.  
A new version of a dylib therefore costs only the translations of that dylib.

Code that the program makes itself does not get into the file. An image is left out as soon as one of its pages  
changes, for example through `mprotect` (`TranslationCache::codeChanged`).  
Blocks that dynarmic cannot save, such as system calls, are translated in every run.

### Writing

The loader writes the file when the program ends, also through `abort` or a fault, and before an `exec`.  
It does so only if at least 100 blocks and 3 % are new. Later runs can thus add what earlier ones did not use.

- The data goes to a temporary file, which then takes the place of the old one.
- A lock file prevents that two processes write at once. The second one does not wait, it leaves out the writing.
- After writing, the loader removes the files of other versions of dynarmic, and then those that were not used for the  
  longest time until the rest fits into the limit.
- An error, such as a full disk or a read-only directory, only means that there is no file.
- A program that another process ends with a signal, such as `SIGTERM`, writes nothing unless it handles the signal.

### Safety

The files contain code for the host. The loader uses the directory and a file only if they belong to the user and  
nobody else can write to them. It does not follow symbolic links there. Otherwise, it runs without them.  
Hashes detect damaged and incomplete files, but not a file that somebody has made on purpose.

## Pointer authentication

An `arm64e` program runs with checked signatures, under the same conditions as in Unicorn.  
See [Pointer authentication](pointer-authentication.md).

dynarmic itself only supports a CPU whose keys are switched off, where the instructions do nothing.  
For a CPU with keys, it hands every such instruction to `InterpreterFallback`, which runs it in the loader.  
Only `pacga` is translated.

- **Hints:** `pacibsp`, `autiasp` and similar instructions are hints, and dynarmic ignores hints.  
  `MemoryReadCode` gives it the instruction that is not a hint and does the same, `pacib x30, sp` for example.
- **Signatures:** they come from a fast hash with constant keys and not from QARMA5.  
  The number of bits and their place are those of macOS.
- **Failures:** as on a CPU without FEAT_FPAC, the pointer gets an error code, and its use faults.  
  dynarmic drops the top byte of a jump target, which would remove the error code of a code address.  
  The code is therefore also in bits 53 and 54, and the loader reports the address as the CPU would.

A signed call and return cost about 80 ns together, instead of 5 ns without checks. Unicorn needs about 1100 ns.

The code is in [ptrauth.h](../../../src/loader/cpu/dynarmic/ptrauth.h) and in `DynarmicCpu::authenticate`.

## Limits

Different from Unicorn, and wrong or missing in dynarmic:

- Most vector instructions with half precision, `sqrdmlah`, `sqrdmlsh`, `fmlal`, `fmlsl` and the vector forms of `sqdmlal`  
  and `sqdmlsl` raise SIGILL. `hw.optional` does not report the features that this concerns.
- Scalar half precision ignores FZ16, and gives another NaN for some signaling NaNs.
- The exception flags of the FPSR are not reliable. A conversion of a number that is too large sets none, for example,  
  and the flag for denormal operands (IDC) is never set.
- With FZ, a result just below the smallest normal number can become that number instead of zero.
- `dc zva` clears 64 bytes from the address on, not the aligned block that contains it.
- An atomic or ordered access across a border of 16 bytes does not fault. `stxr` does only with green threads.
- A jump to an address with a tag in the top byte ignores the tag.

Limits of the backend:

- There is no memory above 64 TB. AddressSanitizer, LeakSanitizer and ThreadSanitizer need it.
- With real threads, the condition flags that a signal handler sees after a fault can be old ones,  
  if the code after the fault sets them again.
- `ldp` and `stp` of two general registers without a barrier can be seen in two halves by another thread.
- An atomic instruction with an invalid address between 64 and 128 TB can change the memory of the loader.

## Tests

```sh
MACHO_RUN_ARCH=arm64 MACHO_RUN_PLATFORM=macos MACHO_RUN_DYNARMIC=1 MACHO_RUN_ONLY=. tests/selftest.sh
MACHO_RUN_DYNARMIC=1 tests/arm64e/run.sh
tests/dynarmic/run.sh
tests/dynarmic/cache.sh
```

The first one runs the self-tests with `--dynarmic`, also for `arm64e`, and with `MACHO_RUN_GREEN=1` with green threads.  
`MACHO_RUN_ARCH=arm64_32` without `MACHO_RUN_PLATFORM` runs those of `arm64_32`.  
Without `MACHO_RUN_ONLY`, the larger checks at the end of the  
script run too, and some of them use Unicorn.

[mode.sh](../../../tests/mode.sh) tests the choice of the backend, the messages and the programs that a program starts.

[run.sh](../../../tests/dynarmic/run.sh) tests what a fault leaves behind and the instructions of pointer  
authentication. It runs threads that change the code of others, and litmus tests of the memory order.  
It checks that threads which end while others look at them do not stay in the loader.  
[build-rules.sh](../../../tests/dynarmic/build-rules.sh), which it calls, tests the Makefile rules that fetch for dynarmic.  
It also compares the results of about 1500 instructions, and of random sequences of them, with those  
under Unicorn.  
[cache.sh](../../../tests/dynarmic/cache.sh) tests the translations on disk. The tests do not use the directory of the  
user, but `tmp/code-cache`. `MACHO_RUN_TEST_CODE_CACHE_NEW=1` writes a file after every run that has translated something.

The self-tests with `MACHO_RUN_DYNARMIC=1`, `run.sh` and `cache.sh` are skipped if the loader has no dynarmic.  
Without `MACHO_RUN_DYNARMIC=1`, the self-tests use Unicorn with such a loader too.
