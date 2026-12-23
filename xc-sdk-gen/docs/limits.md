# Details and limits

- [SDK paths and links](#sdk-paths-and-links)
- [Output files and `-f`](#output-files-and--f)
- [Memory and threads](#memory-and-threads)
- [Input limits](#input-limits)
- [Progress and diagnostics](#progress-and-diagnostics)
- [Compression](#compression)
- [Command Line Tools images](#command-line-tools-images)
- [Installed Xcode and Command Line Tools](#installed-xcode-and-command-line-tools)
- [Xcode 1 and 2](#xcode-1-and-2)
- [Xcode 27.3](#xcode-273)

## SDK paths and links

- An archive entry with an absolute path falls outside the SDK and is ignored.
- Once the tool identifies an SDK entry, its path relative to the SDK root must not start with
  `/` or contain a `..` component.  
  The tool rejects such paths in every input format to keep
  tarball entries inside the SDK.
- Symbolic link targets may contain up to 4096 bytes.  
  The tool does not validate their paths
  because SDKs use relative targets such as `../../..`.

Unlike `gen_sdk_package.sh`, the tool creates `usr/include/c++` only when adding libc++ headers.  
It keeps an existing directory.  
If neither the SDK nor the toolchain provides the headers, the tool creates no empty directory.

## Output files and `-f`

The tool writes every output file (tarballs and copied packages) under a temporary name in the
output directory, such as `.MacOSX15.5.sdk.tar.xz.part`.  
If that name is taken, it tries
`.MacOSX15.5.sdk.tar.xz.1.part` and so on, and never opens or deletes the existing file.

When all files are written and every check that covers their bytes has passed, the tool renames
them to their final names and prints the `Wrote` lines.  
The checks include the SHA-1 of the
`Content` of an `.xip`, the SHA-1 of the payload of an Xcode 4.1 or 4.2 installer for Lion (an
error if it is missing, unless you pass `--no-verify`) and, with `--verify-signature`, the
signed hashes of the SDK files of an Xcode 6 or 7 disk image.

- Without `-f`, an existing file at a final name is an error, checked before writing and again
  at the rename.
- With `-f`, the rename replaces an existing file or symbolic link in one step.  
  The old file is
  never opened, followed or deleted first.

If the run fails before the renames, the tool deletes the temporary files and existing files stay
unchanged.  
If a rename fails, the tool deletes the files it already renamed that did not exist before.  
Files that it replaced keep the new content.  
If the run is killed (Ctrl-C, `SIGTERM`, a
crash), the temporary files stay in the output directory.  
Delete the `.part` files by hand.  
A file gets its final name only after its checks have passed.

## Memory and threads

The tool uses the smaller of the system's available memory and the process address space limit.

| Source | Memory used for the calculation |
|---|---|
| Linux | `MemAvailable` |
| macOS and BSD | Free and inactive pages |
| Windows | `ullAvailPhys` |
| Process limits | 2 GiB with 32-bit pointers. On POSIX, `RLIMIT_AS` and `RLIMIT_DATA` also apply. |

If the tool reduces the thread count, it reports the change and the available memory, for example
`Using 11 threads instead of 32: about 2.9 GB of memory is available`.  
If you specify `-j`
explicitly, the tool keeps that count and warns if the estimate exceeds the memory budget.

- **xz at level 5** needs an estimated 300 MB plus 150 MB per thread.  
  Each encoder holds a
  24 MiB block and about 94 MiB of state.
- **gzip** uses 4 MiB blocks and 0.2 to 8.6 MiB of encoder state per worker, depending on the level.
- **Buffered blocks** are limited to `2 * j + 2` per tarball, where `j` is the thread count.  
  This bounds buffering independently of input size.
- **Hard links within one SDK** require the tool to hold the file in memory while writing it.  
  The largest such file in Xcode 27.3 was 15 MB.

## Input limits

The tool rejects an input as soon as it encounters a value above one of these limits.

| Resource | Maximum | Applies to |
|---|---:|---|
| SDK directories | 64 | Each input |
| SDK aliases | 1,024 | Each input |
| Toolchain files, combined size | 128 MiB | Each input |
| SDK packages | 64 | Xcode 4.1 and 4.2 installers for Lion |
| Hard-linked files | 524,288 | Xcode 1 and 2 archives |
| Links without data | 524,288 | Xcode 1 and 2 archives |

## Progress and diagnostics

| Option | What the tool reports |
|---|---|
| `-q` | Errors only |
| `-v` | Entry order, chunks decoded and skipped, bytes read, thread count, estimated memory, SDK contents and each tarball's size before and after compression |
| `--list -v` | The SDK contents table without writing tarballs |
| `-vv` | Everything from `-v` plus the ranges of consecutive chunks decoded |

On terminals that support ANSI escape sequences, including Windows 10 and later, the tool
updates the status of each SDK in place.  
Otherwise it prints one `Wrote ...` line per tarball.  
If writing finishes before the checksum check, it prints `Verifying the checksum of the input`
and prints the `Wrote` lines after the check.  
These display settings do not affect the tarball contents.

## Compression

The following measurements are for the macOS SDK from Xcode 27.3.

| Format | Compressed size as a percentage of tar data | Approximate speed per thread |
|---|---:|---:|
| gzip, level 6 | 12.6% | 300 MB/s |
| xz, level 5 | 8.1% | 11 MB/s |

- **gzip** writes independent 4 MiB members with no file name, a timestamp of 0 and OS code 255.  
  For identical tar data, only the compression level affects the output bytes.
- **xz** uses blocks three times the size of the dictionary for the selected level, up to 64 MiB.  
  At level 5 the blocks are 24 MiB, and the output is about 4% larger than a single stream.

## Command Line Tools images

- **Xcode 11 and later** ship the newer and older macOS SDKs in separate packages.  
  The tool writes both SDKs.
- **Xcode 9 for macOS 10.13** stores each component in a separate flat package at the root of
  the volume.  
  The tool reads these packages, including `CLTools_SDK_macOS1013.pkg`.
- **Before Xcode 8.2**, the tools installed headers in `/usr` and `/System/Library/Frameworks`.  
  These images lack both `libSystem` and `.tbd` files, so programs cannot link against them.  
  The tool explains the problem and stops.

## Installed Xcode and Command Line Tools

The tool preserves each file's owner, mode and timestamp.  
If another user copied the tree, the copy may belong to that user.  
Use `--reproducible` to normalize these values.  
The file system handles APFS compression when the tool reads files.  
Directory inputs are unavailable on Windows.

## Xcode 1 and 2

Hard links become independent copies.  
If exactly one link contains the data, the tool copies
it to every other link, regardless of which link appears first.  
If several links contain data and another has none, the tool reports an error.

Tests covered Xcode 1.0, 1.5 (MacBinary), the legacy tools 7K594, 2.2.1, 2.3, 2.4, 2.4.1 and 2.5.  
The tarball contents matched the files extracted from the same packages with
`gzip -dc Archive.pax.gz | bsdtar`.

## Xcode 27.3

The `.aea` and `.xip` downloads contain different builds.  
Their SDKs differ in 13 empty
directories, 8 Mach-O files, the modes of some directories and links, and timestamps.
