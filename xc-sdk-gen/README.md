# xc-sdk-gen

`xc-sdk-gen` extracts Apple SDKs on **Linux, \*BSD, macOS and Windows**.

- **Xcode** [from 1.0 through 27.x and later](#supported-inputs) (`.dmg`, `.dmg.bin`, `.xip`, `.aea`)
- **Command Line Tools** (`.dmg`, macOS SDKs only)

`xc-sdk-gen` replaces the older OSXCross packaging scripts.  
One command handles these formats without external tools such as `xar`, `pbzx`, `cpio` or `7z`.

- `xc-sdk-gen` extracts SDKs directly from the archive without unpacking all of Xcode.
- Use `--list` to see which SDKs are available and `-p` to select the ones you need.
- By default, `xc-sdk-gen` [checks payload integrity](#input-checks) during extraction.  
  Use `--no-verify` to skip these checks.
- Use `--reproducible` to create byte-identical tarballs from the same input.

**Built with multi-threading in mind**:

On a 16-core AMD Ryzen 9000 series processor with 32 threads, extracting and packaging all 9 SDKs  
from `Xcode_27.3.aea` took **2.2 seconds** with gzip (level 6) and **13.7 seconds** with xz (level 5).  
Both used SHA-256 verification.

**Easy to build**:

- GNU Make and either GCC or Clang with C++11 support.
- The build uses system versions of liblzma, libdeflate and libbz2 when available and compatible.  
  Otherwise, it downloads the required sources via `curl` or `wget` and builds them into the tool.

## Getting started

### Build the tool

Run `make` from the `xc-sdk-gen/` directory of the osxcross-tools repository. The build uses  
Clang or GCC. On BSD, use `gmake`.

```sh
make
./xc-sdk-gen --version
```

Before unpacking a library source archive, the build checks its SHA-256 against the pinned value.  
See [Build options](#build-options) for offline builds and installation.

### Extract an SDK from Xcode

Replace `Xcode_27.3.xip` with the path to your download. Start with `--list` to see which SDKs  
it contains. Each line shows the `-p` option that selects that platform.

```sh
./xc-sdk-gen --list Xcode_27.3.xip
```

```text
Xcode.app has 9 SDKs:
  MacOSX27.3.sdk             -p macos
  iPhoneOS27.3.sdk           -p ios
  iPhoneSimulator27.3.sdk    -p ios-simulator
  ...
```

Select `macos` and save the result in `sdks/`. The tool creates the directory if needed.

```sh
./xc-sdk-gen -p macos -o sdks Xcode_27.3.xip
```

For this download, the result is `sdks/MacOSX27.3.sdk.tar.gz`. If your toolchain expects an  
SDK directory, unpack the tarball and use the resulting `MacOSX27.3.sdk` directory as its sysroot.

If you use OSXCross, copy the compressed tarball into the `tarballs/` directory of your checkout.  
`build.sh` unpacks it for you.

### Extract from the Command Line Tools

The default selection (`all`) extracts every macOS SDK in the image. You can also use `-p macos`.  
Explicitly requesting another platform is an error.

```sh
./xc-sdk-gen --list Command_Line_Tools.dmg
./xc-sdk-gen -o sdks Command_Line_Tools.dmg
```

Some images contain two macOS SDKs. You get a separate tarball for each version.

## Choosing platforms

With a full Xcode download, omit `-p` to extract all available platforms. To select several,  
separate their names with commas. Device and simulator SDKs are separate selections.

```sh
./xc-sdk-gen -p ios,ios-simulator -o sdks Xcode_27.3.xip
```

This adds `iPhoneOS27.3.sdk.tar.gz` and `iPhoneSimulator27.3.sdk.tar.gz` to `sdks/`.  
OSXCross also needs a macOS SDK in `tarballs/` when you build for another platform.

| Platform | Device or Mac | Simulator |
|---|---|---|
| macOS | `macos` | |
| iOS | `ios` | `ios-simulator` |
| tvOS | `tvos` | `tvos-simulator` |
| watchOS | `watchos` | `watchos-simulator` |
| visionOS | `xros` | `xros-simulator` |

If a requested platform is missing from Xcode, the tool prints a warning. A missing macOS SDK  
is an error when the selection includes macOS.

## Command-line options

```text
xc-sdk-gen [options] [<input>...]
```

Each input can be a file or a directory. For an installed Xcode, pass `Xcode.app` or its  
`Contents/Developer` directory. You can also pass a Command Line Tools directory.

On macOS, you can omit the input. The tool checks `DEVELOPER_DIR`, the selection from  
`xcode-select`, the newest Xcode in `/Applications` and finally the Command Line Tools, in that  
order. On other systems, specify at least one input.

The same options apply to each input. Processing stops at the first error.  
Existing output files are protected unless you pass `-f`. If extraction fails, the tool removes  
files it started writing for that input.

| Option | Effect |
|---|---|
| `-l`, `--list` | List SDKs without writing any files. |
| `-p`, `--platform <list>` | Select platforms (default `all`). |
| `-o`, `--output-dir <dir>` | Write files to this directory (default `.`). |
| `-f`, `--force` | Overwrite existing output files. |
| `-j`, `--jobs <n>` | Set the number of workers shared by decoding and compression. |
| `--format <gz\|xz>` | Choose gzip (default) or xz. |
| `--level <n>` | Set the compression level. Use 1–12 for gzip (default 6) or 0–9 for xz (default 5). |
| `--reproducible` | Normalize ownership, permissions and timestamps. |
| `--full-index` | Read every segment of an `.aea` during indexing. |
| `--full-scan` | Decode the entire archive during extraction, including chunks outside the selected SDKs. |
| `--no-verify` | Skip the [payload checksums](#input-checks) for faster extraction. |
| `-v`, `--verbose` | Show memory estimates, thread counts and SDK contents. Use `-vv` for details about decoded chunks. |
| `-q`, `--quiet` | Suppress progress messages and warnings. |
| `-h`, `--help` | Show command-line help. |
| `--version` | Print the program version. |

`--list` writes to standard output. Progress and diagnostics go to standard error. On an ANSI  
terminal, you can follow each SDK as it is written. Redirecting the log to a file or pipe  
disables the live display.

The exit status is `0` on success, `1` for a processing error and `2` for invalid arguments.

## Compression and memory use

Choose gzip (the default) for speed and lower memory use, or xz for smaller tarballs. Both  
formats work with OSXCross. For all 9 SDKs from `Xcode_27.3.aea`, gzip (level 6) produced  
**384 MB** of tarballs and xz (level 5) produced **205 MB**, about **47% less**.

```sh
./xc-sdk-gen --format xz -p macos -o sdks Xcode_27.3.aea
```

By default, `xc-sdk-gen` starts with the number of processors and reduces the worker count  
if estimated memory use exceeds 80% of available memory. It always uses at least one worker.  
An explicit `-j` overrides this adjustment. Try `-j 1` if memory is tight.

The following measurements give an idea of peak memory use when extracting all platforms  
from Xcode 27.3 at the default compression levels.

| Format | `-j 1` | `-j 4` | `-j 8` | `-j 16` |
|---|---:|---:|---:|---:|
| xz | 0.5 GB | 0.9 GB | 1.4 GB | 3 GB |
| gzip (from `.aea`) | 0.16 GB | 0.23 GB | 0.45 GB | 0.83 GB |

### Reproducible tarballs

Use `--reproducible` to give files consistent metadata across builds. Changing `-j` does  
not change the compressed bytes for the same tar data and compression settings.

```sh
./xc-sdk-gen --reproducible -p macos -o release Xcode_27.3.xip
```

The owner and group IDs are zero. Directories, executables and symbolic links get mode `0755`,  
and other files get `0644`. All timestamps default to January 1, 2000 at 00:00 UTC.  
If you set `SOURCE_DATE_EPOCH=<seconds>`, it acts as an upper limit on timestamps.  
Entries older than that keep their original time.

## Supported inputs

The tool identifies downloads by their contents, so you can keep the original file names.

| Download | Supported contents |
|---|---|
| Xcode `.xip` | Xcode 8 and later with a pbzx-compressed cpio archive. |
| Xcode `.aea` | Signed, unencrypted profile 0 archives with xz or uncompressed segments. |
| Xcode `.dmg` or `.dmg.bin` | UDIF images with HFS+ or HFSX volumes, including images wrapped in MacBinary II or III. |
| Command Line Tools `.dmg` | Images with standalone macOS SDKs starting with the tools for Xcode 8.2. |
| Installed developer tools | An Xcode application, its `Contents/Developer` directory or a Command Line Tools directory. Not on Windows. |

For older downloads such as `xcode_tools_1.5_cd.dmg.bin`, the tool reads the disk image directly  
from the MacBinary file. The output depends on how Apple packaged the SDKs.

- **Xcode 1 and 2**, including 2.4.1, store SDKs in package bundles. The tool reads each  
  `Contents/Archive.pax.gz` and writes a tarball per SDK, such as `MacOSX10.4u.sdk.tar.gz`.
- **Xcode 3.0 to 3.2.6** store individual SDK packages on the disk image. The tool copies  
  files such as `Packages/MacOSX10.6.pkg` unchanged.
- **Xcode 4.1 and 4.2 for Lion** contain `InstallXcodeLion.pkg`. The tool copies  
  `MacOSX10.6.pkg` and `MacOSX10.7.pkg` unchanged from the installer.

Command Line Tools images before Xcode 8.2 have no standalone SDK to extract.

The disk image reader handles zlib, bzip2 and ADC blocks. It supports zlib-compressed HFS+  
files (types 3 and 4). It cannot decode LZVN or LZFSE compression.

### Input checks

Keep the default checks enabled to catch damaged downloads. They check data integrity.  
They do not authenticate the publisher.

- **XIP** checks the SHA-1 of the XAR table of contents and the `Content` payload.  
  `--no-verify` skips only the payload check.
- **AEA** checks the SHA-256 of each segment it decodes unless you pass `--no-verify`.  
  The tool does not verify the archive signature or message authentication codes.
- **Command Line Tools** checks the SHA-1 of each package it reads unless you pass `--no-verify`.

## How SDKs are packaged

The tool follows the naming rules of OSXCross's `gen_sdk_package.sh`. If several aliases  
refer to the same SDK, it uses the one with the most version components. For example,  
`MacOSX27.3.sdk` takes precedence over `MacOSX27.sdk`. The top-level directory inside the  
tarball has the same SDK name. SDKs without a versioned alias are skipped.

If an SDK lacks libc++ headers, the tool adds them from the toolchain when available.  
Full Xcode downloads also provide manual pages for macOS. Toolchain files replace SDK files  
at the same path. Symbolic links are preserved and hard links become independent copies.

<details>
<summary>Archive readers and parallel compression</summary>

**XIP.** The first pass indexes SDK paths, aliases and toolchain files in the cpio archive.  
It records which SDKs have entries in each pbzx chunk. The second pass decodes only the  
chunks needed for the selected SDKs. Only the first occurrence of a hard-linked file carries  
its data. Later entries contain a `NULLcanary` placeholder, so the tool routes the first  
copy to every SDK and path that needs it.

**AEA.** Apple Archive records are sorted by path. The indexer samples every eighth segment,  
then narrows the search to the ranges containing SDKs and toolchain files. It falls back to  
a full index for small archives or if it detects out-of-order paths. Each hard link carries  
its own data. Entries without timestamps share the time of extraction unless normalized  
with `--reproducible`.

**Disk images.** The reader walks the HFS+ catalog twice, first to locate SDKs and then to  
write them in catalog order. For Command Line Tools images, it reads the installer package  
and selects the payloads containing the SDKs and any missing libc++ headers.

**Compression.** All tarballs share a pool of workers. They compress independent blocks in  
parallel and write them in order. At level 5, xz uses 24 MiB blocks. Gzip uses consecutive  
4 MiB members, which `gzip` and `tar` read as one stream. Each tar archive ends with two  
zero blocks without extra padding to a 10 KiB boundary.

The index allows up to 64 SDK directories and 128 MiB of toolchain additions.

</details>

## Build options

Install the program in `$HOME/.local/bin/` with `make install PREFIX="$HOME/.local"`.  
To build a Windows executable on Linux, use `make CXX=x86_64-w64-mingw32-g++` with MinGW.

The build tests each system library before using it. Set `SYSTEM_LZMA`, `SYSTEM_LIBDEFLATE` or  
`SYSTEM_BZIP2` to `1` to require the system library or `0` to build the pinned version. The default  
is `auto` for native builds and `0` for MinGW. See [Third-party libraries](../common/formats/third_party/README.md).

For an offline build, pass local release archives or unpacked source directories to `make`.  
The build checks archive hashes against the pinned versions and uses directories as supplied.

| Make variable | Library | Used for |
|---|---|---|
| `XZ_SOURCE=<path>` | [liblzma](../common/formats/third_party/xz/README.md) | Reading and writing xz streams |
| `LIBDEFLATE_SOURCE=<path>` | [libdeflate](../common/formats/third_party/libdeflate/README.md) | Reading zlib data and writing gzip streams |
| `BZIP2_SOURCE=<path>` | [libbz2](../common/formats/third_party/bzip2/README.md) | Reading bzip2 blocks in disk images |

The checksums (SHA-1 of an `.xip` and of packages, SHA-256 of AEA segments) use OpenSSL 3.0 or later  
or LibreSSL if the build finds a working one, else built-in code. The build prints `crypto: openssl`  
or `crypto: builtin`. `ENABLE_OPENSSL=auto|1|0` chooses at build time; with both built in,  
`OSXCROSS_TOOLS_CRYPTO=openssl|builtin` chooses at run time. `HOST_CXX` (the compiler for a checksum  
tool of the build machine, only needed without `sha256sum`, `shasum` or `sha256`) and `OWN_SHASUM`  
are described in [common/README.md](../common/README.md#variables-of-the-formats-library).

## Tests

<details>
<summary>Run the tests, the fuzzers and the comparison with the OSXCross scripts</summary>

The tests use Python 3 to generate sample archives. Reference data comes from independent  
implementations, including Python's `tarfile` and `lzma` modules, `bsdtar`, GNU `cpio` and `xz`.

```sh
make check
tests/run.sh xip:
./check_coding_style.sh
```

Use `make check-cross` to check Linux and MinGW builds in the same tree. For coverage and  
mutation testing, run [coverage.sh](tests/scripts/coverage.sh) and  
[mutate.py](tests/scripts/mutate.py). The [fuzz targets](fuzz/) require Clang.

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-sdk -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/sdk
```

The two targets are `sdk` and `tool`. The cpio fuzzer is in [common/fuzz](../common/fuzz/).

Use [run-all.sh](fuzz/run-all.sh) to run all targets and [summary.sh](fuzz/summary.sh) to  
review the results.

To compare a real XIP with the output of `gen_sdk_package.sh`, use absolute paths to both  
files. Use xz to match the reference tarballs. Give the reference script a fresh location because  
it recreates its work directory.

```sh
xip=/path/to/Xcode_27.3.xip
script=/path/to/osxcross/tools/gen_sdk_package.sh
work=$(mktemp -d)
tests/scripts/reference.sh "$xip" "$work/ref" "$script"
./xc-sdk-gen --format xz -o "$work/out" "$xip"
for file in "$work/ref/out/"*.tar.xz; do
    tests/scripts/compare-tars.py "$file" "$work/out/$(basename "$file")"
done
```

Other inputs have separate reference scripts for [AEA](tests/scripts/reference-aea.sh),  
[Xcode disk images](tests/scripts/reference-dmg.sh) and  
[Command Line Tools](tests/scripts/reference-clt.sh).  
Use [xc-unpack](../xc-unpack/README.md) to inspect a disk image  
with `../xc-unpack/xc-unpack`.

</details>

## Details and limits

<details>
<summary>Paths, links, overwriting, memory, output and old inputs</summary>

**Paths and links.** A path inside an SDK with a `..` component or a leading `/` is an error for  
every input, so that a tarball cannot name a file outside the SDK. Targets of symbolic links are not  
checked, because SDKs have links such as `../../..`. A link target may have at most 4096 bytes. An  
entry with an absolute path is not part of an SDK and is ignored.

**libc++ headers.** Unlike `gen_sdk_package.sh`, the tool creates `usr/include/c++` only where it  
adds libc++ headers. An SDK without them and without a toolchain to take them from gets no empty  
directory; an SDK that has the directory keeps it.

**Overwriting.** With `-f`, a tarball (and a package copied from a disk image of Xcode 3) is written  
over the old file, whose content is lost when writing starts; a failed run deletes it. There is no  
rollback. The installer of Xcode 4.1 and 4.2 for Lion is different: each package is written to a  
temporary file in the output directory and gets its name only when the stream has ended and its  
SHA-1 is right. A file or link with that name is never opened or deleted. If a later package fails,  
packages that already replaced files stay, and only files that did not exist before are deleted. A  
package table without a SHA-1 of the payload is an error unless `--no-verify` is given.

**Memory.** The estimate is about 300 MB plus 150 MB per thread with xz level 5 (an encoder holds a  
24 MiB block and about 94 MiB of state). gzip blocks are 4 MiB and an encoder needs 0.2 to 8.6 MiB.  
Each tarball has at most `2 * j + 2` blocks in flight, so memory does not grow with the input. The  
usable memory is the smaller of the available memory (`MemAvailable` on Linux, free and inactive  
pages on macOS and the BSDs, `ullAvailPhys` on Windows) and what the process can address: 2 GiB  
with 32-bit pointers, and `RLIMIT_AS` and `RLIMIT_DATA` on POSIX systems. When the tool lowers the  
thread count it says so ("Using 11 threads instead of 32: about 2.9 GB of memory is available"). An  
explicit `-j` whose estimate does not fit gives a warning. A hard-linked file inside one SDK is held  
in memory while it is written (15 MB at most in Xcode 27.3).

**Limits.** At most 64 SDK directories and 1024 aliases per input, 64 SDK packages in the Lion  
installer, 128 MiB of toolchain files, and 524288 hard-linked files and as many links without data  
in the archives of Xcode 1 and 2. Inputs that exceed a limit are refused while they are read.

**Output.** `-v` adds the order of the entries, the decoded and skipped chunks, the bytes read, the  
threads and the estimated memory, a table of what goes into each SDK (also with `--list -v`) and  
the size of each tarball before and after compression. `-vv` also prints the decoded chunk runs.  
`-q` prints only errors. On a terminal with ANSI escape sequences (on Windows 10 and later) the SDK  
list is rewritten in place with the state of each SDK; elsewhere each tarball gets one `Wrote ...`  
line. If the checksum takes longer than the writing, the tool says "Verifying the checksum of the  
input". The tarballs do not depend on any of this.

**Compression formats.** gzip output is a series of independent 4 MiB members (no name, time 0,  
OS 255), so the bytes depend only on the level. Level 6 compresses the macOS SDK of Xcode 27.3 to  
12.6% at about 300 MB/s per thread; xz level 5 to 8.1% at about 11 MB/s per thread. xz blocks are  
three times the dictionary of the level (24 MiB at level 5, at most 64 MiB), which costs about 4%  
against one stream.

**Command Line Tools.** From the tools of Xcode 11 on, the macOS SDK is in two packages (the newer  
and the older SDK) and both are written. The tools of Xcode 9 for macOS 10.13 have one flat package  
per part in the root of the volume (`CLTools_SDK_macOS1013.pkg`, ...); the tool reads those.  
Images before Xcode 8.2 install headers into `/usr` and `/System/Library/Frameworks` and have no  
`libSystem` or `.tbd` files, so nothing can link against them; the tool says so and stops.

**Installed Xcode and Command Line Tools.** Owner, mode and time are those of the files, so a tree  
copied by another user has that user as owner (`--reproducible` sets them). Files that APFS stores  
compressed are read through the file system. Windows does not read directories.

**Xcode 1 and 2.** The links of a file become copies whichever link carries the data. If exactly  
one link has data, the others get a copy of it. A link without data next to several links with  
data is an error. Tested: Xcode 1.0, 1.5 (MacBinary), the legacy tools 7K594, 2.2.1, 2.3, 2.4,  
2.4.1 and 2.5; their tarballs equal `gzip -dc Archive.pax.gz | bsdtar` of the same packages.

**Xcode 27.3.** The `.aea` and the `.xip` are not the same build: the SDKs differ in 13 empty  
directories, 8 Mach-O files, the modes of some directories and links, and the times.

</details>

## License

`xc-sdk-gen` and [common](../common/) are licensed under GPL-2.0-only with an exception for  
linking with OpenSSL and LibreSSL. See [COPYING](COPYING) and the  
[third-party library licenses](../common/formats/third_party/README.md).
