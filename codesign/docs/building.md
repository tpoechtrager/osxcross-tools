# Building

See [Building](../../README.md#building) for the dependencies and for building all tools.  
To build only `codesign`, run `make` in its directory.

## OpenSSL

`codesign` uses OpenSSL 3.0 or later, or LibreSSL 3.4.1 or later, if the build finds a working version.  
Otherwise, it uses its own code. The build prints which one it chose. It does not fail because of OpenSSL  
unless you set `ENABLE_OPENSSL=1`.

| Make variable | Effect |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | Use OpenSSL if it works (default), require it, or do not use it. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Set the flags for OpenSSL instead of asking `pkg-config`. |
| `BUILTIN=0` | Leave out the built-in code. |
| `CRYPTO=openssl\|builtin` | Choose the default if both are included. |

You can also choose when you run the program, with `OSXCROSS_TOOLS_CRYPTO=openssl` or  
`OSXCROSS_TOOLS_CRYPTO=builtin` (extension). `productsign` and `pkgutil` use the same variables.

## Offline builds

The build downloads the certificates of Apple's issuers once and keeps them.  
For a build without a network connection, see [Apple certificates](../../common/formats/third_party/apple-roots/README.md).

## Windows

MinGW-w64 on Linux builds a `codesign.exe` that needs no other files:

```sh
make CXX=x86_64-w64-mingw32-g++
```

You can write paths as `C:\x\y`, `C:/x/y` or `\\server\share\x`.
