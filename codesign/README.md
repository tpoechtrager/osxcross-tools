# osxcross-codesign

A `codesign` for Linux and BSD hosts that signs Mach-O files and bundles for Apple's platforms in  
the format of Apple's `codesign`. It is written for OSXCross in C++11.

Work in progress: Mach-O files and bundles, ad hoc or with a certificate.

## Signing with a certificate

macOS keeps signing identities in keychains. Here a keychain is a PEM file with a private key
and its certificates, or a PKCS#12 file (`.p12`, needs OpenSSL):

```sh
./codesign -s identity.pem app.app
./codesign -s "Developer ID Application" --keychain identity.p12 app.app
```

`-s` names a file with one identity, or the SHA-1 or a part of the common name of a certificate in
the keychains of `--keychain` (extension) and `OSXCROSS_CODESIGN_KEYCHAIN=<file>:<file>`
(extension). `OSXCROSS_CODESIGN_PASSWORD=<password>` (extension) unlocks PKCS#12 files.
`SOURCE_DATE_EPOCH` sets the signing time.

Verification checks the CMS signature and the certificate chain, but not whether the root is
trusted: requirements decide that (`anchor apple`, `certificate root = H"..."`).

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
| `src/requirements/` | Code requirements: compiling, decompiling, evaluating. |
| `src/x509/` | Certificates, private keys, PEM and PKCS#12 identities. |
| `src/cms/` | The CMS signature of signatures with a certificate. |
| `src/identity/` | Finding identities, signing with them, checking CMS signatures. |
| `src/bundle/` | Bundles: their layout, `_CodeSignature/CodeResources` and nested code. |
| `src/program/` | The command line. |

## License

GPLv2 or later, see [COPYING](COPYING).
