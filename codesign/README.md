# osxcross-codesign

A `codesign` for Linux and BSD hosts that signs Mach-O files, bundles and disk images for Apple's  
platforms in the format of Apple's `codesign`. It is written for OSXCross in C++11.

Work in progress: Mach-O files, bundles (also without code) and disk images, ad hoc or with a  
certificate.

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

`--timestamp` asks a time-stamp authority (RFC 3161) for a time-stamp of the signature, by default  
Apple's (`http://timestamp.apple.com/ts01`); `--timestamp=<URL>` names another one, and  
`--timestamp=none` turns it off. As with Apple's `codesign`, signatures of Developer ID  
Application certificates get a time-stamp without the option, ad-hoc signatures never, and only  
plain HTTP URLs are accepted. The authority sees only the SHA-256 of the signature. codesign waits  
15 seconds for the answer and fails with Apple's messages, such as "The timestamp service is not  
available.". Unlike Apple's `codesign`, it does not check whether the root of the authority's  
certificate is trusted, neither when it signs nor with `-v`: Apple's `codesign -v` rejects a  
time-stamp of an authority whose root macOS does not trust as "invalid signature".

Verification checks the CMS signature and the certificate chain, but not whether the root is
trusted: requirements decide that (`anchor apple`, `certificate root = H"..."`).

## Verifying

`codesign -v` checks a signature and prints only problems. `-vv` also checks the designated  
requirement and prints "valid on disk", and `-vvv` lists the nested code of a bundle as it is  
checked, in `--prepared:` and `--validated:` lines. Without `--deep`, nested code is checked by its  
signature, its Info.plist and its seal in CodeResources; `--deep` also checks its code, its  
resources and the code nested in it.

Apple's `codesign` checks nested code concurrently: the order of its `--prepared:` and  
`--validated:` lines, and which of several failures it reports, change from run to run. This  
codesign follows the order of the files.

## Bundles without code

Bundles with only an Info.plist and resources, such as resource bundles in `Contents/PlugIns/` of  
macOS apps, are signed as Apple's `codesign` signs them: the Info.plist takes the place of the  
main executable, and the parts of the signature are files in `_CodeSignature/` next to  
`CodeResources` (`CodeDirectory`, `CodeRequirements`, `CodeSignature`, ...). `--deep` signs such  
bundles in an app, and `-d`, `-v` and `--remove-signature` work on them. A bundle whose  
`CFBundleExecutable` names a missing file counts as one without code, as with Apple's `codesign`.

Static frameworks, whose executable is a static archive (thin or fat), are signed the same way, with  
the archive in place of the Info.plist; the archive stays unchanged, and `-d` shows the format  
"bundle with generic". The same applies to any other executable that is not Mach-O. A static  
archive outside a bundle cannot be signed yet; Apple's `codesign` keeps its signature in extended  
attributes.

## Disk images

codesign signs disk images in Apple's UDIF format, which `hdiutil create` writes with the formats  
UDZO, UDBZ, ULFO, ULMO and UDRO, and checks and shows their signatures:

```sh
./codesign -s "Developer ID Application" app.dmg
./codesign -dvvv app.dmg
./codesign -vv app.dmg
```

The signature goes between the data of the image and its trailer, so sign the image when it is  
complete. As with Apple's `codesign`, `-f` replaces a signature, `--remove-signature` fails for  
disk images, and `--entitlements` only applies with `--force-library-entitlements`.

Encrypted images, sparse images (`.sparseimage`), CD/DVD masters (`.cdr`) and read-write images  
(UDRW, which `hdiutil` on macOS 26 writes without a UDIF trailer) are not supported. Apple's  
`codesign` signs encrypted images in a format of their own and the others as plain files, with the  
signature in extended attributes.

## Building

```sh
make
./codesign -s - path/to/program
./codesign -dvvv path/to/program
./codesign -v path/to/program
```

The crypto code sits behind the interface in `src/crypto/crypto.h`. There are two backends: OpenSSL  
(3.0 or later, or LibreSSL) and a builtin implementation. `make` builds both, prints which one  
is the default (`crypto: openssl (OpenSSL 3.5.1)`) and uses OpenSSL only if a test program works:  
it is built from the OpenSSL backend with the installed library, and checks hashes, RSA, ECDSA and  
the ciphers of PKCS#12 files. If that fails for any reason, such as missing headers, a library  
that does not link or does not give the right answers, the build goes on with the builtin backend.  
The result is cached in `obj/openssl-probe/` until the compiler, the flags or the version of  
libcrypto change; the log of the test is there too. The backends give the same signatures, except  
for ECDSA with LibreSSL and OpenSSL before 3.2, which use random nonces. Ad hoc signing of a 200 MB  
executable takes about 20 % longer with the builtin backend.  
`OSXCROSS_CODESIGN_CRYPTO=openssl|builtin` selects the backend at run time.

| Variable | Meaning |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | `auto` (default) tests OpenSSL as described. `1` uses it without the test, so that errors show. `0` builds the builtin backend only. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Flags for OpenSSL. Default: from `pkg-config libcrypto`, else `-lcrypto`. |
| `BUILTIN=0` | Do not build the builtin backend. |
| `CRYPTO=openssl\|builtin` | The default backend. |

### Windows

With MinGW-w64, the build on Linux gives `codesign.exe`, which runs without other files. It uses  
the builtin crypto backend and the Windows API for files, the console and the network:

```sh
make CXX=x86_64-w64-mingw32-g++
```

Paths may be written as `C:\x\y`, `C:/x/y` or `\\server\share\x`; the output uses `C:/x/y`.  
Symbolic links in a bundle are read without special rights, but the tests of `tests/` do not run on  
Windows.

The tests: [tests/README.md](tests/README.md).

## Source layout

| Directory | Contents |
|---|---|
| `../common/` | Shared with xcodebuild: byte order, hexadecimal and base64 text, files, property lists (reading XML and binary, writing XML), the interface to the operating system (`platform/`). See [../common/README.md](../common/README.md). |
| `src/util/` | Regular expressions of POSIX with the behavior of macOS, for the rules of CodeResources. |
| `src/http/` | HTTP POST requests to time-stamp authorities. |
| `src/crypto/` | Hashes and signatures behind one interface; backends in `openssl/` and `builtin/`. |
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

MIT, see [LICENSE](../LICENSE). The tests use the test framework in  
[../test-framework/](../test-framework/), which is GPLv2 or later and is not part of  
codesign itself.
