# Native mode internals

- [Mode selection](#mode-selection)
- [Address limits](#address-limits)
- [Emulated arm64 instructions](#emulated-arm64-instructions)
- [binfmt_misc entries](#binfmt_misc-entries)

See [Native mode](../using/native-mode.md) for the options and CPU requirements.

## Mode selection

`driver/mode.cpp` selects the mode before the loader starts the guest.  
Unicorn runs the programs that the host cannot run:

- programs for an architecture that the host lacks
- 32-bit `ARM` programs on a CPU without AArch32
- `arm64e` programs on a CPU without pointer authentication
- programs outside the [address limits](#address-limits)

`--gdb`, `--check-align`, `--cpu`, `--max-insns` and `--slice` select Unicorn,  
unless `--native` is set.  
With `--native`, `--gdb` is an error.  
`--native` and `--unicorn` are mutually exclusive.

A guest program can launch another Mach-O executable.  
The loader then selects the mode again for that executable, unless either mode was forced.

## Address limits

Fixed segments below `vm.mmap_min_addr` fall back to Unicorn.  
The loader can relocate a PIE above that limit.

For `i386` and 32-bit `ARM`, fixed segments extending above `0xa0000000` also fall back.  
32-bit kernels with a 2G/2G address split are unsupported.

With `--native`, these address limits cause status 118.

## Emulated arm64 instructions

The helper emulates missing instructions in its `SIGILL` handler.  
On the RK3399, an emulated instruction took about 4 µs on a Cortex-A72 and 7 µs on a Cortex-A53.

- Unaligned emulated atomics raise `SIGBUS`.
- 16-byte atomic loads and stores can tear without LSE2.
- An `ldxr`/`stxr` loop with an emulated instruction between the two never completes.
- An emulated atomic can wait for a contended word. On the RK3399 the measured wait reached 90 ms.
- The handler cannot emulate instructions in execute-only memory protected by EPAN.
- Emulated floating-point instructions do not raise a signal for enabled floating-point traps.
- Emulated AES uses lookup tables, so its timing depends on the data.
- A signal handler shares the emulated DIT and SSBS bits with the code it interrupted.
- A CPU without FP16 does not retain `FPCR.FZ16`, so half-precision subnormals are not flushed to zero.

An unhandled `SIGILL` ends the guest with status 111.  
The diagnostic names the missing CPU feature when the loader can identify it.

## binfmt_misc entries

`tools/binfmt.sh` registers `macho-binfmt`, a symlink to the loader that `make loader` creates.  
See [Run Mach-O files directly](../using/binfmt.md) for its use.  
`-i PATH` selects another interpreter.

The four entries match the first 8 bytes of a file.

| Entry | Matches |
|---|---|
| `macho-run-64` | thin `x86_64` and `arm64` (`MH_MAGIC_64`, CPU type 0x01000007 or 0x0100000c) |
| `macho-run-32` | thin 32-bit `ARM` and `arm64_32` (`MH_MAGIC`, CPU type 0x0c or 0x0200000c) |
| `macho-run-i386` | thin `i386` (`MH_MAGIC`, CPU type 7) |
| `macho-run-fat` | universal files (`0xcafebabe` or `0xcafebabf`) with at most 31 architectures |

A Java class file starts with the same bytes as a universal file: `0xcafebabe`, then a version.  
The mask requires the last byte of the architecture count to be below 32.  
The major version of a class file is at least 45, so no class file matches.

The entries use the flags `P` and `O`.

- `P` keeps the original `argv[0]`.  
  Without it the kernel replaces `argv[0]` with the full path.  
  A program that looks at its own name, such as `clang++`, then sees the wrong one.  
  The kernel runs `macho-binfmt PATH ARGV0 ARG...`.
- `O` makes the kernel open the file and pass the descriptor.  
  The loader reads the program from it, so a file that you can execute but not read starts too.  
  The loader reads dylibs and other files by path as usual.
- `C` is not used.  
  It would run the loader with the setuid and setgid credentials of the file.
- `-F` adds `F`: the kernel opens `macho-binfmt` at registration.  
  Without it, the kernel looks up the path in the namespace of the process that starts the program.

[binfmt-magic.sh](../../tests/binfmt-magic.sh) applies the masks to generated headers  
and to files that you name. `make check` runs it.

`unshare -Urm` gives a shell with its own binfmt_misc mount.  
With Linux 6.7 or later, `tools/binfmt.sh register` works there without root.  
[binfmt-run.sh](../../tests/binfmt-run.sh) does that and checks `argv[0]`, arguments,  
the environment, the exit status and an unreadable file.
