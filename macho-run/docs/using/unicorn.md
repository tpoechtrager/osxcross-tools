# Unicorn

Unicorn emulates the CPU, so `macho-run` can run programs for another architecture.  
An `arm64` program can run on an `x86_64` host, but much slower than in [native mode](native-mode.md).

On macOS hosts, `macho-run` always uses Unicorn.  
On Linux, it does so when a program cannot run natively or when you pass `--unicorn`.

## Options

These options select Unicorn.

| Option | Use |
|---|---|
| `--cpu NAME` | Emulate another CPU model. |
| `--gdb PORT` | Debug with LLDB or GDB. Not available in native mode. |
| `--max-insns N` | Stop after N instructions. |
| `--check-align` | Find unaligned accesses on 32-bit `ARM`. |
| `--slice N` | Change how many instructions a thread runs per turn. |

See [Debug a failing test](debugging.md) for details.

## Limits

- `x86_64h` programs do not run, because Unicorn lacks AVX.
- The threads of a program take turns on one host CPU.
- `open` of a FIFO that waits for the other end stops all threads of the program.
- Unicorn can miss unaligned accesses on `ARM` and unaligned `movaps` on `x86_64`.  
  `--check-align` covers selected 32-bit `ARM` instructions only.

See [Known limits](limits.md) for limits that apply to both modes.
