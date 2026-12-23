# Build options

Install the program in `$HOME/.local/bin/` with `make install PREFIX="$HOME/.local"`.  
To build a Windows executable on Linux, use `make CXX=x86_64-w64-mingw32-g++` with MinGW.

The build tests each system library before using it.  
Set `SYSTEM_LZMA`, `SYSTEM_LIBDEFLATE`,
`SYSTEM_BZIP2` or `SYSTEM_LZFSE` to `1` to require the system library or `0` to build the pinned
version.  
The default is `auto` for native builds and `0` for MinGW.  
`LZFSE=1` adds the LZFSE library of Apple (default: `LZFSE=0`, without it).  
See [Third-party libraries](../../common/formats/third_party/README.md).

For an offline build, pass local release archives or unpacked source directories to `make`.  
The build checks archive hashes against the pinned versions and uses directories as supplied.

| Make variable | Library | Used for |
|---|---|---|
| `XZ_SOURCE=<path>` | [`liblzma`](../../common/formats/third_party/xz/README.md) | Reading and writing xz streams |
| `LIBDEFLATE_SOURCE=<path>` | [`libdeflate`](../../common/formats/third_party/libdeflate/README.md) | Reading zlib data and writing gzip streams |
| `BZIP2_SOURCE=<path>` | [`libbz2`](../../common/formats/third_party/bzip2/README.md) | Reading bzip2 blocks in disk images |
| `LZFSE_SOURCE=<path>` | [LZFSE](../../common/formats/third_party/lzfse/README.md) (with `LZFSE=1`) | Reading LZFSE blocks of disk images and LZFSE compressed HFS+ files |

The checksums (SHA-1 of an `.xip` and of packages, SHA-256 of AEA segments) use `openssl` 3.0 or later
or `libressl` if the build finds a working one, else built-in code.  
The build prints `crypto: openssl` or `crypto: builtin`.  
`ENABLE_OPENSSL=auto|1|0` chooses at build time; with both built in,
`OSXCROSS_TOOLS_CRYPTO=openssl|builtin` chooses at run time.  
`HOST_CXX` (the compiler for a checksum
tool of the build machine, only needed without `sha256sum`, `shasum` or `sha256`) and `OWN_SHASUM`
are described in [compression library settings](../../common/docs/building.md#variables-of-the-formats-library).
