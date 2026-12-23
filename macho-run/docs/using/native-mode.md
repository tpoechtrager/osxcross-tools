# Native execution and Unicorn

- [Mode selection](#mode-selection)
- [Hosts and programs](#hosts-and-programs)
- [Missing CPU features](#missing-cpu-features)
- [Run Mach-O files directly](#run-mach-o-files-directly)

## Mode selection

On Linux, `macho-run program` uses a slice the host can run natively.  
Unicorn handles other architectures, 32-bit ARM on a CPU without AArch32, `arm64e` without pointer authentication, and fixed segments outside the native address range.  
On macOS hosts, `macho-run` uses Unicorn.

| Option | Effect |
|---|---|
| `--native` | Require native execution. An incompatible program fails instead of falling back. |
| `--unicorn` | Always use Unicorn. |
| `--gdb`, `--check-align`, `--cpu`, `--max-insns`, `--slice` | Select Unicorn unless `--native` is set. With `--native`, `--gdb` is an error and the other options do not select Unicorn. |
| `--arch NAME` | Select a slice, then choose the mode for that slice. |

`--native` and `--unicorn` are mutually exclusive.  
Guest programs that launch another Mach-O executable get a fresh mode decision for that executable, unless either mode was forced.

When Unicorn is selected automatically, stderr gives the reason.

```text
macho-run: arm64 program on an x86_64 host: running in Unicorn (much slower).
```

Set `MACHO_RUN_QUIET=1` to suppress this notice and the missing-feature warning.  
Diagnostics use color when stderr is a terminal and `TERM` is set to something other than `dumb`. Set `NO_COLOR=1` to turn it off.

The guest inherits the host environment.  
`--env NAME=value` adds or replaces a variable.  
With `--clean-env`, only variables supplied by `--env` are passed to the guest.

## Hosts and programs

On `x86_64` Linux, `x86_64` and `i386` can run natively.  
For `i386` on a 64-bit kernel, enable `CONFIG_IA32_EMULATION`.  
On `aarch64` Linux, `arm64`, `arm64e` and `arm64_32` can run natively, with pointer authentication required for `arm64e`.  
32-bit ARM needs AArch32 and `CONFIG_COMPAT` on a 64-bit kernel.

A 32-bit build runs `i386` or 32-bit ARM programs natively on compatible hosts.  
64-bit programs use Unicorn.  
32-bit kernels with a 2G/2G address split are unsupported.

Fixed segments below `vm.mmap_min_addr` fall back to Unicorn.  
The loader can relocate a PIE above that limit.  
For `i386` and 32-bit ARM, fixed segments extending above `0xa0000000` also fall back.  
With `--native`, these address limits cause status 118.

## Missing CPU features

Native `arm64` execution on Linux emulates instructions for LSE, RCpc, RCpc2, DotProd, SHA3, RDM, FP16, FHM, FCMA and JSCVT when the CPU lacks them.  
For macOS, Mac Catalyst and simulator programs, the loader lists the missing features before starting.  
On a CPU missing all ten features, it prints the following warning, followed by a blank line.

```text
macho-run: Your CPU lacks LSE, RCpc, RCpc2, DotProd, SHA3, RDM, FP16, FHM, FCMA and JSCVT. macho-run emulates these instructions (slower).
An ARMv8.4+ host CPU is recommended. Use --unicorn to emulate a compatible CPU (much slower).
```

On the RK3399, an emulated instruction took about 4 µs on a Cortex-A72 and 7 µs on a Cortex-A53.

- Unaligned emulated atomics raise `SIGBUS`.
- 16-byte atomic loads and stores can tear without LSE2.
- An `ldxr`/`stxr` loop with an emulated instruction between the two never completes.
- An emulated atomic can wait for a contended word. On the RK3399 the measured wait reached 90 ms.
- The handler cannot emulate instructions in execute-only memory protected by EPAN.
- Emulated floating-point instructions do not raise a signal for enabled floating-point traps.
- A CPU without FP16 does not retain `FPCR.FZ16`, so half-precision subnormals are not flushed to zero.

An `x86_64h` slice needs AVX, AVX2, FMA, F16C, BMI1, BMI2, LZCNT and MOVBE.  
Without those features it exits with status 118. A universal binary with a plain `x86_64` slice can use that slice.

An unhandled `SIGILL` ends the guest with status 111.  
The diagnostic names the missing CPU feature when the loader can identify it.

## Run Mach-O files directly

On Linux, binfmt_misc can start Mach-O files without `macho-run` in front: `./clang --version`, or
`clang` found through `PATH`.  
The kernel then starts `macho-binfmt`, a symlink to the loader that
`make loader` creates, with the path of the file.  
Check that binfmt_misc is available:

```sh
tools/binfmt.sh status
```

If it says that binfmt_misc is not mounted, mount it as root with
`mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc`.  
The kernel needs to be built with `CONFIG_BINFMT_MISC`, which an Android kernel may lack.

Register the entries as root, with `-n` to see first what would be done.  
Remove them again with `unregister`.

```sh
tools/binfmt.sh -n register
sudo tools/binfmt.sh register
sudo tools/binfmt.sh unregister
```

Registrations are lost at reboot.  
For a permanent one, write the entries for systemd-binfmt and let it load them:

```sh
tools/binfmt.sh conf | sudo tee /etc/binfmt.d/macho-run.conf
sudo systemctl restart systemd-binfmt
```

The interpreter path in the entries is the absolute path of `macho-binfmt`, so register again after
you move the directory.  
`-i PATH` selects another interpreter.

**Entries.**  
The four entries match the first 8 bytes of a file:

| Entry | Matches |
|---|---|
| `macho-run-64` | thin `x86_64` and `arm64` (`MH_MAGIC_64`, CPU type 0x01000007 or 0x0100000c) |
| `macho-run-32` | thin 32-bit `ARM` and `arm64_32` (`MH_MAGIC`, CPU type 0x0c or 0x0200000c) |
| `macho-run-i386` | thin `i386` (`MH_MAGIC`, CPU type 7) |
| `macho-run-fat` | universal files (`0xcafebabe` or `0xcafebabf`) with at most 31 architectures |

A Java class file starts with the same bytes as a universal file: `0xcafebabe`, then a version.  
The mask requires the last byte of the architecture count to be below 32, and the major version of a
class file is at least 45, so no class file matches.  
[binfmt-magic.sh](../../tests/binfmt-magic.sh) applies the masks to generated headers
and to files that you name.

**Flags.**  
The entries use `P` and `O`:

- `P` keeps the original `argv[0]`.  
  Without it the kernel replaces `argv[0]` with the full path, and
  a program that looks at its own name (a multi-call tool, `clang++`, Clang's driver mode) sees the
  wrong one.  
  The kernel runs `macho-binfmt PATH ARGV0 ARG...`.
- `O` makes the kernel open the file and pass the descriptor.  
  The loader reads the program from it,
  so a file that you can execute but not read starts too.  
  The loader reads dylibs and other files
  by path as usual.
- `C` is not used.  
  It would run the loader with the setuid and setgid credentials of the file.
- `-F` adds `F`: the kernel opens `macho-binfmt` at registration.  
  That makes it work in chroots
  and containers where the path does not exist.  
  A rebuilt loader takes effect only after you
  register again.

Direct execution uses the same mode selection, diagnostics and inherited environment as `macho-run`.  
Set `MACHO_RUN_UNICORN=1` to force Unicorn for direct execution.  
Use the `macho-run` command to pass options such as `--arch` or `--env`.

To try it without root, `unshare -Urm` gives a shell with its own binfmt_misc mount (Linux 6.7 or
later) in which `tools/binfmt.sh register` works.  
[binfmt-run.sh](../../tests/binfmt-run.sh) does that and
checks `argv[0]`, arguments, the environment, the exit status and an unreadable file.  
`make check` runs only the magic test.

On an Android phone with an Arch chroot, binfmt_misc is part of the kernel, not of the chroot.  
Check
`grep binfmt /proc/filesystems` and `ls /proc/sys/fs/binfmt_misc` from inside the chroot as root.  
If the directory is missing, mount it as above.  
The kernel looks up the interpreter path in the namespace of the process that starts the program.  
If that namespace does not see the chroot's files, register with `-F`.  
This is not tested.
