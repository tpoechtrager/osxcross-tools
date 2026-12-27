# Building

See [Building](../../README.md#building) for the dependencies and for building all tools.  
To build only `xc-sdk-gen`, run `make` in its directory.

- [Compression libraries](#compression-libraries)
- [OpenSSL](#openssl)
- [Windows](#windows)

## Compression libraries

The build uses liblzma, libdeflate and libbz2 of your system if they pass a test.  
Otherwise, it downloads a fixed version of the library and builds it.

| Make variable | Effect |
|---|---|
| `SYSTEM_LZMA=auto\|1\|0`<br>`SYSTEM_LIBDEFLATE=auto\|1\|0`<br>`SYSTEM_BZIP2=auto\|1\|0` | Use the library of the system if it works (default), require it, or always build the fixed version. |
| `LZFSE=1` | Add support for LZFSE with Apple's library. It is off by default. |

[Variables of the formats library](../../common/docs/building.md#variables-of-the-formats-library) lists the others.  
The first build also downloads [Apple's certificates](../../common/formats/third_party/apple-roots/README.md) and needs a network connection.

## OpenSSL

The checksums use OpenSSL 3.0 or later, or LibreSSL, if the build finds a working version.  
Otherwise, `xc-sdk-gen` uses its own code. The build prints `crypto: openssl` or `crypto: builtin`.  
The [variables](../../codesign/docs/building.md#openssl) are the same as for `codesign`.

## Windows

MinGW on Linux builds an `xc-sdk-gen.exe`:

```sh
make CXX=x86_64-w64-mingw32-g++
```

This always builds the compression libraries, because the ones of the system do not fit.
