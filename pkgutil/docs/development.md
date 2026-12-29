# Development

- [Building and tests](#building-and-tests)
- [Fuzzing](#fuzzing)
- [Platforms](#platforms)
- [Checks of signatures](#checks-of-signatures)
- [Comparison with Apple's pkgutil](#comparison-with-apples-pkgutil)

## Building and tests

```sh
make                  # ./pkgutil
make check            # the tests, which need the openssl tool
./check_coding_style.sh
```

See [the variables of the compression libraries](../../common/docs/building.md#variables-of-the-formats-library).

## Fuzzing

The fuzz targets need `clang` with libFuzzer.

| Target | What it does |
|---|---|
| [`tool`](../fuzz/fuzz-tool.cpp) | Runs `--payload-files`, `--bom`, `--expand`, `--expand-full` and `--check-signature` on a file. |
| [`flatten`](../fuzz/fuzz-flatten.cpp) | Makes a directory tree of the input, flattens it and checks the package. |

```sh
make -C fuzz -j4
make -C fuzz corpus
mkdir -p /tmp/pkgutil-corpus /tmp/flatten-corpus
fuzz/obj/fuzz-tool -timeout=20 -rss_limit_mb=2048 -handle_xfsz=0 -max_total_time=300 \
  /tmp/pkgutil-corpus fuzz/obj/corpus/tool
fuzz/obj/fuzz-flatten -timeout=20 -rss_limit_mb=2048 -max_total_time=300 \
  /tmp/flatten-corpus fuzz/obj/corpus/flatten
```

Both write below `$TMPDIR`, or `/tmp`.  
A command can write at most 8 MiB into one file, so that a stream that expands a lot ends with a write error.  
`-handle_xfsz=0` keeps libFuzzer from reporting this.

## Platforms

`pkgutil` runs on Linux, macOS, the BSDs and, as a MinGW build, on Windows.  
On Windows, `--expand`, `--expand-full` and `--flatten` fail, because the platform layer has no directory functions there.

## Checks of signatures

- The installer certificates are recognized by their extended key usage and their marker extensions:  
  `1.2.840.113635.100.4.13` for Developer ID Installer and `100.4.9` for the Mac App Store installer.  
  Apple's Developer ID certification practice statement confirms the first one. The second one is not confirmed.
- `signed Apple Software` uses the same roots and rules as [xc-unpack](../../xc-unpack/docs/checks.md#signatures).
- **`Notarization:`** comes only from the ticket in the package. Apple's tool on macOS 27 also prints it for  
  packages without a ticket, from its cache or from Apple's service.
- `signed by a certificate trusted on this system` stands for the roots that macOS trusts.  
  Apple's texts are `trusted on this system` and `trusted for current user`.

This `pkgutil` accepts less than Apple's tool in these cases:

- It also checks the RSA signature. A damaged one is an error, even next to a valid CMS signature.  
  A package without an RSA signature passes with a valid CMS signature, such as the Command Line Tools for Xcode 27.3.
- Certificates that are not valid yet are refused, whatever time of signing the signature claims.
- If there is only a CMS signature, its certificates must be valid at the time of signing and now.
- A package of Apple with only a CMS signature needs a timestamp.

## Comparison with Apple's pkgutil

`tests/scripts/macos-check.sh` compares this tool and `productsign` with Apple's `pkgutil` on a Mac.  
The script describes its steps `input`, `prepare`, `check` and `compare`.  
The last run compared 12 packages and found no difference in the output or the unpacked files.

The messages, options and results of `--check-signature` follow Apple's tool on macOS 26.  
These things differ:

- **`--payload-files`** reads the names from the archive in `Payload`, not from `Bom`.  
  Apple's tool was only measured with packages in which both agree.
- **`--bom`** does not set the times of the files. Directories get the mode 0700 and files 0644.
- **`--expand`:** Apple's tool links all entries with the same device, inode and size and keeps the data of the first.  
  This tool keeps an entry with other data as a separate file.  
  A hard link in the table of the package itself is written as a copy.
- **`--flatten`** stores the files without compression, except for `Scripts` directories, which both tools pack.  
  It reads each file twice, so that the memory use does not depend on its size.
- **`Scripts`:** Apple's `--flatten` keeps the owner of the files and the order of the directory.  
  This tool writes the owner 0:0 and sorts by name, and it refuses a symbolic link named `Scripts`.
- **Table of contents:** `--flatten` stores no owner, group, ctime or atime. Apple's tool does,  
  and it writes uninitialized memory into some `FinderCreateTime` elements.
- **Hard links:** `--flatten` writes copies. Apple's tool stores links,  
  and its own `--expand` then fails with "Problem extracting file from package".
- **`--flatten-full`** (measured on macOS 27): Apple's tool takes every file of a `Payload` directory,  
  also `.DS_Store` and `._` files, and records the owners of the files. This tool takes the same  
  files and writes 0:0 for those of the current user. Apple's tool leaves other files of a component  
  out without a message, and fails for a `Payload` that is a file, as this tool does.  
  Both give a package without `Bom` when there is no `Payload` directory.
- **Symbolic links** without a target are stored. Apple's `--flatten` fails.
- **FIFOs, sockets, devices:** `--flatten` refuses them. Apple's tool stores an entry for them,  
  and hangs on a FIFO in a `Scripts` directory.
- **Names:** Apple's `--flatten` writes control characters as they are and cannot expand the package itself.  
  This tool refuses them.
- **Deep directories:** Apple's `--flatten` leaves out everything below about 250 levels without a message  
  when it reaches the limit of 256 open files. This tool fails.
- **The package inside of the directory:** Apple's `--flatten` writes the package into itself. This tool refuses it.

`--flatten` also refuses a tree that `--expand` could not expand again. The limits are 253 levels,  
64 MiB for the table of contents, 256 MiB for all paths and 64 GiB of file data, counting each hard link.
