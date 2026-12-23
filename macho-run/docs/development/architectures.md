# Selecting an architecture

- [Universal binaries](#universal-binaries)
- [`arm64e` and pointer authentication](#arm64e-and-pointer-authentication)

## Universal binaries

A universal binary contains several versions of the same program, called slices.  
Use `--arch` to select one explicitly.  
If the file lacks that slice, the loader exits with status 118.

```sh
./macho-run --arch arm64 ./program
```

Under Unicorn, the loader looks for a slice in this order.

1. 32-bit `ARM`
2. `arm64` (preferred over `arm64e` unless you request `--arch arm64e`)
3. `arm64_32`
4. `x86_64`
5. `i386`

`--cpu` gives preference to the selected CPU.  
In [native mode](../using/native-mode.md), the loader prefers the host architecture.  
On `x86_64`, it tries `x86_64h` if the CPU supports it, then `x86_64` and `i386`.  
Unicorn never runs `x86_64h`.

The loader selects a matching slice for each dynamic library.  
On 32-bit `ARM` it chooses the
most capable subtype the CPU supports (`armv7s`, `armv7`, then `armv6`).  
An `arm64e` program uses the `arm64e` slice when available and falls back to `arm64`.  
In native mode on a CPU that supports `x86_64h`, `x86_64` programs also prefer the `x86_64h` slice, as on macOS.

## `arm64e` and pointer authentication

An `arm64e` program signs its function pointers, return addresses and vtable pointers, and checks the
signatures before it uses them.  
A program for macOS runs in one of two modes:

- Under Unicorn the CPU checks the signatures.  
  The program uses the runtime `arm64e-macos`, which
  `make rt` builds from a MacOSX SDK with `arm64e`.  
  A pointer with a wrong signature ends the program with
  SIGSEGV (status 112 to 114), or with SIGTRAP (121) where Clang has put a check behind the
  authentication.  
  The message names the key:

  ```
  macho-run: pointer authentication failed: wrong signature (key IA) of the pointer to 0x100003df4, instruction fetch ...
  ```

- Without authentication the loader writes unsigned pointers, the instructions do nothing, and the
  `arm64` runtime serves (that for `arm64e` when only an `arm64` dylib is the reason).  
  The loader says so in one line on stderr, but not again for the programs that
  the program starts.  
  This is the mode of `--native`, of `--no-ptrauth`, of dyld-linked programs for
  other platforms than macOS, of a program that links an `arm64` dylib, and of a program whose runtime
  `arm64e-macos` is missing.  
  A static program needs `ld -static -threaded_starts_section` for the
  checks; without that option ld64 leaves the signatures out.

A library that `arm64e-macos` lacks comes from `arm64-macos`, which means without authentication.  
While signatures are checked, `dlopen` refuses an `arm64` dylib.  
`--no-ptrauth` runs such a program.

An `arm64` program can link `arm64e` dylibs, or open universal ones without an `arm64` slice.  
They run without authentication, and the loader says nothing.  
With `--native`, `dlopen` of one works only if the program
also links an `arm64e` dylib: the keys can be switched off before the program starts, not later.

`--native` needs a CPU with the instructions (FEAT_PAuth, ARMv8.3), also when the kernel has them
switched off (`arm64.nopauth`).  
Where the kernel has the keys on, the helper switches them off, for which it needs Linux 5.13.  
If one of the two is missing, the program ends with status 118 and a message.

- Unicorn computes a signature in about 0.3 us, so a call with a signed return address costs 0.7 us
  more.  
  Use `--no-ptrauth` for a program that makes many calls.
- The keys are constants, the same for every run.  
  A fork child keeps them, and so do pointers in
  memory that processes share.
- As on macOS, the signature of a data pointer has only 7 bits: 1 of 128 wrong signatures is not
  noticed.  
  That of a code pointer has 15 bits.
- The loader reads the chained pointer formats 1, 9 and 12 and the opcodes that programs for macOS 11
  and older have (`BIND_OPCODE_THREADED`).
- A signal handler gets the registers of the program without signatures, with the flag in the thread
  state that tells the `arm_thread_state64_get_pc` family so.  
  `thread_get_state` does the same.
- A program that puts code into memory itself has to sign the pointer to it, as on macOS.

The tests are in [tests/arm64e/](../../tests/arm64e/) (run by `tests/selftest.sh` for `arm64`), and
`MACHO_RUN_ARCH=arm64e tests/selftest.sh` runs the `arm64` tests as `arm64e` programs.  
To run the first on a host without an SDK, copy the directory that they were built into:

```sh
ARM64E_OUT=$PWD/arm64e tests/arm64e/run.sh -v                                # builds and runs
ARM64E_OUT=$PWD/arm64e ARM64E_PREBUILT=1 MACHO_RUN_NATIVE=1 tests/arm64e/run.sh -v  # on the other host
```
