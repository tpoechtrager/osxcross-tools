# Debugger support

With `--gdb`, the loader speaks the GDB remote protocol, which LLDB understands too.  
See [Debugging](../../using/debugging.md#using-lldb) for how to use it.

- [How it works](#how-it-works)
- [What the debugger can do](#what-the-debugger-can-do)
- [Signals](#signals)
- [Special cases](#special-cases)

## How it works

The stub runs in the execution loop of the loader, between two runs of Unicorn. This is why it does not work in native mode.  
The program stops at its first instruction, in the startup code of the runtime, until a debugger connects.

The stub describes the registers in XML and sends the list of images with their addresses.  
The debugger reads the symbols from the files on the host.

The code is in [src/loader/debugger](../../../src/loader/debugger), and  
[gdb-stub.h](../../../src/loader/debugger/gdb-stub.h) says which file does what.  
`gdbstub_check` in [selftest.sh](../../../tests/selftest.sh) tests it with LLDB and GDB.

## What the debugger can do

- read and write memory and registers, including those of the FPU and SIMD unit
- set breakpoints. They are hooks of Unicorn, so the code in memory does not change
- set watchpoints for reads and writes. The program stops after the access
- run single steps and interrupt the program with Ctrl+C
- list the threads with their registers

If the debugger detaches, the program continues without it.  
If the debugger kills the program, the loader ends with status 137.

## Signals

The program stops at the signal of a fault, `__builtin_trap` or `brk`.

- If the debugger continues with a signal, the program gets the signal of the fault.  
  The number that the debugger sends does not matter.
- If it continues without a signal, the instruction runs again.

## Special cases

- After `dlopen` and `dlclose`, GDB gets a stop with the reason `library:`. It reads the new list and continues by itself,  
  so a breakpoint in the new dylib works.
- LLDB does not read memory inside `__PAGEZERO`, but the loader keeps stacks below 4 GB.  
  The stub therefore reports that the `__PAGEZERO` of a 64-bit program ends at `0x20000000`.
