# Native mode

This page describes how the loader selects the mode and how native mode runs a program.  
See [Native mode](../../using/native-mode.md) in the user guide for its options and requirements.

- [Selecting the mode](#selecting-the-mode)
- [The native helper](#the-native-helper)
- [Protocol](#protocol)
- [File calls](#file-calls)
- [Changing mappings](#changing-mappings)
- [Emulated instructions](#emulated-instructions)
- [Adding an instruction](#adding-an-instruction)

## Selecting the mode

[mode.cpp](../../../src/loader/driver/mode.cpp) selects native mode or Unicorn before the program is loaded.  
Native mode is the default. Unicorn runs the program in these cases:

- The host has a different CPU architecture.
- The program is 32-bit ARM, and the CPU has no 32-bit mode (AArch32).
- The program is arm64e, and the CPU has no pointer authentication.
- The program needs a fixed address that native mode cannot use:
  - below `vm.mmap_min_addr`, the lowest address that Linux lets a process map;
  - above `0xa0000000` in a 32-bit program, where the native helper lies.
- An option that only Unicorn supports is given, such as `--gdb` or `--check-align`.

With `--native`, the loader does not switch to Unicorn. It ends with status 118 and names the reason.  
`--native` and `--gdb` cannot be combined.

## The native helper

The program does not run in the loader process, because its addresses and its system calls would get mixed up  
with those of the loader. It runs in the native helper, a small static program without a C library.  
The helper lies at a fixed address that macOS programs do not use, and there is one for each architecture.

The kernel must not see the system calls of the program, because Darwin's numbers mean something else on Linux.  
The helper installs a seccomp filter that turns every system call from outside its own code into a `SIGSYS` signal.  
The signal handler passes the call on to the loader.

The memory of the program lies in memfds that both processes map.  
The loader can read and write it directly, without asking the helper.  
Read-only file mappings, such as the code of a dylib, are not copied.  
Both processes map the file until something writes to a page.

The helper does the following itself, without the loader:

- wait for a lock and wake other threads (`mrun_fwait`, `mrun_fwake`)
- read the clock, with real threads
- emulate [instructions that the CPU lacks](#emulated-instructions)

With real threads on x86_64, the C library calls functions in the image of the helper for:

- the clock
- the wake of other threads in the process
- `sched_yield`
- `membarrier`, for [fork](processes.md#caches-of-the-heap)
- `read`, `pread`, `lseek`, `fstat`, `open` and `close`, see [File calls](#file-calls)

The system calls in them raise no signal, because the seccomp filter allows system calls from the image.  
The C library gets the addresses with `mrun_direct` at startup.  
`mrun_direct` returns 0 without real threads and on other CPUs. The C library then makes a system call of the runtime.

With real threads on x86_64, the C library also reads two values that the loader keeps in memory shared with the program:

- the process ID, for `getpid`. Every process has a table of its own, the child of `vfork` too.
- the signal mask of each thread, for `setjmp` and `longjmp`. `longjmp` makes a system call only if it changes the mask.  
  The address is the result of `mrun_set_tp`. Only the thread itself changes its mask, in a system call or when it  
  takes a signal, so the loader writes it before it lets the thread go on (`NativeCpu::serve`).

The code of the helper is in [src/native-runner](../../../src/native-runner).  
The code for the loader's side is in [src/loader/cpu/native](../../../src/loader/cpu/native).

## Protocol

The loader and the helper talk through a socket that keeps message boundaries (`SOCK_SEQPACKET`).  
With real threads, every thread has its own socket.

The loader sends the registers and, if needed, a list of operations such as "map this memory".  
The helper then lets the program run and answers with the registers and the reason why it stopped:

- a system call
- a fault
- the end of a turn, with green threads
- the end of the thread

The comment at the top of [helper.c](../../../src/native-runner/helper.c) describes the messages.  
The operations are listed as `MappingOp` in [native.h](../../../src/loader/cpu/native/native.h).

Change both sides together when you change a message or an operation, and rebuild the helper with `make native`.

## File calls

With real threads on x86_64, `read`, `pread`, `lseek`, `fstat`, `open` and `close` reach the loader without `SIGSYS` and  
usually without the socket. The program and the loader use the record of the thread in shared memory  
([direct-call.h](../../../src/native-runner/direct-call.h)):

1. While the loader polls the socket of a thread, it also sets `LISTENING` in the record.
2. The stub in the C library jumps to `mrun_direct_call` in the helper. If `LISTENING` is set, the function writes the  
   registers to the record and clears the word. Otherwise it returns to the `syscall` instruction of the stub.
3. The loader copies the registers and handles the call like any other.
4. If only the result register has changed, the loader writes the result to the record.  
   Otherwise it sends the usual messages through the socket, for example for a signal handler or a new mapping.
5. If the messages come through the socket, or if the answer takes longer than 1500 polls, the function runs into `ud2`.  
   The `SIGILL` handler of the helper receives the messages. It sends nothing, so the loader never gets a call twice.

The loader stops listening before it sleeps. It clears `LISTENING` with an atomic exchange, as the program does, and the  
result tells whether a call has come first. In the same way, the program and the loader decide with an atomic operation  
on `ANSWER` whether a late answer goes through the socket. Nobody sleeps on these words.

With one CPU the loader does not poll, and all calls raise `SIGSYS`.

## Changing mappings

With real threads, other threads of the program run while the loader changes a mapping.  
It sends the change to the thread that made the call, together with a number.  
The threads of the helper apply the changes in the order of these numbers.

The helper keeps no list of mappings. The loader knows them all, and it is the only one that makes new ones.

## Emulated instructions

An arm64 CPU without a certain feature raises `SIGILL` for its instructions.  
The handler in the helper decodes the instruction, does its work and continues behind it.  
[Native mode](../../using/native-mode.md#missing-arm64-instructions) in the user guide lists the features.

This has some limits:

- Each emulated instruction costs a signal, which takes a few microseconds.
- An emulated 16-byte atomic load or store can be split into two on a CPU without LSE2.  
  Another thread can then see one old and one new half.
- A program can hang if it uses an emulated instruction between `ldxr` and `stxr`.  
  `ldxr` reads a value and reserves its address. `stxr` writes only if the reservation still exists.  
  Otherwise, the program starts again at `ldxr`.  
  The signal for the emulated instruction clears the reservation each time, so `stxr` never succeeds.
- Emulated floating-point instructions do not raise a signal, even if the program enabled traps.
- Emulated AES uses lookup tables, so its time depends on the data.
- A CPU without FP16 does not keep the `FZ16` bit of `FPCR`.  
  Very small half-precision numbers are then not rounded to zero.
- The handler has to read the instruction, so it cannot help in memory that is executable but not readable.

If the helper does not know the instruction, the program gets the `SIGILL`.  
Without a handler it ends with status 111, and the message names the missing feature if the loader knows it.

## Adding an instruction

1. Add a kind and its bit pattern to `a64_decode` in [insn-aarch64.h](../../../src/native-runner/insn-aarch64.h).
2. Add a case to `emulate_insn` in [emulate-aarch64.c](../../../src/native-runner/emulate-aarch64.c).  
   The calculation goes into the file for its group, for example `emulate-crypto-aarch64.c`.
3. Access the memory of the program only through [access-aarch64.S](../../../src/native-runner/access-aarch64.S).  
   If the address is invalid, the program then gets the fault, not the helper.
4. Add the feature to `missingArm64Features` in [host-features.cpp](../../../src/loader/cpu/host-features.cpp)  
   if it is new. The loader uses this list for its warning at startup.
5. Add tests in [tests/native-emulate](../../../tests/native-emulate).  
   `decode.c` tests the bit patterns and runs on every host, `emulate.c` runs the instructions on aarch64.

The helper has no C library, and the handler runs in the middle of the program.  
It must restore every register that the instruction does not change, including the SIMD registers and flags.
