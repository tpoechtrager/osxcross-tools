# LZFSE

LZFSE is the compression of Apple Archive streams (the default of `aa`), of AEA files and of ULFO
disk images, and it is one of the compressions of HFS+ files (decmpfs types 11 and 12). The tools
decode it with the LZFSE library of Apple, release 1.0 (BSD-3-Clause), if they are built with
`LZFSE=1`. The default is `LZFSE=0`: the data is then reported as not supported, with the hint to
set `LZFSE=1`. Only `common/formats/compress/lzfse.cpp` includes `lzfse.h`.

LZVN, which the HFS+ types 7 and 8 and the small blocks of LZFSE use, does not need the library. The
library does not export its LZVN decoder, so `common/formats/compress/lzvn.cpp` has its own.

| File | Contents |
|---|---|
| `lzfse.version` | The version, the SHA-256 and the URL of the release tarball, and the directory in it. |
| `probe.cpp` | The test program for the system library (see [../README.md](../README.md)). |
| `lzfse.mk` | Compiles the files of the library. |

## How it is built

With `LZFSE=1`, `make` runs `../fetch.sh` and compiles the C files into
`common/obj/<target>/<key>/o/lzfse/`: `lzfse_decode.c`, `lzfse_decode_base.c`, `lzfse_encode.c`,
`lzfse_encode_base.c`, `lzfse_fse.c`, `lzvn_decode_base.c` and `lzvn_encode_base.c`. The tools only
decode. The encoder is for the tests and for the test of a system library, which compress a buffer
and decode it again. The command line program and the build files of the library are not used. The
code is compiled with `-w`; the warnings of our own code stay on. `LZFSE=1` also defines
`OSXCROSS_TOOLS_LZFSE=1` for the sources of the formats library, which is how `compress/lzfse.cpp`
knows that the library is there.

- `../fetch.sh` downloads the tarball and checks its SHA-256 (see [../README.md](../README.md)). The build
  stops if the checksum differs.
- The tarball is kept in `third_party/lzfse/download/`, which `make clean` does not delete. The unpacked
  source is in `common/obj/lzfse-src/`.
- `LZFSE_SOURCE=<tarball or directory>` skips the download. A tarball is checked against the SHA-256
  of `lzfse.version` as well. A directory is used as it is (a source tree with `src/lzfse.h`).
- `CC` is the C compiler. By default it follows `CXX` as for liblzma.
- `SYSTEM_LZFSE=auto|1|0` chooses the liblzfse of the system (flags from `pkg-config lzfse`, else
  `-llzfse`) or the pinned version, as for the other libraries. The default is `auto`, and `0` for
  MinGW.

## System library

`probe.cpp` is the test of the system liblzfse. It decodes a stored block and an LZVN block that
are written by hand, checks that a cut-off stream is found, and compresses and decodes a fixed buffer.
Only the decoder matters to the tools, so the bytes of the compressor are not compared.

## Version

Pinned: LZFSE 1.0, the tag `lzfse-1.0` of <https://github.com/lzfse/lzfse>, as the tarball
<https://github.com/lzfse/lzfse/archive/refs/tags/lzfse-1.0.tar.gz> (the top directory in it is
`lzfse-lzfse-1.0`). It is the only release. GitHub makes this tarball from the tag; its SHA-256 in
`lzfse.version` was the same in two downloads on 2026-12-20. The project publishes no signature.
