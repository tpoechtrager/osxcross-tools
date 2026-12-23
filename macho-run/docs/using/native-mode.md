# Native mode

On Linux, `macho-run` runs a program natively when the CPU and the kernel support it.  
Otherwise it uses [Unicorn](unicorn.md), which is much slower, and prints the reason.  
On macOS hosts it always uses Unicorn.

| Option | Effect |
|---|---|
| `--native` | Fail instead of falling back to Unicorn. |
| `--unicorn` | Always use Unicorn. |
| `--arch NAME` | Select a slice of a universal binary. |

Set `MACHO_RUN_QUIET=1` to hide the messages about Unicorn and missing CPU features.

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
  `macho-run` [emulates most of them](#missing-arm64-instructions) in native mode, so programs run, but some run slower.
- ARMv8.4 has nearly all of these instructions in hardware.  
  FP16, FHM and SHA3 are optional there, and `macho-run` emulates them if they are missing.
- `uname -m` prints `aarch64` on a 64-bit ARM system, and `lscpu` shows the CPU model and its features.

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

When the CPU lacks them, `macho-run` emulates the instructions of these features:  
LSE, RCpc, RCpc2, DotProd, SHA3, RDM, FP16, FHM, FCMA and JSCVT.

It lists the missing features when a program for macOS, Mac Catalyst or a simulator starts.  
Programs that use these instructions heavily run slower.

AES, PMULL, SHA1 and SHA2 are not emulated.  
A program that uses an unsupported instruction ends with status 111.

Without LSE2 (ARMv8.4), 16-byte atomic loads and stores can tear.  
See [Native mode internals](../development/native-mode.md#emulated-arm64-instructions) for other limits.
