# How SDKs are packaged

This page is for developers. It describes how `xc-sdk-gen` finds the SDKs and writes the tarballs.

- [Contents of a tarball](#contents-of-a-tarball)
- [XIP](#xip)
- [AEA](#aea)
- [Disk images](#disk-images)
- [Compression](#compression)
- [Memory and threads](#memory-and-threads)
- [Output files](#output-files)
- [Limits](#limits)
- [Signatures](#signatures)
- [Source layout](#source-layout)

## Contents of a tarball

- The names follow `gen_sdk_package.sh` of OSXCross.  
  If several links refer to an SDK, the one with the longest version is used,  
  for example `MacOSX27.3.sdk` and not `MacOSX27.sdk`. SDKs without such a link are skipped.
- The directory in the tarball has the same name.
- If an SDK has no libc++ headers, they are added from the toolchain. Unlike the script, `xc-sdk-gen`  
  creates no empty `usr/include/c++` if the toolchain has none either.
- With a full Xcode, the macOS SDK also gets the manual pages.
- Files of the toolchain replace files of the SDK with the same path.
- Symbolic links stay as they are. Hard links become independent copies.
- Paths with `..` in an SDK are an error. Entries with an absolute path are not part of an SDK and are ignored.
- The targets of symbolic links are not checked, because SDKs use targets such as `../../..`.  
  They can have up to 4096 bytes.

## XIP

An `.xip` contains a cpio archive in a pbzx stream, which consists of chunks.  
The first pass looks for the SDKs, their links and the files of the toolchain, and notes which chunks each SDK needs.  
The second pass only decodes these chunks.

Only the first path of a hard-linked file has the data. The later ones contain the text `NULLcanary`.  
The tool therefore copies the data of the first path to every SDK and path that needs it.

## AEA

The entries of the Apple Archive are sorted by path.  
The tool reads every eighth segment and then only the parts between which it found SDKs and files of the toolchain.  
For small archives, or if the paths are not in order, it reads the whole index.

Every hard link has its own data. A selected one without data is an error.  
Entries have no time. They get the time of the extraction, or the fixed time of `--reproducible`.

## Disk images

The tool reads the HFS+ catalog twice: first to find the SDKs, then to write them in the order of the catalog.  
From the Command Line Tools, it reads the installer packages with the SDKs and the missing libc++ headers.

| Command Line Tools | Layout |
|---|---|
| for Xcode 11 and later | The newer and the older macOS SDK are in separate packages. |
| for Xcode 9 on macOS 10.13 | Each part is a package at the root of the image, such as `CLTools_SDK_macOS1013.pkg`. |

These blocks of disk images are supported: zlib, bzip2, ADC, LZMA (ULMO) and, with `LZFSE=1`, LZFSE (ULFO).  
Compressed HFS+ files can use zlib (types 3 and 4), LZVN (7 and 8), no compression (9 and 10), LZBITMAP (13 and 14)  
and, with `LZFSE=1`, LZFSE (11 and 12). A MacBinary II or III header around the image (`.dmg.bin`) is skipped.

In the archives of Xcode 1 and 2, exactly one hard link can have the data. It is copied to the others.  
If several have data and another one has none, this is an error.

## Compression

All tarballs share one pool of threads. The threads compress independent blocks, which are written in order.

| Format | Block size | Size for the macOS SDK of Xcode 27.3 | Speed per thread |
|---|---|---:|---:|
| gzip, level 6 | 4 MiB, each a gzip member of its own | 12.6 % of the tar data | about 300 MB/s |
| xz, level 5 | 24 MiB (three times the dictionary, at most 64 MiB) | 8.1 % of the tar data | about 11 MB/s |

The gzip members have no file name, the time 0 and the OS code 255, so the output only depends on the data and the level.  
With xz, the blocks make the file about 4 % larger than a single stream.  
A tar archive ends with two zero blocks and is not padded to 10 KiB.

## Memory and threads

The number of threads is reduced if the estimated memory is more than 80 % of the available memory.  
With `-j`, there is only a warning. Available memory is the smaller one of the free memory and the limit of the process:

| System | Free memory |
|---|---|
| Linux | `MemAvailable` |
| macOS and BSD | free and inactive pages |
| Windows | `ullAvailPhys` |

The limits are `RLIMIT_AS` and `RLIMIT_DATA` on POSIX systems, and 2 GiB for a 32-bit program.

- **xz at level 5** needs about 300 MB, and 150 MB for each thread.
- **gzip** needs a block of 4 MiB and 0.2 to 8.6 MiB for the encoder in each thread, depending on the level.
- **Blocks that wait** are limited to `2 * j + 2` for each tarball, where `j` is the number of threads.
- **A hard-linked file** is kept in memory while it is written. The largest one in Xcode 27.3 has 15 MB, and the limit is 128 MiB.

## Output files

Every file is written under a temporary name, such as `.MacOSX15.5.sdk.tar.xz.part`.  
If the name is taken, the tool uses `.MacOSX15.5.sdk.tar.xz.1.part` and so on.  
It never opens or deletes a file that it did not create.

When all files of an input are complete and all checks have passed, they are renamed.

- **Without `-f`,** an existing file is an error. This is checked before writing and again when renaming.
- **With `-f`,** the rename replaces a file or symbolic link in one step.
- **If a rename fails,** the new files of this input are deleted again. Files that were replaced keep the new contents.

With an `.xip`, the SHA-1 of the whole contents can take longer than the extraction.  
The tool then prints `Verifying the checksum of the input` before the final names appear.

## Limits

An input above one of these limits is refused:

| What | Maximum | Applies to |
|---|---:|---|
| SDKs | 64 | every input |
| Links to SDKs | 1,024 | every input |
| Files added from the toolchain, together | 128 MiB | every input |
| A hard-linked file with two paths in one SDK | 128 MiB | `.xip`, `.aea`, Command Line Tools, Xcode 1 and 2 |
| SDK packages | 64 | Xcode 4.1 and 4.2 for Lion |
| Hard-linked files | 524,288 | every input |
| Links without data | 524,288 | Xcode 1 and 2 |
| Hard links in the SDKs after the first | 524,288 | `.xip`, `.aea`, Command Line Tools |

## Signatures

`--verify-signature` never checks for revocation. Everything ends at Apple root certificates that are
[built into the program](../../common/formats/third_party/apple-roots/README.md).  
The [xc-unpack guide](../../xc-unpack/docs/development.md#signatures) lists the accepted signers of packages and the time that counts.

**XIP:** the RSA signature of the table of contents is checked before anything is written,  
and the CMS signature if there is one.  
The table contains the SHA-1 of the contents. With one thread, it is compared before writing.  
With more threads, it is compared during the extraction, and the tarballs keep their temporary names until it matches.

**Command Line Tools:** before anything is written, every package must have a valid signature,  
and the data of every member must match the table. A package that only has a CMS signature needs a trusted timestamp.  
The disk image itself is not signed.

**AEA:** the archive must have profile 0 and the known signing group of Apple.  
Before writing, the tool checks the certificates up to Apple Root CA - G3, the ECDSA signature  
and the authentication codes (MACs) of the root and all cluster headers.  
It checks the MAC of each segment before it decodes it.  
Segments that are not read remain unchecked. There is no timestamp.  
The root must be valid now, the other certificates can have expired.

**Xcode 6 and 7:** the tool checks the signature of the first architecture of `Xcode.app/Contents/MacOS/Xcode`.

- The signer must be Apple's *Software Signing* certificate with the marker `1.2.840.113635.100.6.22`,  
  below the pinned Apple Code Signing CA and Apple Root CA.  
  Both the signer and the CA have expired, and there is no timestamp.
- In 7.2.1 and 7.3, which Apple signed again,  
  the signature covers the CodeDirectory through signed attributes with its SHA-256.
- The CodeDirectory contains the hashes of `Info.plist` and `CodeResources`. The latter lists the hashes of all files.
- The paths and link targets of the SDKs must match this list in both directions, also with `--list`.  
  The same applies to the libc++ headers and manual pages. Rules that allow missing files are ignored.
- Each file is compared with its SHA-256, or with its SHA-1 if there is no SHA-256.  
  Of the tested versions, only 7.2.1 and 7.3 have SHA-256.
- Executables, directories, permissions, owners and the rest of the image are not covered.  
  Nested code in an SDK is not supported.

This was tested with 6.0.1, 6.4, 7, 7.2.1, 7.3 and 7.3.1. Xcode 4.3 to 5.1.1 do not list the SDKs in their signature.

**Known downloads:** if the check of a disk image fails, the size and hash of the whole file are looked up in the  
[list](../../common/formats/known-archives/README.md). For a MacBinary file, this is the data fork.

## Source layout

| Directory | Responsibility |
|---|---|
| [src/program](../src/program/) | Parse arguments and select the operation. |
| [src/sdk](../src/sdk/) | Match platform names and SDK paths, then select toolchain additions. |
| [src/extract](../src/extract/) | Index the input, route files to SDKs and write the tarballs. |
| [common/formats](../../common/formats/) | Read archives and images and handle compression. |
