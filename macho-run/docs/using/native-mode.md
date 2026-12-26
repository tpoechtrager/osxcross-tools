# Native mode

`macho-run` runs a program natively when the CPU and the kernel support it.  
Otherwise it uses [Unicorn](unicorn.md), which is much slower, and prints the reason.

| Option | Effect |
|---|---|
| `--native` | Fail instead of falling back to Unicorn. |
| `--unicorn` | Always use Unicorn. |
| `--arch NAME` | Select a slice of a universal binary. |

Set `MACHO_RUN_QUIET=1` to hide the messages about Unicorn and missing CPU features,  
and the warning about a [missing runtime](../development/loader/images.md#the-c-library-image).

## CPU requirements

| Program architecture | Minimum CPU required for native execution |
|---|---|
| `arm64`, `arm64_32` | ARMv8.0 (any `aarch64` CPU). ARMv8.4 or later is recommended.<br>A Raspberry Pi with a 64-bit ARM CPU and a 64-bit system is good enough. |
| `arm64e` | ARMv8.3 with pointer authentication |
| 32-bit `ARM` | A CPU that runs AArch32. A 64-bit kernel needs `CONFIG_COMPAT`. |
| `x86_64` | Any `x86_64` CPU |
| `x86_64h` | AVX, AVX2, FMA, F16C, BMI1, BMI2, LZCNT and MOVBE |
| `i386` | Any x86 CPU. A 64-bit kernel needs `CONFIG_IA32_EMULATION`. |

`arm64`:

- ARMv8.0 is the first version of the 64-bit ARM architecture, so every `aarch64` CPU meets the minimum.
- CPUs such as the Cortex-A53 and Cortex-A72 lack many instructions that Apple's compilers use.  
  `macho-run` [emulates them](#missing-arm64-instructions) in native mode, so programs run, but some run slower.  
  This is still much faster than running them in [Unicorn](unicorn.md).
- ARMv8.4 has nearly all of these instructions in hardware.  
  The others, such as FP16 and AES, are optional there, and `macho-run` emulates them if they are missing.
- To check your system, run `uname -m`. It prints `aarch64` if the system is 64-bit ARM.  
  `lscpu` lists the features of your CPU, for example `atomics` for LSE.

`arm64e`:

- The CPU needs the pointer authentication instructions, but native mode **does not** authenticate pointers.  
  Linux does not let a program choose its keys, and some kernels disable pointer authentication.  
  A pointer with a wrong signature therefore goes unnoticed.
- Use [Unicorn](unicorn.md) to run a macOS program with pointer authentication.

`x86_64h`:

- `macho-run` does not emulate missing instructions on an `x86_64` CPU that lacks those needed by `x86_64h`.  
  Unicorn cannot help either, because it does not support AVX, so the program ends with status 118.
- If a universal binary also has an `x86_64` or `i386` slice, `macho-run` uses `x86_64h` only when the CPU supports it.  
  Otherwise, and always under Unicorn, it uses `x86_64`, or `i386` if there is no `x86_64` slice.

32-bit builds of `macho-run`:

- They run only 32-bit programs natively.

## Missing arm64 instructions

Programs built for the Apple M1 use instructions that older CPUs lack.  
In native mode, `macho-run` emulates these features when the CPU does not have them:

- **Atomics and memory ordering:** LSE, RCpc, RCpc2 and LOR
- **Math:** FP16, FHM, FCMA, RDM, DotProd, JSCVT and FRINTTS
- **Cryptography and checksums:** AES, PMULL, SHA1, SHA256, SHA512, SHA3 and CRC32
- **Other:** FlagM, FlagM2, SB, DIT, SSBS, DPB, DPB2 and SPECRES
- **Pointer authentication in `arm64` programs:**  
  Clang emits these instructions with `-mbranch-protection=pac-ret`.  
  They run, but the pointers are not checked. This does not apply to `arm64e` programs,  
  which still need a [CPU with pointer authentication](#cpu-requirements).

Emulation is slow. When an instruction runs again, `macho-run` replaces it in memory  
with code that your CPU can run directly. The program file does not change.

- This works for most atomics, memory-ordering and pointer authentication instructions.
- The math and cryptography instructions are emulated every time. Programs that use them a lot run slower.
- In static programs and Go programs, nothing is replaced.

For example, `clang` of Xcode 27.3 takes this long to compile a file with 150 functions on an RK3399 (ARMv8.0):

| CPU core | With in-memory replacement | Without |
|---|---|---|
| Cortex-A53 | 9.3 s | 25.4 s |
| Cortex-A72 | 4.6 s | 13.7 s |

Set `MACHO_RUN_PATCH=0` to turn the replacement off, for example to find out whether it causes a problem.

If your CPU lacks some of these features, `macho-run` prints a warning when a macOS, Mac Catalyst or simulator  
program starts. Programs for devices, such as those for iOS, run without this warning, because many of them  
are built for older CPUs and do not need these features. If they do, `macho-run` emulates them just the same.

A program that uses an unsupported instruction ends with status 111.

On a CPU older than ARMv8.4, a program with several threads can fail in rare cases, even with the emulation.  
Such a CPU may read or write a 16-byte value in two steps, while newer ones do it in one.  
Another thread can then see a value that is half old and half new.

[Native mode internals](../development/loader/native-mode.md#emulated-instructions) describes this and other limits.
