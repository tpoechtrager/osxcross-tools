# Build options

The build checks for a working copy of `openssl` (3.0 or later) or `libressl` and prints the
selected crypto backend.  
If the test fails, the build uses the built-in implementation.  
The test log and cached result are in `common/obj/<target>/probe-<id>/openssl-probe/`.  
The crypto code is in [../common/crypto/](../../common/crypto/), which the other tools build too; the
variables below work for every tool that uses it.

| Make variable | Effect |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | Probe the library (default), require it without probing, or disable it. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Override the flags from `pkg-config libcrypto` or the fallback `-lcrypto`. |
| `BUILTIN=0` | Omit the built-in backend. |
| `CRYPTO=openssl\|builtin` | Choose the default backend. |

If both backends are available, set `OSXCROSS_TOOLS_CRYPTO=openssl|builtin` (extension)
to select one at run time.  
ECDSA signatures can vary between runs with `libressl` or `openssl`
before 3.2 because these libraries use random nonces.

## Windows

With MinGW-w64, the build on Linux gives `codesign.exe`, which runs without other files.  
It uses the builtin crypto backend and the Windows API for files, the console and the network:

```sh
make CXX=x86_64-w64-mingw32-g++
```

Paths may be written as `C:\x\y`, `C:/x/y` or `\\server\share\x`; the output uses `C:/x/y`.  
Symbolic links in a bundle are read without special rights, but the tests of `tests/` do not run on
Windows.

## Apple issuer certificates

The build downloads the Apple intermediates and caches them for subsequent builds.  
With `OFFLINE=1`, provide the certificate files in the download cache or in the directory set by `APPLE_ROOTS_SOURCE`.  
See the [certificate manifests and build options](../../common/formats/third_party/apple-roots/README.md).
