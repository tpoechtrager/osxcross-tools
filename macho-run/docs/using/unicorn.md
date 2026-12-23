# Unicorn

Unicorn emulates the CPU, so `macho-run` can run programs for another architecture.  
An `arm64` program can run on an `x86_64` host, but much slower than in [native mode](native-mode.md).

`macho-run` uses it when a program cannot run natively or when you pass `--unicorn`.

## Options

These options select Unicorn.

| Option | Use |
|---|---|
| `--cpu NAME` | Emulate another [CPU model](#cpu-models). |
| `--gdb PORT` | Debug with LLDB or GDB. Not available in native mode. |
| `--max-insns N` | Stop after N instructions. |
| `--check-align` | Find unaligned accesses on 32-bit `ARM`. |
| `--slice N` | Change how many instructions a thread runs per turn. |

See [Debug a failing test](debugging.md) for details.

## CPU models

The CPU model decides which instructions a program can use.  
Without `--cpu`, `macho-run` picks the default for the architecture of the program.  
With an older model, a program can fail because the CPU lacks an instruction it needs.

| Architecture | Default | Other models |
|---|---|---|
| `armv6` | `1176` | `a7`, `a8`, `a9`, `a15` |
| `armv7` | `a8` | `1176`, `a7`, `a9`, `a15` |
| `armv7s` | `a15` | `1176`, `a7`, `a8`, `a9` |
| `armv7k` | `a7` | `1176`, `a8`, `a9`, `a15` |
| `arm64`, `arm64e`, `arm64_32` | `max` | `a53`, `a57`, `a72` |
| `x86_64` | `haswell` | `nehalem`, `skylake`, `qemu64` |
| `i386` | `penryn` | `coreduo`, `core2duo` |

## Limits

- `x86_64h` programs do not run, because Unicorn lacks AVX.
- The threads of a program take turns on one host CPU.
- `open` of a FIFO that waits for the other end stops all threads of the program.
- Unicorn can miss unaligned accesses on `ARM` and unaligned `movaps` on `x86_64`.  
  `--check-align` covers selected 32-bit `ARM` instructions only.

See [Known limits](limits.md) for limits that apply to both modes.
