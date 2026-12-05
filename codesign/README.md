# osxcross-codesign

A `codesign` for Linux and BSD hosts that signs Mach-O files and bundles for Apple's platforms in  
the format of Apple's `codesign`. It is written for OSXCross in C++11.

Work in progress: ad-hoc signatures of Mach-O files and bundles.

## Building

```sh
make
./codesign -s - path/to/program
./codesign -dvvv path/to/program
./codesign -v path/to/program
```

The crypto code sits behind the interface in `src/crypto/crypto.h`. It uses OpenSSL 3.0 or later  
if it is found, and a builtin implementation otherwise; see `config.mk` for the variables that  
choose. Tests: [tests/README.md](tests/README.md).

## Source layout

| Directory | Contents |
|---|---|
| `src/util/` | Byte order, hexadecimal and base64 text, files. |
| `src/crypto/` | Hashes and signatures behind one interface; backends in `openssl/` and `builtin/`. |
| `src/plist/` | Property lists: reading XML and binary, writing XML. |
| `src/der/` | Reading and writing DER (ASN.1). |
| `src/macho/` | Reading Mach-O files and making room for a signature. |
| `src/signature/` | Apple's signature format: SuperBlob, CodeDirectory, entitlements. |
| `src/sign/` | Signing Mach-O files. |
| `src/verify/` | Checking signatures. |
| `src/display/` | The output of `codesign -d`. |
| `src/bundle/` | Bundles: their layout, `_CodeSignature/CodeResources` and nested code. |
| `src/program/` | The command line. |

## License

GPLv2 or later, see [COPYING](COPYING).
