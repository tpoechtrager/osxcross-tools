# liblzma

The tools read and write xz data with liblzma, the library of xz-utils. It is the only
code that the tool does not write itself. Only `common/formats/compress/xz.cpp` includes `lzma.h`.

| File | Contents |
|---|---|
| `xz.version` | The version, the SHA-256 and the URL of the release tarball. |
| `probe.cpp` | The test program for the system library (see [../README.md](../README.md)). |
| `xz.mk` | Compiles the files of liblzma that the tool needs. |

## How it is built

`make` runs `../fetch.sh` and compiles the C files of liblzma into `common/obj/<target>/<key>/o/xz/`. It does not run the
build system of xz (no configure, no CMake). The file list and the defines in `xz.mk` follow
`CMakeLists.txt` of xz-utils: the xz container, LZMA1 and LZMA2 (encoder and decoder, with the
multithreaded stream encoder and decoder), CRC32, CRC64 and SHA-256, and no other filters. The
code of xz is compiled with `-w`; the warnings of our own code stay on.

- `../fetch.sh` downloads the tarball and checks its SHA-256 (see [../README.md](../README.md)). The build
  stops if the checksum differs.
- The tarball is kept in `third_party/xz/download/`, which `make clean` does not delete.
  The unpacked source is in `common/obj/xz-src/`.
- `XZ_SOURCE=<tarball or directory>` skips the download. A tarball is checked against the
  SHA-256 of `xz.version` as well. A directory is used as it is (the xz-utils source tree, with
  `src/liblzma/`); it can be another version.
- `CC` is the C compiler. By default it follows `CXX`: `clang++` gives `clang`, `g++` gives
  `gcc` and `x86_64-w64-mingw32-g++` gives `x86_64-w64-mingw32-gcc`.
- POSIX threads are used, and the Vista thread API of Windows with MinGW.

## Version and signature

Pinned: xz-utils 5.8.5 (released 2026-12-03), the release tarball `xz-5.8.5.tar.gz` from
<https://github.com/tukaani-project/xz/releases>. It was checked once with GnuPG before the
SHA-256 went into `xz.version`:

```sh
curl -LO https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz
curl -LO https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz.sig
curl -LO https://tukaani.org/misc/lasse_collin_pubkey.txt
gpg --import lasse_collin_pubkey.txt
gpg --verify xz-5.8.5.tar.gz.sig xz-5.8.5.tar.gz
sha256sum xz-5.8.5.tar.gz
```

`gpg` reported a good signature of Lasse Collin, key
`3690 C240 CE51 B467 0D30  AD1C 38EE 757D 6918 4620`, the key that signs the releases of
xz-utils. The key was taken from the xz-utils website (tukaani.org), and gpg does not certify
it ("not certified with a trusted signature"), so the check shows that the tarball is the one
that this key signed, not who the key belongs to.

To update, change `xz.version`, repeat the check above, and run the tests.

## System library

`probe.cpp` is the test of the system liblzma (see [../README.md](../README.md)). It compares
`LZMA_VERSION` with `lzma_version_number()`, decodes a stream that Python wrote, and encodes a fixed
buffer with `encodeXzBlock()` at levels 0 to 9 (in one call and in pieces), and compares the SHA-256
of each block with the table `BlockDigests`. The table holds what liblzma 5.8.5 gives. When the
pinned version changes, build `probe.cpp` against the new source (with `common/formats/compress/xz.cpp`,
`common/crypto/builtin/sha.cpp` and the objects of liblzma), run `probe --print` and paste the digests.

## License

liblzma is in the public domain (0BSD for the files of this version). The license of
the tools do not change by building it in.
