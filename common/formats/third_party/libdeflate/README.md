# libdeflate

The tools write gzip output and reads zlib data with libdeflate (MIT license), a deflate library that
is much faster than zlib. Only `common/formats/compress/gzip.cpp` (compressor), `common/formats/compress/zlib.cpp`
(decompressor, for the table of contents of a XAR, the blocks of UDIF images and the chunks of HFS+
compression) and `common/formats/compress/gzip-reference.cpp` (a gzip decoder that the tests and
fuzz targets compare with the stream decoder of `gzip.cpp`) include `libdeflate.h`.

| File | Contents |
|---|---|
| `libdeflate.version` | The version, the SHA-256 and the URL of the release tarball. |
| `probe.cpp` | The test program for the system library (see [../README.md](../README.md)). |
| `libdeflate.mk` | Compiles the files of libdeflate that the tool needs. |

## How it is built

`make` runs `../fetch.sh` and compiles the C files into `common/obj/<target>/<key>/o/libdeflate/`: the deflate compressor and
decompressor, the gzip wrappers, CRC-32, Adler-32, the CPU feature detection and the helpers they use.
The zlib decompression wrapper is not built: `zlib.cpp` reads the 2 byte header and the
Adler-32 itself, to say which of them is wrong, because libdeflate reports only "bad data" for
all of them. The gzip decompression wrapper (`gzip_decompress.c`) is only used by
`gzip-reference.cpp`. The objects are members of the library of the formats, so a program that does
not refer to `decodeGzipReference()` (the tools) does not contain it. The build system of libdeflate (CMake) is not used. The code
of libdeflate is compiled with `-w`; the warnings of our own code stay on.

- `../fetch.sh` downloads the tarball and checks its SHA-256 (see [../README.md](../README.md)). The build
  stops if the checksum differs.
- The tarball is kept in `third_party/libdeflate/download/`, which `make clean` does not delete.
  The unpacked source is in `common/obj/libdeflate-src/`.
- `LIBDEFLATE_SOURCE=<tarball or directory>` skips the download. A tarball is checked against the
  SHA-256 of `libdeflate.version` as well. A directory is used as it is (the libdeflate source tree,
  with `libdeflate.h`); it can be another version.
- `CC` is the C compiler. By default it follows `CXX` as for liblzma (`clang++` gives `clang`,
  `g++` gives `gcc`, `x86_64-w64-mingw32-g++` gives `x86_64-w64-mingw32-gcc`).
- The x86 and ARM CPU feature files compile to nothing on other processors. libdeflate chooses
  its code at run time; the compressed bytes do not depend on the CPU (tested by the unit tests
  only on this machine).

## System library

`probe.cpp` is the test of the system libdeflate (see [../README.md](../README.md)). libdeflate has no
function that reports its version, so the header and the library cannot be compared; the test relies
on the output instead. It decodes a zlib stream that Python wrote, checks that a wrong Adler-32 is
found, encodes a fixed buffer with `encodeGzipBlock()` at levels 1 to 12 and compares the SHA-256 of each
gzip member with the table `MemberDigests` (libdeflate 1.27), and decodes a zlib stream that it
builds from the deflate data of its own output. When the pinned version changes, build `probe.cpp`
against the new source (with `common/formats/compress/gzip.cpp`, `zlib.cpp`, `common/crypto/builtin/sha.cpp` and the objects
of libdeflate), run `probe --print` and paste the digests.

## Version and signature

Pinned: libdeflate 1.27 (released 2026-12-01), the release tarball `libdeflate-1.27.tar.gz` from
<https://github.com/ebiggers/libdeflate/releases>. libdeflate publishes no signature for the tarball.
The release tag `v1.27` is signed, so the check was:

```sh
curl -LO https://github.com/ebiggers/libdeflate/releases/download/v1.27/libdeflate-1.27.tar.gz
sha256sum libdeflate-1.27.tar.gz
git clone --branch v1.27 https://github.com/ebiggers/libdeflate.git
curl -L https://github.com/ebiggers.gpg | gpg --import
git -C libdeflate verify-tag v1.27
git -C libdeflate archive --prefix=libdeflate-1.27/ HEAD | tar x -C /tmp/a
tar xzf libdeflate-1.27.tar.gz -C /tmp/b && diff -r /tmp/a/libdeflate-1.27 /tmp/b/libdeflate-1.27
```

`git verify-tag` reported a good signature of Eric Biggers (primary key
`EB39 7C1F F130 EC7D 01ED  6445 02C7 A73D 84B0 447C`, signing subkey
`9A72 FB14 35CE D45F 89ED  9843 F35C 2978 BE92 8E2B`). The key comes from his GitHub account, gpg
does not certify it, and it is marked expired (as is usual for old signing keys), so the check shows
that the tag was signed by that key, not who the key belongs to. The tarball has exactly the files
of the tag (`diff -r` found no difference). The SHA-256 of the tarball is in `libdeflate.version`.

To update, change `libdeflate.version`, repeat the check above, and run the tests.
