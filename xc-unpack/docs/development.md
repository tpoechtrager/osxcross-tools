# Development

- [Building](#building)
- [Tests](#tests)
- [Source layout](#source-layout)
- [How a format is detected](#how-a-format-is-detected)
- [Containers inside containers](#containers-inside-containers)
- [Disk images](#disk-images)
- [What is checked](#what-is-checked)
- [Signatures](#signatures)

The rules of `x` are described in [Extraction rules](extraction-rules.md).

## Building

```sh
make                  # builds ./xc-unpack
make LZFSE=1          # with Apple's LZFSE library
make check            # runs the tests (needs Python 3)
./check_coding_style.sh
```

`LZFSE=1` downloads release 1.0 of the library and compares its checksum.  
See [Building](../../README.md#building) for the requirements  
and [Variables of the formats library](../../common/docs/building.md#variables-of-the-formats-library) for the other libraries.

Build for Windows with `make CXX=x86_64-w64-mingw32-g++`.

## Tests

[tests/README.md](../tests/README.md) describes the tests, their data and a script that compares `x` with other tools.

The fuzz target runs the commands of `xc-unpack` on its input. It needs Clang:

```sh
make fuzz
make -C fuzz corpus
mkdir -p /tmp/tool-corpus
fuzz/obj/fuzz-tool -timeout=10 -rss_limit_mb=2048 -max_total_time=300 /tmp/tool-corpus fuzz/obj/corpus/tool
```

[fuzz/fuzz-tool.cpp](../fuzz/fuzz-tool.cpp) describes the input.  
The parsers of the formats have their own targets in [common/fuzz](../../common/fuzz/README.md).

## Source layout

| Path | Contents |
|---|---|
| `src/program/` | Command line |
| `src/detect/` | Detection and names of the formats |
| `src/handler/` | The commands of each format, and the helpers that they share, such as the session of `x` |
| `src/listing/` | The lines of `ls` |
| `src/io/` | Output |
| `common/formats/extract/` | The extractor of `x`. It does not know the formats and is shared with other tools. |
| `tests/` | Unit tests of each module. `tests/scripts/` creates the test data. |
| `fuzz/` | The libFuzzer target and the script for its first inputs |

`src/handler/xar` also handles installer packages.

## How a format is detected

The first match counts:

1. **MacBinary:** a header with a valid layout and CRC-16.  
   It comes first, because the file can end with the trailer of the disk image inside.
2. **Disk image:** the `koly` trailer in the last 512 bytes.  
   The start of an image is compressed data that can look like another format.
3. **Sparse image:** `sprs` at the start. It comes before the trailer, because the last band can  
   end with the trailer of a disk image. A directory with `Info.plist` and `bands` is a sparse bundle.
4. **APFS container:** `NXSB` at offset 32 and a valid checksum of the first block.
5. **Magic number at the start:** `xar!`, `pbzx` (also `pbze`, `pbzz`, `pbz4`, `pbzb`),  
   `AEA1`, `AA01`, `070707`, `070701`, `070702`, gzip, xz or bzip2.

Some formats need a second look:

- **XAR** is an `.xip` if the member `Content` is stored without compression and starts with `pbzx`.  
  It is an installer package if it has a file `Distribution`  
  or `Payload` at the top level, or a file `<name>.pkg/Payload`.  
  `LargeSegmentedPayload` counts like `Payload`.
- **gzip, xz and bzip2** contain cpio if the decompressed data starts with a cpio magic number.

A file with `NXSB` and a wrong checksum is reported as a damaged APFS container, if nothing else matches.  
A file with a known magic number and damaged contents is reported as recognized, but unreadable.

## Containers inside containers

`xc-unpack` opens these formats inside others:

- cpio in gzip, xz, bzip2, pbzx and its variants, and in the `Content` of an `.xip`
- cpio in the members `Payload` and `Scripts` of a package
- Apple Archive in AEA, pbzx and its variants
- a disk image in the data fork of a MacBinary file
- HFS+ and APFS in a disk image

Other members of a XAR archive are files. The member `Metadata` of an `.xip` is not read.  
Several gzip, xz or bzip2 streams one after the other, and the padding between xz streams, are read as one stream.

**Files of Apple's `aa`:** compressed archives from `aa archive` on macOS 26 have the same layout as pbzx.  
The first four bytes name the compression: `pbzx` (xz), `pbzz` (zlib), `pbze` (LZFSE), `pbz4` (LZ4) and `pbzb` (LZBITMAP).  
The layout was derived from such files. The reader uses the size of each chunk and does not expect a fixed size.

## Disk images

**Blocks:** raw, zero, ignore, zlib, bzip2, ADC, LZMA (`ULMO`, an xz stream) and, with `LZFSE=1`, LZFSE (`ULFO`).  
An image with another type of block is refused when it is opened.

**Compressed files:** LZVN (decmpfs types 7 and 8), stored data (9 and 10) and LZBITMAP (13 and 14) are built in.  
LZFSE (11 and 12) needs `LZFSE=1`. For a type that cannot be read, `ls -s` prints `ERROR` and ends with status 2.  
An unknown type gives status 1 with `cat` and `x`.

**HFS+ hard links:** a hard link to a file has the data and attributes of its target.  
A hard link to a directory is listed and extracted as a copy of the directory.  
Missing targets, cycles and more than 4,194,304 entries through such links are errors.  
The internal directories of HFS+ for hard links are not listed.

**APFS:**

- The entries of a directory are sorted by the bytes of their names.
- If the latest checkpoint is damaged, an older one is used, and the tool reports it.
- If one of several containers is damaged, there is a warning, and the others are used.
- Encrypted volumes, Fusion Drives, GPT with sectors of 4096 bytes, seals with SHA-512/256 and volumes  
  that are marked for a reset to a snapshot end with status 4.
- `ls -s` reads at most 64 GiB plus 64 times the size of the container. For files beyond that, it prints `ERROR`.

**Threads:** `x` reads ahead and writes files with several threads.  
It uses one thread if fewer than 124 files can be open, or if the umask removes a permission of the owner.

## What is checked

| Format | Checked | Not checked |
|---|---|---|
| `.xip` | Table of contents and headers of the chunks. After the whole stream was read, the SHA-1 of `Content` (1). | `Metadata` |
| XAR | SHA-1 or SHA-256 of the table of contents. For `cat` and `x`, the checksum of the stored member before writing and that of the decompressed member after the last byte (1). The size of the decompressed member. | Other kinds of checksums, members in `ls` |
| Installer package | As XAR | |
| pbzx, pbze, pbzz | The checksum of the compression in each decoded chunk: that of the xz stream, if any, or Adler-32 with zlib | LZFSE has no checksum. |
| AEA | Headers and tables of all clusters. The SHA-256 of each decoded segment (1). | MACs, without `--verify-signature` |
| Apple Archive | Structure of the records | Contents |
| cpio | Structure up to the trailer | Checksums of the format `070702` |
| gzip | CRC-32 and length of each member | |
| xz | CRC-32, CRC-64 or SHA-256 of each block, if any | |
| bzip2 | CRC-32 of each block and of the stream | |
| MacBinary | CRC-16 of the header | Resource fork |
| Disk image | Block tables and position of every block | CRC-32 of the data fork and of the blocks |
| APFS | Checksums of the structures. On sealed volumes, the hashes of the file system tree and, for `x`, `cat` and `ls -s`, of the file data (1). | Signature of the root hash, file data on other volumes |

(1) Not with `--no-verify`.

Signatures are only checked with `--verify-signature`. `bench` does not compute the SHA-1 of an `.xip`.

`cat` writes while it decodes, so an error at the end can leave a part of the output.

## Signatures

The Apple root certificates are [built in](../../common/formats/third_party/apple-roots/README.md).  
Revocation is never checked, because this needs the network.

### `.xip` and `.pkg`

All of this must be true before the command runs:

- The table of contents has an RSA signature over its SHA-1 or SHA-256,  
  made with the key of the first certificate in the table.
- This certificate chains to an Apple root through the certificates in the table,  
  and it is one of the accepted signers below.
- If there is a CMS signature, it signs the same digest,  
  its signer passes the same check, and it has a valid timestamp token.  
  The authority of the token must chain to the same Apple root and have the extended key usage *timeStamping*.
- The stored bytes of every member match the table. This reads the whole archive once more.

A package without an RSA signature, such as the Command Line Tools for Xcode 27.3, needs a CMS signature with a timestamp.  
A wrong RSA signature is always an error. `-v` says which of the two signatures were checked.

The accepted signers are:

| Signer | Used for |
|---|---|
| *Software Update*, extended key usage `1.2.840.113635.100.4.1` with Apple's marker extensions | `.xip` files and Command Line Tools |
| *Development Update*, extended key usage `1.2.840.113635.100.4.1.1` with its own marker | Xcode 11.4 to 12.5 beta 3 |
| Signers without markers below the intermediate certificate of 2007 to 2015 | Xcode 3.2.6 and 4.2 |
| Signers without markers below the intermediate certificate of 2011 to 2019 | Command Line Tools of 2013 to 2015, `.xip` files from Xcode 8 to the GM seeds of Xcode 11 |

The two intermediate certificates are compared by their SHA-256.

**The time that counts:** with a timestamp token, the certificates must have been valid at that time.  
Of the `.xip` files, only those of Xcode 10, 10.1, 10.2, 10.2.1, 10.3 and 11 have a token, and not their beta versions.  
Without a token, the signer and the intermediate certificate can have expired,  
if each of them was issued while its issuer was valid. The root must be valid now.  
A certificate that is not valid yet is an error.

Apple signs the table of contents with SHA-1, so the signature protects only as well as SHA-1.

### `.aea`

Only profile 0 is supported. It is signed, but not encrypted, and its keys are public.

- The certificates must chain to Apple Root CA - G3.  
  The root must be valid now, the others can have expired. There is no timestamp.
- The ECDSA signature covers the prologue, which protects the MAC of the root header.  
  The root header leads to the MACs of all clusters.
- All of these are checked before the command writes anything.
- The commands check the MAC of each segment before they decode it, and its SHA-256 afterwards.  
  Segments that are not needed are not checked, and `info` reads no segments.

If a segment is wrong, the command ends with status 1. The output of the earlier segments remains.

### Disk images

The size of the file is looked up in the [list of known archives](../../common/formats/known-archives/README.md).  
Only if an entry has this size, the whole file is hashed with SHA-256 or SHA-1, depending on the entry.  
For a MacBinary file, this is the data fork.

A signed archive never uses the list.
