# bzip2

The tools decode the bzip2 blocks of disk images (UDBZ), the bzip2 members of XAR archives and
standalone bzip2 files with libbz2 of bzip2 1.0.8 (BSD-style license). Only
`common/formats/compress/bzip2.cpp` includes `bzlib.h`.

| File | Contents |
|---|---|
| `bzip2.version` | The version, the SHA-256 and the URL of the release tarball. |
| `probe.cpp` | The test program for the system library (see [../README.md](../README.md)). |
| `bzip2.mk` | Compiles the files of libbz2. |

## How it is built

`make` runs `../fetch.sh` and compiles the C files into `common/obj/<target>/<key>/o/bzip2/`: the seven files of the library
(`blocksort.c`, `bzlib.c`, `compress.c`, `crctable.c`, `decompress.c`, `huffman.c`, `randtable.c`).
The compressor is only there because `bzlib.c` refers to it; the tools only decompress. The Makefile of
bzip2 and the bzip2 program are not used. The code of bzip2 is compiled with `-w`; the warnings of our
own code stay on.

- `../fetch.sh` downloads the tarball and checks its SHA-256 (see [../README.md](../README.md)). The build
  stops if the checksum differs.
- The tarball is kept in `third_party/bzip2/download/`, which `make clean` does not delete. The unpacked
  source is in `common/obj/bzip2-src/`.
- `BZIP2_SOURCE=<tarball or directory>` skips the download. A tarball is checked against the SHA-256
  of `bzip2.version` as well. A directory is used as it is (the bzip2 source tree, with `bzlib.h`); it
  can be another version.
- `CC` is the C compiler. By default it follows `CXX` as for liblzma (`clang++` gives `clang`,
  `g++` gives `gcc`, `x86_64-w64-mingw32-g++` gives `x86_64-w64-mingw32-gcc`).

## System library

`probe.cpp` is the test of the system libbz2 (see [../README.md](../README.md)). `bzlib.h` of bzip2 1.0.8
has no version macro, so the version that `BZ2_bzlibVersion()` reports is only printed. The test decodes two
streams that Python wrote, checks that a corrupt stream is found, and compresses and decodes a
fixed buffer. Only the decoder matters to the tool, so the bytes of the compressor are not compared.

## Version and signature

Pinned: bzip2 1.0.8 (released 2019-07-13), the release tarball `bzip2-1.0.8.tar.gz` from
<https://sourceware.org/pub/bzip2/>. It is the latest release. The check was:

```sh
curl -LO https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
curl -LO https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz.sig
curl -LO https://sourceware.org/pub/bzip2/gpgkey-5C1D1AA44BE649DE760A.gpg
curl -LO https://sourceware.org/pub/bzip2/sha512.sum
GNUPGHOME=$(mktemp -d) gpg --import gpgkey-5C1D1AA44BE649DE760A.gpg
GNUPGHOME=... gpg --verify bzip2-1.0.8.tar.gz.sig bzip2-1.0.8.tar.gz
grep 'bzip2-1.0.8.tar.gz$' sha512.sum; sha512sum bzip2-1.0.8.tar.gz
sha256sum bzip2-1.0.8.tar.gz
```

`gpg --verify` reported a good signature of Mark Wielaard (primary key
`EC3C FE88 F6CA 0788 774F  5C1D 1AA4 4BE6 49DE 760A`, signing subkey
`1276 8A96 7959 9010 7A0D  2FDF FC57 E3CC ACD9 9A78`). The key comes from the same download directory
(it is the key that the bzip2 project publishes), gpg does not certify it, so the check shows that the
tarball was signed by that key, not who the key belongs to. The SHA-512 of the tarball equals the one
in `sha512.sum` of the download directory
(`083f5e67...a30b9f3`). The SHA-256 in `bzip2.version` was computed from that tarball (2026-12-18).

To update, change `bzip2.version`, repeat the check above, and run the tests.
