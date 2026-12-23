# Debug a failing test

Put loader options before the executable.  
Everything after it goes into the program's `argv`.

| Option | Effect |
|---|---|
| `--timeout S` | Stop after S seconds of wall time (default 0: no limit). A program that waits in a host call, such as a `read` from a pipe, ends about a second later. |
| `--max-insns N` | Select Unicorn. Stop after N instructions. Useful for reproducing a loop at the same instruction. |
| `--env NAME=value` | Add or replace a variable in the inherited environment. Repeat for more variables. |
| `--clean-env` | Pass only the variables supplied by `--env`. |
| `--lib-dir DIR` | Search DIR after the paths recorded in the binary. Repeat for more directories. |
| `--trace[=FILE]` | Log every system call (thread, name, arguments, result), process launches and the frame chain on `abort()` to stderr, or to FILE. |
| `--gdb PORT` | Select Unicorn. Wait for [LLDB or GDB](#debug-with-lldb-or-gdb) on 127.0.0.1:PORT before the first instruction (0: a free port, which the loader prints). Unicorn only. |
| `--stack-mb N` | Set the main thread's stack size in MiB (default 8). |
| `--arch NAME` | Run the [slice](../development/architectures.md#universal-binaries) NAME of a universal binary: `armv6`, `armv7`, `armv7s`, `armv7k`, `arm64`, `arm64e`, `arm64_32`, `x86_64`, `x86_64h` or `i386`. |
| `--no-ptrauth` | Run an `arm64e` program without [pointer authentication](../development/architectures.md#arm64e-and-pointer-authentication). |
| `--cpu NAME` | Select Unicorn. Override the [default CPU](../building/sdks.md#pick-an-sdk). Other models include `a9`, `a53`, `a57`, `a72`, `nehalem`, `skylake` and `qemu64`, and for `i386` `coreduo` (the first Intel Macs) and `core2duo`. |
| `--check-align` | Select Unicorn. Check alignment on 32-bit `ARM` for instructions such as `ldrd`, `stm` and `vldm`. This slows execution considerably. |
| `--slice N` | Select Unicorn. Give each runnable thread N instructions per turn (default 20000). |
| `--slice-us US` | In native mode with `--green-threads`, give each runnable thread US microseconds per turn (default 1000). |
| `--fixed-clock` | Use deterministic clocks. `time` and `gettimeofday` return 0 and `clock_gettime` advances by one microsecond for every reading. The environment variable `EMU_FIXED_CLOCK=1` does the same. Use it when output must be the same on every run. |
| `--green-threads` | In native mode, schedule guest threads on one CPU. Unicorn already does this. |
| `--unicorn` | Emulate the CPU with Unicorn. |
| `--native` | Require native execution on Linux or fail. |

The loader returns the program's exit status.  
`abort()` gives 134.  
For loader failures, check stderr for the `macho-run:` diagnostic as well as the status.  
A test can return the same number.  
These statuses are those of the program that you start.  
A child of the program that ends by a fault
(of `fork` or of `posix_spawn`) ends by the signal of the fault, so that `wait`, `waitpid` and
`waitid` in the parent report it, as on macOS.  
The `macho-run:` line still goes to stderr.

| Status | Meaning |
|---|---|
| 2 | Invalid loader arguments |
| 111 | Undefined instruction |
| 112, 113, 114 | Read, write or instruction fetch at an unmapped address, respectively |
| 115 | Memory protection fault |
| 116 | Unaligned access detected by `--check-align` |
| 117 | Time or instruction limit reached |
| 118 | Unsupported image, missing dylib or unresolved import |
| 119 | Internal error or missing loader executable |
| 120 | Unsupported system call |
| 121 | Other CPU exception, e.g. `bkpt` |
| 122 | Deadlock |

## Debug with LLDB or GDB

`macho-run --gdb PORT` serves the GDB remote protocol on 127.0.0.1:PORT.  
The program stops before its first
instruction, in the startup code of the runtime, until a debugger connects and continues it.  
Compile with `-g` and
keep the object files (or run `dsymutil`): the debugger reads the DWARF of the program from them.

```sh
./macho-run --gdb 1234 tmp/prog arg &
lldb -o "gdb-remote 1234" -o "b main" -o c tmp/prog
```

LLDB gets the images (the program, its dylibs and the C library image of the runtime) with their addresses and
finds their symbols.  
LLDB must be built with libxml2: the stub describes the registers in XML.  
GDB needs a build for the
architecture (such as `gdb-multiarch`) with Mach-O support; `set osabi none` before `target remote` makes it take the
dylibs from the stub, otherwise it only knows the program.  
Tested with LLDB 21.1 and GDB 18.1.

```sh
gdb -ex "set osabi none" -ex "target remote 127.0.0.1:1234" -ex "b main" -ex c tmp/prog
```

The stub has registers (the general ones and those of the FPU and SIMD unit), memory, breakpoints (hooks of
Unicorn, the code stays unchanged), watchpoints for writes, reads or both (they stop after the access), single steps, interrupts (Ctrl-C), the threads of the scheduler with their own
registers, and stops for the signals of faults, `__builtin_trap` and `brk`.  
Continuing with a signal (`signal SIGSEGV`
in GDB) passes the signal of the fault to the program, whatever number the debugger names; continuing without one
runs the instruction again.  
Detaching lets the program run on without a debugger, and killing ends the loader with
137. See [gdbstub_check in selftest.sh](../../tests/selftest.sh) for the tested commands.

Limits:

- Unicorn only: `--native` rejects `--gdb`.
- A stepped thread may block in a system call; the step then stops in the thread that runs next.
- After `dlopen` and `dlclose`, GDB gets a stop that names the new list of images (`library:`), reads the list and
  continues by itself, so a pending breakpoint in the new dylib works.  
  LLDB learns of new images at its next stop.
- A child of `fork` runs without the debugger, and `exec` ends the session.
- LLDB never reads inside `__PAGEZERO`.  
  Because macho-run keeps stacks below 4 GB, the stub reports the
  `__PAGEZERO` of a 64-bit program as ending at 0x20000000.
