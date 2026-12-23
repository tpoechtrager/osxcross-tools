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
Existing output files are protected unless you pass `-f`. Files are written under temporary  
names and get their final names after all checks have passed. If extraction fails, the tool  
removes the files it started writing for that input (see [Output files](#output-files-and--f)).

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
| `--verify-signature` | Require [Apple's signature](#signature-check) for an XIP, AEA, Xcode 6 or 7 SDKs or Command Line Tools packages. Not with `--no-verify`. |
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
| Xcode `.aea` | Signed, unencrypted profile 0 archives with xz, zlib, LZFSE (`LZFSE=1`) or uncompressed segments. |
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

The disk image reader handles zlib, bzip2, ADC and LZMA (ULMO) blocks, and LZFSE (ULFO) blocks  
if the tool is built with `LZFSE=1`. It supports HFS+ files that are compressed with zlib  
(decmpfs types 3 and 4), LZVN (7 and 8), stored data (9 and 10), LZBITMAP (13 and 14) and, with  
`LZFSE=1`, LZFSE (11 and 12). Other types are not read. Without `LZFSE=1` the tool says that LZFSE data is not supported and names the option.

### Input checks

Keep the default checks enabled to catch damaged downloads. They check data integrity.  
They do not authenticate the publisher.

- **XIP** checks the SHA-1 of the XAR table of contents and the `Content` payload.  
  `--no-verify` skips only the payload check.
- **AEA** checks the SHA-256 of each segment it decodes unless you pass `--no-verify`.  
  Add `--verify-signature` to authenticate the headers and the stored segments you read.
- **Command Line Tools** checks the SHA-1 of each package it reads unless you pass `--no-verify`.

### Signature check

`--verify-signature` authenticates an `.xip`, or the packages of a Command Line Tools `.dmg`.  
It checks the RSA signature of the XAR table of contents, and a CMS signature if there is one. A  
package with only a CMS signature needs a trusted time-stamp. The signer must chain to an Apple root  
built into the program (see [apple-roots](../common/formats/third_party/apple-roots/README.md)) and  
be Apple's software update signer. The README of [xc-unpack](../xc-unpack/README.md#signatures) lists the  
accepted signers and how the time of the check is chosen. The output says what was found:

```
Apple signature: ok (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
Apple signature: ok, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
Apple signature: ok, valid when signed on 2019-10-04 (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

If the CA has expired as well, the text says so (`..., expired 2019-10-24, CA expired 2015-02-14`).  
Without a time-stamp, an expired certificate shows only that Apple issued it, not when the file  
was signed.

- **XIP:** the signature and the table are checked before anything is written. The table holds  
  the SHA-1 of `Content`, which the default check compares, so the option requires that check.  
  With `-j` 1 it is done before writing. With more threads it runs beside the extraction and can  
  end after the tarballs are written. They keep their temporary names until the SHA-1 matches,  
  and a mismatch deletes them.
- **Command Line Tools:** every package of the image must be signed, and the archived data of  
  every member of every package must match the table; an unsigned package is an error. This  
  is checked before anything is written. The disk image itself is not signed.
- **AEA** requires a profile 0 archive signed by the observed Apple platform signing group. Before  
  writing, the tool checks the certificate chain to Apple Root CA - G3, the ECDSA signature and the  
  message authentication codes (MACs) of the root and all cluster headers. It checks each stored  
  segment's MAC before decoding it, even on a second read. Skipped segments remain unchecked.  
  There is no time-stamp. The leaf and intermediate may have expired. The root must be valid now.

Revocation is not checked. XAR uses SHA-1 and assumes the file stays unchanged between passes.  
Installed trees are refused with this option.

#### Xcode 6 and 7 disk images

```sh
xc-sdk-gen --verify-signature -p macos -o sdks Xcode_6.4.dmg
```

The tool checks the CMS signature of the first architecture's CodeDirectory in  
`Xcode.app/Contents/MacOS/Xcode`. It covers the CodeDirectory directly, or in 7.2.1 and 7.3, which  
Apple signed again, through signed attributes with its SHA-256. It requires Apple's Software Signing  
certificate with code signing usage and marker `1.2.840.113635.100.6.22` under the pinned Apple Code  
Signing CA and Apple Root CA.  
The signer and intermediate have expired. There is no trusted signing time. The root must be valid  
now. The signed hashes of Info.plist and CodeResources bind the displayed version and the resource  
list to Xcode. For example, the command above reports

```
Apple signature: ok, but the certificates have expired (certificate "Software Signing", Apple Code Signing CA, expired 2021-04-12, CA expired 2026-10-24), Xcode 6.4
```

The SDK paths and literal symlink targets must match `files2` in both directions. The same holds  
for the libc++ headers and manual pages of the toolchain that the tool adds to the SDKs: every  
sealed one must be present and match, also if no SDK needs it. Optional entries are required.  
Omission rules grant no exceptions. Nested code in an SDK is unsupported. Listing checks this  
inventory. Extraction also checks each file it writes against SHA-256 (`hash2`) or,  
when absent, SHA-1, before applying SDK changes. Of the tested images, 7.2.1 and 7.3 have SHA-256,  
the others only SHA-1. A file of more than 4 MiB is hashed in pieces as it goes into the tarball. A  
mismatch fails the command and deletes the tarballs, which still have their temporary names.

The check excludes executable pages, the rest of the disk image, directory metadata, modes and  
owners. Keep the input unchanged during extraction. Xcode 4.3 to 5.1.1 omit the SDKs from their  
signed resources, so the signature does not cover them. The checks were tested on 6.0.1, 6.4, 7,  
7.2.1, 7.3 and 7.3.1.

#### Known Xcode archives

Xcode 1 to 3.2.x and Xcode 4 to 5.1.1 have no signature that covers their SDKs. If the signature  
check of a disk image fails, `--verify-signature` still passes the file when it is a known Xcode  
archive: its size and hash are in a table built into the program from  
[known-archives](../common/formats/known-archives/README.md). The tool hashes the whole file  
with the one algorithm of the entry before it writes anything, and prints

```
Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

For a MacBinary file (`.dmg.bin`) the data fork is looked up, and the line ends with `; data fork  
of a MacBinary file`. The hash says that the file is the one Apple released, as far as the list is  
right. It does not authenticate the contents beyond that and is no Apple signature. Any other  
image keeps the error of the signature check. Keep the input unchanged during extraction.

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
a full index for small archives or if it detects out-of-order paths. In Xcode archives each  
hard link carries its own data. A link without data in an SDK or in a toolchain file that an SDK  
gets is an error. Entries without timestamps share the time of extraction unless normalized  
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

The build tests each system library before using it. Set `SYSTEM_LZMA`, `SYSTEM_LIBDEFLATE`,  
`SYSTEM_BZIP2` or `SYSTEM_LZFSE` to `1` to require the system library or `0` to build the pinned  
version. The default is `auto` for native builds and `0` for MinGW. `LZFSE=1` adds the LZFSE library of  
Apple (default: `LZFSE=0`, without it). See [Third-party libraries](../common/formats/third_party/README.md).

For an offline build, pass local release archives or unpacked source directories to `make`.  
The build checks archive hashes against the pinned versions and uses directories as supplied.

| Make variable | Library | Used for |
|---|---|---|
| `XZ_SOURCE=<path>` | [liblzma](../common/formats/third_party/xz/README.md) | Reading and writing xz streams |
| `LIBDEFLATE_SOURCE=<path>` | [libdeflate](../common/formats/third_party/libdeflate/README.md) | Reading zlib data and writing gzip streams |
| `BZIP2_SOURCE=<path>` | [libbz2](../common/formats/third_party/bzip2/README.md) | Reading bzip2 blocks in disk images |
| `LZFSE_SOURCE=<path>` | [LZFSE](../common/formats/third_party/lzfse/README.md) (with `LZFSE=1`) | Reading LZFSE blocks of disk images and LZFSE compressed HFS+ files |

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

Use `make check-cross` to check Linux and MinGW builds in the same tree. For coverage and mutation  
testing, run [coverage.sh](tests/scripts/coverage.sh) and [mutate.py](tests/scripts/mutate.py). The [fuzz targets](fuzz/) require Clang.

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-sdk -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/sdk
```

The two targets are `sdk` and `tool`. The cpio fuzzer is in [common/fuzz](../common/fuzz/).

Use [run-all.sh](fuzz/run-all.sh) to run all targets and [summary.sh](fuzz/summary.sh) to review the results.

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

Other inputs have separate reference scripts for [AEA](tests/scripts/reference-aea.sh), [Xcode disk images](tests/scripts/reference-dmg.sh) and  
[Command Line Tools](tests/scripts/reference-clt.sh). [xc-unpack](../xc-unpack/README.md) shows and extracts the contents of a disk image.

</details>

## Details and limits

<details>
<summary>SDK contents, output files, resource limits, diagnostics and version-specific behavior</summary>

### SDK paths and links

- An archive entry with an absolute path falls outside the SDK and is ignored.
- Once the tool identifies an SDK entry, its path relative to the SDK root must not start with  
  `/` or contain a `..` component. The tool rejects such paths in every input format to keep  
  tarball entries inside the SDK.
- Symbolic link targets may contain up to 4096 bytes. The tool does not validate their paths  
  because SDKs use relative targets such as `../../..`.

Unlike `gen_sdk_package.sh`, the tool creates `usr/include/c++` only when adding libc++ headers.  
It keeps an existing directory. If neither the SDK nor the toolchain provides the headers,  
the tool creates no empty directory.

### Output files and `-f`

The tool writes every output file (tarballs and copied packages) under a temporary name in the  
output directory, such as `.MacOSX15.5.sdk.tar.xz.part`. If that name is taken, it tries  
`.MacOSX15.5.sdk.tar.xz.1.part` and so on, and never opens or deletes the existing file.

When all files are written and every check that covers their bytes has passed, the tool renames  
them to their final names and prints the `Wrote` lines. The checks include the SHA-1 of the  
`Content` of an `.xip`, the SHA-1 of the payload of an Xcode 4.1 or 4.2 installer for Lion (an  
error if it is missing, unless you pass `--no-verify`) and, with `--verify-signature`, the  
signed hashes of the SDK files of an Xcode 6 or 7 disk image.

- Without `-f`, an existing file at a final name is an error, checked before writing and again  
  at the rename.
- With `-f`, the rename replaces an existing file or symbolic link in one step. The old file is  
  never opened, followed or deleted first.

If the run fails before the renames, the tool deletes the temporary files and existing files stay  
unchanged. If a rename fails, the tool deletes the files it already renamed that did not exist  
before. Files that it replaced keep the new content. If the run is killed (Ctrl-C, `SIGTERM`, a  
crash), the temporary files stay in the output directory. Delete the `.part` files by hand. A  
file gets its final name only after its checks have passed.

### Memory and threads

The tool uses the smaller of the system's available memory and the process address space limit.

| Source | Memory used for the calculation |
|---|---|
| Linux | `MemAvailable` |
| macOS and BSD | Free and inactive pages |
| Windows | `ullAvailPhys` |
| Process limits | 2 GiB with 32-bit pointers. On POSIX, `RLIMIT_AS` and `RLIMIT_DATA` also apply. |

If the tool reduces the thread count, it reports the change and the available memory, for example  
`Using 11 threads instead of 32: about 2.9 GB of memory is available`. If you specify `-j`  
explicitly, the tool keeps that count and warns if the estimate exceeds the memory budget.

- **xz at level 5** needs an estimated 300 MB plus 150 MB per thread. Each encoder holds a  
  24 MiB block and about 94 MiB of state.
- **gzip** uses 4 MiB blocks and 0.2 to 8.6 MiB of encoder state per worker, depending on the level.
- **Buffered blocks** are limited to `2 * j + 2` per tarball, where `j` is the thread count.  
  This bounds buffering independently of input size.
- **Hard links within one SDK** require the tool to hold the file in memory while writing it.  
  The largest such file in Xcode 27.3 was 15 MB.

### Input limits

The tool rejects an input as soon as it encounters a value above one of these limits.

| Resource | Maximum | Applies to |
|---|---:|---|
| SDK directories | 64 | Each input |
| SDK aliases | 1,024 | Each input |
| Toolchain files, combined size | 128 MiB | Each input |
| SDK packages | 64 | Xcode 4.1 and 4.2 installers for Lion |
| Hard-linked files | 524,288 | Xcode 1 and 2 archives |
| Links without data | 524,288 | Xcode 1 and 2 archives |

### Progress and diagnostics

| Option | What the tool reports |
|---|---|
| `-q` | Errors only |
| `-v` | Entry order, chunks decoded and skipped, bytes read, thread count, estimated memory, SDK contents and each tarball's size before and after compression |
| `--list -v` | The SDK contents table without writing tarballs |
| `-vv` | Everything from `-v` plus the ranges of consecutive chunks decoded |

On terminals that support ANSI escape sequences, including Windows 10 and later, the tool  
updates the status of each SDK in place. Otherwise it prints one `Wrote ...` line per tarball.  
If writing finishes before the checksum check, it prints `Verifying the checksum of the input`  
and prints the `Wrote` lines after the check.  
These display settings do not affect the tarball contents.

### Compression

The following measurements are for the macOS SDK from Xcode 27.3.

| Format | Compressed size as a percentage of tar data | Approximate speed per thread |
|---|---:|---:|
| gzip, level 6 | 12.6% | 300 MB/s |
| xz, level 5 | 8.1% | 11 MB/s |

- **gzip** writes independent 4 MiB members with no file name, a timestamp of 0 and OS code 255.  
  For identical tar data, only the compression level affects the output bytes.
- **xz** uses blocks three times the size of the dictionary for the selected level, up to 64 MiB.  
  At level 5 the blocks are 24 MiB, and the output is about 4% larger than a single stream.

### Command Line Tools images

- **Xcode 11 and later** ship the newer and older macOS SDKs in separate packages.  
  The tool writes both SDKs.
- **Xcode 9 for macOS 10.13** stores each component in a separate flat package at the root of  
  the volume. The tool reads these packages, including `CLTools_SDK_macOS1013.pkg`.
- **Before Xcode 8.2**, the tools installed headers in `/usr` and `/System/Library/Frameworks`.  
  These images lack both `libSystem` and `.tbd` files, so programs cannot link against them.  
  The tool explains the problem and stops.

### Installed Xcode and Command Line Tools

The tool preserves each file's owner, mode and timestamp. If another user copied the tree,  
the copy may belong to that user. Use `--reproducible` to normalize these values.  
The file system handles APFS compression when the tool reads files.  
Directory inputs are unavailable on Windows.

### Xcode 1 and 2

Hard links become independent copies. If exactly one link contains the data, the tool copies  
it to every other link, regardless of which link appears first. If several links contain  
data and another has none, the tool reports an error.

Tests covered Xcode 1.0, 1.5 (MacBinary), the legacy tools 7K594, 2.2.1, 2.3, 2.4, 2.4.1 and 2.5.  
The tarball contents matched the files extracted from the same packages with  
`gzip -dc Archive.pax.gz | bsdtar`.

### Xcode 27.3

The `.aea` and `.xip` downloads contain different builds. Their SDKs differ in 13 empty  
directories, 8 Mach-O files, the modes of some directories and links, and timestamps.

</details>

## License

`xc-sdk-gen` and [common](../common/) are licensed under GPL-2.0-only with an exception for linking  
with OpenSSL and LibreSSL. See [COPYING](COPYING) and the [third-party library licenses](../common/formats/third_party/README.md).
