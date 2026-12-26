# Debugging

This page shows how to find out why a program crashes, hangs or behaves differently than expected.

- [Which tool for which problem?](#which-tool-for-which-problem)
- [Finding a crash](#finding-a-crash)
- [Tracing system calls](#tracing-system-calls)
- [Ending a program that hangs](#ending-a-program-that-hangs)
- [Using LLDB](#using-lldb)
- [Using GDB](#using-gdb)
- [Debugger limits](#debugger-limits)
- [Options](#options)
- [Exit statuses](#exit-statuses)

## Which tool for which problem?

| Problem | Try |
|---|---|
| The program crashes. | [Find the line](#finding-a-crash), or use [LLDB](#using-lldb) or [GDB](#using-gdb) |
| It uses memory incorrectly, or the crash seems random. | [Sanitizers](sanitizers.md) |
| It cannot find a file, or a system function fails. | [`--trace`](#tracing-system-calls) |
| It hangs. | [`--timeout`](#ending-a-program-that-hangs) |
| `macho-run` itself reports an error. | [Exit statuses](#exit-statuses) |

Options of `macho-run` go before the program. Everything after the program is passed to it:

```sh
./macho-run --trace ./program --option-of-the-program
```

## Finding a crash

This program crashes if you start it without an argument:

```c
#include <stdio.h>

static int length(const char *text) {
  int n = 0;
  while (text[n])
    n++;
  return n;
}

int main(int argc, char **argv) {
  printf("%d\n", length(argv[1]));
  return 0;
}
```

Compile it with `-g` and run it with `--unicorn`, which prints the address of the crash after `pc=`:

```sh
x86_64-apple-darwinXX-clang -g crash.c -o crash
./macho-run --unicorn ./crash
```

```text
macho-run: read from unmapped memory, pc=0x100000637 sp=0x6fffeae0
```

`llvm-symbolizer` shows the function and the line for this address:

```sh
llvm-symbolizer --obj=crash 0x100000637
```

```text
length
crash.c:5:3
```

This works for addresses in the program itself, but not for those in a dylib.  
Use a debugger to see the callers and the values of variables.

## Tracing system calls

`--trace` prints every system call with its thread number, arguments and result:

```sh
./macho-run --trace ./program
./macho-run --trace=trace.txt ./program
```

The second command writes the trace to a file, so it does not mix with the output of the program.

```text
[1] Write(1, 0x400000390, 2) = 2
[1] Exit(0)
```

The trace also shows which programs are started.  
If the program calls `abort`, it ends with the addresses of the calling functions.

## Ending a program that hangs

`--timeout` ends the program after the given number of seconds. The exit status is then 117.

```sh
./macho-run --timeout 10 ./program
```

`--max-insns` ends it after a number of instructions, so it stops at the same point more reliably.  
It uses Unicorn and prints the address where the program stopped.

```sh
./macho-run --max-insns 1000000 ./program
```

## Using LLDB

With `--gdb`, `macho-run` waits for a debugger before it runs the program.  
The number is the port. It only accepts connections from the same computer.

```sh
./macho-run --gdb 1234 ./crash
```

Start LLDB in a second terminal:

```sh
lldb ./crash
```

```text
(lldb) target symbols add crash.dSYM/Contents/Resources/DWARF/crash
(lldb) gdb-remote 1234
(lldb) b main
(lldb) c
```

LLDB on Linux does not find the `.dSYM` directory by itself, so the first command loads it.  
You do not need it if there is no `.dSYM` directory and the object files still exist.

The program now stops in `main`. Enter `c` again, and LLDB shows the crash:

```text
* thread #1, stop reason = signal SIGSEGV
    frame #0: 0x0000000100000637 crash`length(text=0x0000000000000000) at crash.c:5:3
   3   	static int length(const char *text) {
   4   	  int n = 0;
-> 5   	  while (text[n])
```

`bt` shows the callers, and `p text` the value of a variable.

LLDB needs support for XML (libxml2). LLDB 20.1 and 21.1 have been tested.

## Using GDB

GDB needs support for Mach-O files and for the architecture of the program.  
Start the program with `--gdb` as [above](#using-lldb), then run GDB in a second terminal:

```sh
gdb ./crash
```

```text
(gdb) set osabi none
(gdb) target remote 127.0.0.1:1234
(gdb) b main
(gdb) c
```

GDB finds the `.dSYM` directory by itself.  
Without `set osabi none`, it does not see the dylibs. GDB 18.1 has been tested.

## Debugger limits

- The debugger only works with Unicorn. `--gdb` and `--native` cannot be combined.
- After `fork`, the child runs without the debugger. `exec` ends the debugging session.
- If a thread waits in a system call during a single step, the debugger stops in another thread.
- LLDB notices a dylib loaded with `dlopen` only the next time the program stops.

## Options

Finding errors:

| Option | Effect |
|---|---|
| `--trace[=FILE]` | Print every system call to stderr, or write it to FILE. |
| `--gdb PORT` | Wait for LLDB or GDB. With port 0, `macho-run` chooses a free port and prints it. Uses Unicorn. |
| `--check-align` | Report unaligned memory accesses of 32-bit `ARM` programs. Very slow. Uses Unicorn. |
| `--timeout S` | End the program after S seconds. |
| `--max-insns N` | End the program after N instructions. Uses Unicorn. |

Choosing how the program runs:

| Option | Effect |
|---|---|
| `--native` | Run in [native mode](native-mode.md), or fail if this is not possible. |
| `--unicorn` | Run under [Unicorn](unicorn.md). |
| `--arch NAME` | Run this architecture of a universal binary, for example `arm64` or `x86_64`. |
| `--cpu NAME` | Emulate another [CPU model](unicorn.md#cpu-models). Uses Unicorn. |
| `--no-ptrauth` | Do not check the pointer signatures of an `arm64e` program. |
| `--stack-mb N` | Set the stack size of the main thread in MiB. The default is 8. |

Environment of the program:

| Option | Effect |
|---|---|
| `--env NAME=value` | Set an environment variable. You can repeat this option. |
| `--clean-env` | Only pass the variables set with `--env`. |
| `--lib-dir DIR` | Also search for dylibs in DIR. You can repeat this option. |

Getting the same result on every run:

| Option | Effect |
|---|---|
| `--fixed-clock` | Let the clock start at 0 and barely advance. `MACHO_RUN_FIXED_CLOCK=1` does the same. |
| `--green-threads` | Run only one thread at a time in native mode. Unicorn always does this. |
| `--slice N` | Switch threads after N instructions. The default is 20000. Uses Unicorn. |
| `--slice-us US` | Switch threads after US microseconds with `--green-threads`. The default is 1000. |

## Exit statuses

`macho-run` returns the exit status of the program.  
It uses these numbers if something goes wrong:

| Status | Meaning |
|---|---|
| 2 | Wrong option of `macho-run` |
| 111 | The CPU does not know an instruction |
| 112 | Read from an invalid address |
| 113 | Write to an invalid address |
| 114 | Jump to an invalid address |
| 115 | Access that the memory protection forbids, for example a write to a constant |
| 116 | Unaligned access found by `--check-align` |
| 117 | Limit of `--timeout` or `--max-insns` reached |
| 118 | The program cannot be loaded, for example because a dylib is missing |
| 119 | Internal error of `macho-run` |
| 120 | System call that `macho-run` does not support |
| 121 | Other CPU exception, for example a breakpoint instruction |
| 122 | All threads wait for each other |
| 134 | The program called `abort` |

A program can return the same numbers itself. If `macho-run` ended it, there is also a message on stderr.
