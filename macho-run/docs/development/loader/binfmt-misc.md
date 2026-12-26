# binfmt_misc

binfmt_misc is the part of the Linux kernel that starts files of other formats with an interpreter.  
[Run Mach-O files directly](../../using/binfmt.md) explains how to set it up.  
This page describes the entries that [binfmt.sh](../../../tools/binfmt.sh) registers.

The interpreter is `macho-binfmt`, a symlink to the loader that `make loader` creates.  
The loader recognizes the name and then expects the arguments in the form that the kernel uses.

## Entries

The kernel compares the first 8 bytes of a file with a pattern:

| Entry | Files |
|---|---|
| `macho-run-64` | x86_64, arm64 and arm64e |
| `macho-run-32` | 32-bit ARM and arm64_32 |
| `macho-run-i386` | i386 |
| `macho-run-fat` | universal binaries with at most 31 architectures |

Java class files start with the same four bytes as universal binaries (`0xcafebabe`).  
The next four bytes are the version of a class file or the number of architectures.  
The version is at least 45, so the limit of 31 architectures keeps class files out.

## Flags

- **`P`** passes the original `argv[0]`.  
  Programs such as `clang++` look at their own name, and the kernel would replace it with the full path.
- **`O`** makes the kernel open the program and pass the descriptor.  
  Programs that the user may execute but not read then work too.
- **`F`** is set with `-F`. The kernel opens the interpreter when the entry is registered.  
  The path of `macho-binfmt` then does not have to exist in a chroot or container.  
  The runtime still does, because the loader opens it later.

`C` is not set. It would give the loader the rights of a setuid program.

## Tests

- [binfmt-magic.sh](../../../tests/binfmt-magic.sh) compares the patterns with generated headers.  
  `make check` runs it.
- [binfmt-run.sh](../../../tests/binfmt-run.sh) registers the entries and starts programs.  
  It uses a namespace of its own (`unshare -Urm`), so it needs no root rights, but Linux 6.7 or later.
