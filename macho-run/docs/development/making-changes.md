# Making changes

This page shows where to start for common changes. [Overview](overview.md) explains the parts of `macho-run`.

- [After a change](#after-a-change)
- [Adding a C library function](#adding-a-c-library-function)
- [Adding other things](#adding-other-things)
- [Rules for all changes](#rules-for-all-changes)

## After a change

| Changed files | Build with |
|---|---|
| `src/loader` | `make loader` |
| `src/native-runner` | `make native` |
| `src/macho-runtime` | `make rt` |

`make rt` builds every variant whose SDK is in `sdks/`, which takes a while.  
[Build only some of them](targets.md#building-a-single-variant) while you work on a change:

```sh
MACHO_RUN_VARIANTS="x86_64:macos arm64:macos" make rt
```

Dynamically linked programs use the new C library at the next start.  
Statically linked programs contain their own copy and have to be linked again.

Then run the [self-tests](testing.md) for the architectures that your change affects.

## Adding a C library function

If a program needs a missing function, the loader names it and ends with status 118.

1. **Find out how macOS behaves.** The man page and the header of the SDK are a start.  
   Error numbers and special cases are often not documented, so run a small test program on a Mac if you can.
2. **Choose a file** in [libc](../../src/macho-runtime/libc). The directories are sorted by subject.  
   Use a file of its own if programs might replace the function,  
   see [One function per file](runtime/c-library.md#one-function-per-file).
3. **Add a new file to `build.sh`.** Most files are in the long list near the top, without `.c`.  
   Two files must not have the same name, even in different directories.
4. **Write a test** in [tests/selftest](../../tests/selftest) and add it to `selftest.sh`.

Example for a small function:

```c
int example_np(int value) {
  if (value < 0) {
    errno = EINVAL;
    return -1;
  }

  return value;
}
```

It needs no export list, because `libsystem` exports all global functions.  
Mark internal functions as `static`, or start their name with `mrun_` if other files need them.

Also consider these points:

- **Threads:** protect shared data with a [lock](runtime/c-library.md#locks), and register it for `fork`.
- **Old SDKs:** the header of an old SDK may not declare the function.  
  Put it into an `#ifdef`, or add what is missing to `mrun-old-sdk.h`.
- **Callbacks:** do not call functions of the program while you hold a lock.
- **Code from other projects:** check the license first and add it to [Licenses](licenses.md).

## Adding other things

- **System call:** [Adding a system call](loader/system-calls.md#adding-a-system-call)
- **arm64 instruction:** [Adding an instruction](loader/native-mode.md#adding-an-instruction)
- **`sysctl` value:** [Where the values come from](runtime/system-information.md#where-the-values-come-from)
- **Library in `/usr/lib`:** [Adding an optional library](runtime/dylibs.md#adding-an-optional-library),  
  or [Adding a stand-in](runtime/dylibs.md#adding-a-stand-in) if the program needs only a few functions
- **Lock in the C library, or a thread in the loader:** [Changing the fork code](loader/processes.md#changing-the-fork-code)

## Rules for all changes

- **Behave like macOS**, also for errors. If this is not possible, fail with a clear error instead of ignoring  
  the problem, and add the difference to [Differences from macOS](differences.md).
- **Think of all modes:** native mode with real threads, green threads and Unicorn.  
  Code that works in one of them can fail in the others.
- **Think of 32-bit programs.** Pointers and `long` have 4 bytes there, and a structure can have another layout.
- **Do not trust values from the program.** An invalid pointer has to give `EFAULT` or a fault of the program.  
  It must not crash the loader.
