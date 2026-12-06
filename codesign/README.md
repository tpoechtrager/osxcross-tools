# osxcross-codesign

A `codesign` for Linux and BSD hosts that signs Mach-O files and bundles for Apple's platforms in  
the format of Apple's `codesign`. It is written for OSXCross in C++11.

Work in progress: Mach-O files and bundles, ad hoc or with a certificate.

## Signing with a certificate

macOS keeps signing identities in keychains, and `codesign -s <name>` searches them. Here a  
keychain is a file or a directory of files:

- a PEM file with private keys and certificates,
- a PKCS#12 file (`.p12`), as `security export -f pkcs12` on macOS or `openssl pkcs12 -export`  
  writes it,
- a certificate in DER (`.cer`), as Apple's developer site hands it out.

In a directory, codesign reads the files with the extensions `.p12`, `.pfx`, `.pem`, `.cer`,  
`.crt`, `.der` and `.key`. The keys and certificates of all files are combined, so an  
intermediate certificate can be in a file of its own.

Without `--keychain`, codesign searches `$XDG_CONFIG_HOME/osxcross/keychains/`, or  
`~/.config/osxcross/keychains/` if `XDG_CONFIG_HOME` is not set. This directory takes the place  
of the keychain search list of macOS, so that Xcode projects and CMake, which only run  
`codesign -s "Apple Development" ...`, find the identity.

```sh
mkdir -p ~/.config/osxcross/keychains
cp identity.p12 ~/.config/osxcross/keychains/
./codesign -s "Apple Development" app.app
./codesign -s "Developer ID Application" --keychain identity.p12 app.app
./codesign -s identity.pem app.app
```

`-s` takes the SHA-1 of the certificate (40 hexadecimal digits) or a part of its common name,  
ignoring case. As on macOS, certificates that have expired are skipped. A file name (extension)  
selects the only identity in that file.

PEM files and PKCS#12 files without a password are read directly. For a PKCS#12 file with a  
password, codesign asks for the password if the standard input and the standard error are a  
terminal, and only if the other files have no match. Without a terminal, such a file is an error.  
For builds, store the identity without a password, for example with  
`security export -t identities -f pkcs12 -P "" -o identity.p12` on macOS, or as PEM.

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
| `src/dmg/` | The trailer of disk images (UDIF) and where their signature goes. |
| `src/signature/` | Apple's signature format: SuperBlob, CodeDirectory, entitlements. |
| `src/sign/` | Signing Mach-O files and disk images. |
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
