# Pointer authentication

An arm64e program signs return addresses, function pointers and vtable pointers.  
It checks a signature before it uses the pointer, and a wrong one ends the program.

arm64 programs can contain some of these instructions too, for example with `-mbranch-protection=pac-ret`.  
On a CPU without pointer authentication, `macho-run` emulates them in native mode, but without a check.  
The rest of this page is about arm64e.

- [With and without checks](#with-and-without-checks)
- [Signing pointers](#signing-pointers)
- [Keys in native mode](#keys-in-native-mode)
- [Tests](#tests)

## With and without checks

Unicorn and [dynarmic](dynarmic.md#pointer-authentication) check the signatures of macOS programs.  
Such a program uses the runtime `arm64e-macos`, which `make rt` builds from an SDK that supports arm64e.

The program runs without checks in these cases:

- It runs in native mode.
- `--no-ptrauth` is set.
- It is a dynamic program for another platform than macOS.
- It links a dylib that only has an arm64 slice.
- The runtime `arm64e-macos` is missing.
- It is a static program without `__thread_starts`, the list of the pointers to sign.  
  `ld -static -threaded_starts_section` creates it.

The instructions then do nothing, and the loader writes pointers without signatures.  
It prints one line with the reason, but only for the first program and not for those that it starts.

`checkPointers` in [program.cpp](../../../src/loader/core/program.cpp) makes this decision before the program starts.  
It cannot change later. While signatures are checked, `dlopen` therefore refuses a dylib without an arm64e slice.

## Signing pointers

The loader does the work of dyld and signs the pointers in the data of an image.  
The file says for each pointer which key and which additional value to use.  
[binding.cpp](../../../src/loader/macho/binding.cpp) and [chained-fixups.cpp](../../../src/loader/macho/chained-fixups.cpp) collect them,  
and `writeAuthPointers` of the CPU backend signs and stores them.

Code that writes a pointer into the memory of the program has to consider the signature:

- **In the loader:** use `writeAuthPointers`. Use `stripPointer` before you use an address from the program.
- **In the C library:** use the macros in [mrun-ptrauth.h](../../../src/macho-runtime/include/mrun-ptrauth.h).  
  They do nothing in the other variants.

A signal handler and `thread_get_state` get the registers without signatures.  
A flag in the thread state tells the macros of the SDK about this.

## Keys in native mode

The CPU must know the instructions, because the program also uses those that an older CPU does not ignore.  
Linux switches the keys on by default, and the helper switches them off before the program starts.  
This needs Linux 5.13. The loader ends with status 118 if it does not work.

An arm64 program can load an arm64e dylib with `dlopen` in native mode only if it also links one.  
Otherwise the keys are still on, and they cannot be switched off while the program runs.

## Tests

- [tests/arm64e](../../../tests/arm64e) contains tests for signatures. They need a macOS SDK.  
  `tests/selftest.sh` also runs them if the architecture is arm64 or arm64e.
- `MACHO_RUN_ARCH=arm64e tests/selftest.sh` runs the normal tests as arm64e programs.
