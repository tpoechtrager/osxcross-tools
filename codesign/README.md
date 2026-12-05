# osxcross-codesign

A `codesign` for Linux and BSD hosts that signs Mach-O files and bundles for Apple's platforms in  
the format of Apple's `codesign`. It is written for OSXCross in C++11.

Work in progress.

## Building

```sh
make
```

The crypto code sits behind the interface in `src/crypto/crypto.h`. It uses OpenSSL 3.0 or later  
if it is found, and a builtin implementation otherwise; see `config.mk` for the variables that  
choose. Tests: [tests/README.md](tests/README.md).

## Source layout

| Directory | Contents |
|---|---|
| `src/crypto/` | Hashes and signatures behind one interface; backends in `openssl/` and `builtin/`. |

## License

GPLv2 or later, see [COPYING](COPYING).
