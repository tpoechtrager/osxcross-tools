# osxcross-codesign

`osxcross-codesign`, installed as `codesign`, is a portable tool for signing, inspecting and  
verifying software for Apple platforms. Its command-line interface is compatible with Apple's  
`codesign`, with some [limitations](#compatibility-and-limitations).

You can sign Mach-O executables and libraries (including universal binaries), app bundles,  
frameworks, resource bundles and UDIF disk images. Choose **ad hoc signing** to check whether  
a build has changed since you signed it. To identify the signer as well, use a  
**signing identity**, which consists of a certificate and its matching private key.

## Getting started

You need GNU Make and a C++11 compiler (Clang or GCC).

OpenSSL (3.0 or later) and LibreSSL are optional. By default, the build tests the installed  
library and uses it if it passes. If neither library is available or the test fails, `codesign`  
uses its built-in cryptographic functions. You can still sign with a certificate and verify  
signatures without installing either library.

Run `make` (`gmake` on BSD) from the `codesign/` directory of the osxcross-tools repository.  
The build uses shared sources in [common](../common/README.md) and produces `./codesign`.

```sh
make
```

To install the tool in `$HOME/.local/bin/`, run `make install PREFIX="$HOME/.local"`.

Start with a copy of an unsigned Mach-O executable named `program`. Signing modifies it in place.  
The dash after `-s` selects ad hoc signing, so you can try this without a certificate.

```sh
./codesign -s - program
./codesign -dvvv program
./codesign -vv program
```

Look for `Signature=adhoc` in the output of `-dvvv`. The last command should print  
`program: valid on disk`. For scripts, use `-v` to verify silently and check the exit status.  
Zero means verification succeeded.

If the linker already signed the executable, use `-f` to replace the signature. You can also  
remove it.

```sh
./codesign -f -s - program
./codesign --remove-signature program
```

## Signing and verifying apps

Pass the app directory or its main executable to sign, verify or display the entire app, including  
its resources. Signing a helper in the same directory affects only that helper.

`codesign` uses `CFBundleExecutable` in `Info.plist` to identify the main executable. If the key  
is missing or empty, it looks for a file named after the app. For example, it recognizes  
`Example.app/Contents/MacOS/Example` even without an `Info.plist`. For a flat app without  
an `Info.plist`, pass `Example.app` to sign the bundle. Passing `Example.app/Example` signs  
only that file.

For a versioned framework, pass the executable in the version you want to sign, or use  
`--bundle-version` with the framework directory. A symbolic link selects its target.

An app can contain other signed components, such as frameworks and plug-ins. Use `--deep`  
to sign nested components along with the app and to verify their contents recursively.

```sh
./codesign --deep -s - Example.app
./codesign --deep -vv Example.app
```

Without `--deep`, every file in a place for nested code, such as `MacOS/`, `Frameworks/` or the  
root of `Contents/` or of a framework version, must be signed before the bundle. This includes  
scripts and text files, as with Apple's `codesign`. Sign such a file on its own first, or move  
data to `Resources/`. With `--deep`, `codesign` seals a file that is not Mach-O by its hash.  
Apple's `codesign` signs it in extended attributes instead, which many copies lose.

Without `--deep`, verification checks each directly nested component's signature, its  
`Info.plist` and its entry in the app's `CodeResources` file. Add `--deep` to check the  
component's code, resources and any components it contains.

`CodeResources` seals nested code with a requirement. Every architecture of the component must  
satisfy it. A component that was signed again by the same signer still does, so its CDHash may  
differ from the one that `CodeResources` lists.

Use `-vv` to also check the designated requirement, the rule that identifies the signed code.  
Use `-vvv` to see which nested components the verifier checks. It lists them in file order,  
so the order may differ from Apple's concurrent verifier.

Without `CFBundleIdentifier`, the identifier of the app is `CFBundleName` or, without that, is  
derived from the name of the app directory. `-i` sets another one. In the requirements of `-r`,  
`$self.identifier` stands for the identifier of the code that is signed.

A file of entitlements must be an XML property list with each key once. As Apple's `codesign`,  
this tool refuses XML that macOS does not read, such as CDATA sections, numeric character  
references, comments inside of values or lines that end in CR LF.

### If signing fails

`codesign` prepares all signatures for a bundle in memory, including nested code signed with  
`--deep`. If signing or timestamping fails, the original files stay in place. The tool needs  
space for temporary files and write access to the directories containing the files it replaces.

Before anything is written, `codesign` checks a new signature that was made with a certificate in  
the same way as the verification. It does not write a signature that would not be valid, for  
example one with a time-stamp when the certificate of an issuer has expired.

All new files of a bundle are written next to the old ones before the first one is replaced. Each  
replacement is a single step, so no file is missing at any time. If one fails, `codesign` puts the  
originals back. If that fails, the error message names the backup to recover. Ctrl-C, `SIGTERM` and  
`SIGHUP` wait until all files are old or all are new. Each bundle on the command line is handled  
separately.

If the program is killed or the system crashes, directories named `.codesign-*` can stay in the  
bundle, and some files can be new and others old. The next signing names such a directory. Delete it  
and sign again.

A replaced file keeps its mode, ACL and extended attributes, and its owner if `codesign` runs as  
root or as the owner. Otherwise it belongs to the user who signs, without the setuid and setgid  
bits. Other hard links keep the old content.

### Testing a signing command

Use `--dryrun` to try a signing command without changing the app or writing a detached  
signature. The tool still uses your signing identity and requests a timestamp if enabled.  
With `--deep`, the outer bundle still needs valid signatures on disk for its nested code.

```sh
./codesign -fs "Apple Development" --dryrun Example.app
```

### Listing signature files

Use `--file-list` when signing or displaying a signature. It appends absolute paths to a file,  
one per line. Pass `-` to print the list to standard output. For an app, the list includes  
the main executable and the existing `CodeResources` file. Even with `--deep`, it describes  
only the outer signature. A dry run can still write this list.

```sh
./codesign -d --file-list - Example.app
./codesign -fs - --file-list signed-files.txt Example.app
```

### Checking bundle resources

`CodeResources` covers only the contents of `Contents/` or of one framework version. Verification  
therefore refuses other files next to `Contents/`, in the root directory of a framework and in  
`_CodeSignature/`. It accepts what the Finder and Xcode put there, such as `.DS_Store` or the links  
from the root directory of a framework into `Versions/Current/`. All versions of a nested framework  
must have a valid signature. The main executable and `Info.plist` must not be symbolic links.  
A universal Mach-O file must not have data that belongs to none of its architectures.  
`--no-strict` turns these checks off. It also accepts bundles whose signature has only resource  
rules of version 1, which codesign wrote before OS X 10.9 (`resource envelope is obsolete`). They  
do not seal nested code or symbolic links.

Signing refuses such a bundle, too, before it writes anything. `--no-strict` signs it nevertheless,  
except for a main executable that is a symbolic link. Old files in `_CodeSignature/` are removed.  
With `--deep`, `Contents/` and `Versions/Current` of nested code must not lead out of the nested  
bundle, whatever the options, so that no other bundle is signed.

Use `--strict=symlinks` to check where symbolic links point. This rejects broken links, loops  
and links to files that the resource rules leave out, such as `Info.plist`. Relative links must  
resolve inside the bundle's content directory, for example to a file of a nested framework. With  
`--deep`, links of nested code may also resolve into the bundles that contain it. Absolute links  
must resolve to an existing path under `/System/` or `/Library/` on the host.

```sh
./codesign -vv --deep --strict=symlinks Example.app
```

Use `--strict=sideband` to check for Finder information and resource forks. Signing rejects  
these attributes by default. To remove them while signing, use `--strip-disallowed-xattrs` on  
a copy of the app. A resource fork can contain data you want to keep.

```sh
./codesign -vv --strict=sideband Example.app
./codesign -fs - --strip-disallowed-xattrs Example.app
```

On macOS this checks `com.apple.FinderInfo` and `com.apple.ResourceFork`. On Linux and FreeBSD  
it checks the corresponding extended attributes in the user namespace. The check and removal  
have no effect on Windows or OpenBSD. With `--dryrun`, attributes are left intact.

When verifying, `--strict` and `--strict=all` enable both checks. Use `--no-strict` or  
`--strict=none` to disable them and the checks for unsealed contents.

To check only the main code and its bound `Info.plist`, use `--ignore-resources`. This skips  
`CodeResources`, resource files, symbolic links and nested code, even with `--deep`. A successful  
`-vv` check then reports `valid on disk (not all contents verified)`.

## Signing with a certificate

On macOS, `codesign` looks up signing identities in the system's keychains. Here, a keychain  
is a file or directory. If you have an exported PKCS#12 file, select the identity by name.

```sh
./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

Use a case-insensitive substring of the certificate's common name or its full SHA-1 fingerprint  
(40 hexadecimal digits). The search skips expired certificates. If the file contains just one  
identity, you can pass its path directly to `-s` (extension).

```sh
./codesign -s identity.pem Example.app
```

The certificate must be for code signing and valid now. The certificates of all its issuers up to  
the self-signed root are needed, too. Apple's intermediates for Developer ID (G1, G2) and for  
Worldwide Developer Relations (G2 to G6) and the two roots above them are  
[built into the program](../common/formats/third_party/apple-roots/README.md), so an export with  
the identity alone is enough for these (extension). Certificates in your files come first. For  
other issuers, add their certificates; `codesign` names the first one that is missing.

### Make an identity available to build tools

If your build runs `codesign -s "Apple Development"` without `--keychain`, put the identity in  
the default search directory. Make sure the build can find the installed `codesign` in `PATH`.

```sh
keychains="${XDG_CONFIG_HOME:-$HOME/.config}/osxcross/keychains"
mkdir -p "$keychains"
cp identity.p12 "$keychains/"
```

The search combines keys and certificates from all recognized files in the directory. You can  
keep intermediate certificates in separate files.

| Format | File extensions | Contents |
|---|---|---|
| PKCS#12 | `.p12`, `.pfx` | An exported identity |
| PEM | `.pem`, `.key`, `.crt` | Private keys or certificates |
| DER | `.cer`, `.der` | A certificate, such as one downloaded from Apple |

A private key must be an RSA or P-256 key. The `openssl` tool of macOS writes P-256 keys with the  
parameters of the curve instead of its name. `codesign` reads such a key, which macOS cannot import.  
A certificate must name the curve: macOS does not trust one with the parameters, and `codesign`  
finds no identity for it. `openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -pkeyopt  
ec_param_enc:named_curve` makes a key that names it, so that requests made with it do too.

### Passwords for automated builds

If the only matching identity is in a password-protected PKCS#12 file, `codesign` prompts  
for the password at the terminal. For unattended builds, set one of these variables.

| Variable | Effect |
|---|---|
| `OSXCROSS_CODESIGN_PASSWORD_FILE=<path>` (extension) | Read the password from a file, removing one trailing LF or CRLF. |
| `OSXCROSS_CODESIGN_PASSWORD=<password>` (extension) | Read the password from the environment, for example from a CI secret. |

Prefer a secret file readable only by the build account. The same password is tried once per  
locked file. A wrong password stops the build without prompting.

```sh
OSXCROSS_CODESIGN_PASSWORD_FILE=/run/secrets/signing-password \
  ./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

### Timestamps and trust

For a Developer ID Application identity, `codesign` automatically requests a signed timestamp  
from Apple's RFC 3161 service at `http://timestamp.apple.com/ts01`. The service receives a  
SHA-256 hash of the signature. The request times out after 15 seconds; resolving the name of the  
server is left to the system and can take longer.

- `--timestamp` requests a timestamp for other certificate types.
- `--timestamp=<URL>` selects another service. Only plain HTTP is supported.
- `--timestamp=none` disables the request. Ad hoc signatures never include a timestamp.

`SOURCE_DATE_EPOCH=<seconds>` (extension) sets the signing time in seconds since the Unix epoch.  
Signing with a certificate fails if it is not a number or is outside the years 0 to 9999.  
It does not set the time returned by the timestamp service.

Verification checks the cryptographic signature (CMS) and the certificate chain. The chain must  
be valid for code signing and end at a self-signed root in the signature, but the root need not  
be a trusted one. To require a specific root, use a code requirement such as  
`anchor apple generic` (Apple's root, also for developers), `anchor apple` (Apple's own  
software) or `certificate root = H"..."`. A chain that is not valid gives  
`CSSMERR_TP_NOT_TRUSTED` with the reason in parentheses, for example when the root is missing  
from the signature. Expired certificates give `CSSMERR_TP_CERT_EXPIRED` if they were not valid at  
the time of the timestamp. Without a timestamp they are accepted, unless the code was signed with  
`-o expires`.

If the certificate chain ends at Apple's root, the timestamp must come from an authority under  
Apple's root, too. For other chains, neither signing nor verification checks whether macOS trusts  
the root of the timestamp authority. Apple's `codesign -v` can therefore reject a timestamp that  
passes verification here, and the time shown is only as reliable as that authority.

## Scripts and other single files

Files that are not Mach-O, such as scripts, object files and static archives, can be signed on  
their own, too. As on macOS, the signature is stored in extended attributes of the file  
(`com.apple.cs.*`) and the content stays the same.

```sh
./codesign -s - script.sh
./codesign -vv script.sh
./codesign --remove-signature script.sh
```

- On Linux, the names of the attributes start with `user.`. A Mac does not see the signature, even if  
  the attributes are copied with the file.  
- Many programs do not copy extended attributes. Without them, the file is unsigned.  
- ext4 usually has room for about 4 KB of attributes. That is enough for an ad-hoc signature, but not  
  for most signatures with a certificate. `codesign` then reports an error and leaves the file as it is.  
- OpenBSD and Windows have no such attributes.

Use a detached signature in these cases.

Apple's `codesign` also adds a requirement for the interpreter named in the first line of a  
script, taken from the signature of that program. This tool does not.

## Detached signatures

Use `-D` (`--detached`) to save the signature in a separate file. This works even if the input  
is read-only or already has an embedded signature.

```sh
./codesign -s - --detached program.sig program
./codesign -dvvv -D program.sig program
./codesign -vv -D program.sig program
```

Signing leaves `program` unchanged and replaces `program.sig` if it exists. Pass the signature  
file explicitly when inspecting or verifying it. With `-D`, the tool ignores any embedded  
signature. Without `-D`, it does not look for a signature file next to the program.

For a bundle, sign nested components first and save the signature outside the bundle. The  
signature file includes the resource manifest. Even with `--deep`, detached signing leaves  
nested code untouched. Use `--deep` when verifying to check nested code recursively.

A detached Mach-O signature has one entry per CPU type. The tool rejects universal binaries  
that contain two variants of the same CPU type, such as arm64 and arm64e, because the format  
cannot distinguish them.

For empty files, prefer the default identifier. On macOS 26, Apple's `codesign` rejected its  
own detached signature for an empty file signed with `-i probe`. This tool verified the same  
signature successfully.

## Launch and library constraints

A launch constraint restricts when macOS can start an executable. A library constraint restricts  
which libraries a process can load. Define each constraint in an XML or binary property list  
using [Apple's constraint syntax](https://developer.apple.com/documentation/security/defining-launch-environment-and-library-constraints).

To check the signing identifier of a helper's parent process, save this dictionary as  
`parent.plist`. Replace `org.example.App` with the expected identifier. The identifier alone  
does not establish who signed the parent app.

```xml
<dict>
    <key>signing-identifier</key>
    <string>org.example.App</string>
</dict>
```

```sh
./codesign -v --validate-constraint parent.plist
./codesign -s - --enforce-constraint-validity --launch-constraint-parent parent.plist helper
./codesign -dvvv helper
```

Use `--launch-constraint-self` for the executable itself, `--launch-constraint-responsible` for  
the responsible process and `--library-constraint` for libraries. Each option takes a file path.

By default, signing reports validation warnings so you can use facts introduced by newer  
systems. Use `--enforce-constraint-validity` to fail the build on a validation error. Like  
Apple's tool on macOS 26, `--validate-constraint` can report a failed check and still exit  
with status zero. The validator checks the structure and known facts. macOS evaluates the  
rules when it launches a process or loads a library.

When signing again, use `--preserve-metadata=launch-constraints,library-constraints` to keep  
both groups. Supplying any launch constraint replaces the entire launch group. Supplying a  
library constraint replaces only the library constraint.

## Supported formats

### Resource bundles and static frameworks

For a bundle without executable code, `codesign` signs `Info.plist` and stores the signature  
in `_CodeSignature/` alongside `CodeResources`. This also applies when `CFBundleExecutable` names  
a missing file.

For a static framework, the signature covers the archive and leaves its contents unchanged.  
This works with thin and universal archives and other non-Mach-O executables inside bundles.  
`-d` reports `bundle with generic`. You can inspect, verify and remove these signatures just  
as you would for an app.

### Disk images

Sign the finished image. The signature goes between the image data and the UDIF trailer.

```sh
./codesign -s "Developer ID Application" Example.dmg
./codesign -dvvv Example.dmg
./codesign -vv Example.dmg
```

Supported UDIF formats include UDZO, UDBZ, ULFO, ULMO and UDRO. Encrypted images, sparse  
images (`.sparseimage`), CD/DVD masters (`.cdr`) and read-write images (UDRW) are unsupported.

Use `-f` to replace a disk image signature. `--remove-signature` cannot remove it. To apply  
entitlements to a disk image, pass `--force-library-entitlements` with `--entitlements`.

### PowerPC files

`codesign` signs, inspects, verifies and unsigns `ppc` and `ppc64` Mach-O files, thin or in  
universal files together with Intel or ARM slices. Select a slice with `-a ppc` or `-a ppc64`.

Files without a minimum OS version, such as those built for Mac OS X 10.4, get SHA-1 and SHA-256  
hashes, as with Apple's `codesign`. This applies to all architectures.

The signatures match those of Apple's `codesign` on macOS 26, except for one field: Apple's  
`codesign` stores the size of `__TEXT` byte-swapped in the CodeDirectory of PowerPC files, and  
`osxcross-codesign` stores the correct size. Each tool verifies the other's signatures, and the  
Mac OS X releases that run PowerPC code do not read this field.

## Compatibility and limitations

This project is still under development. It reads signing identities from files instead of  
macOS keychains. It cannot notarize software.

The following options from Apple's `codesign` cause `osxcross-codesign` to exit with status 2.

| Feature | Unsupported options |
|---|---|
| System-wide signature database | `--detached-database` |
| Notarization status | `--check-notarization` |
| Hosting paths for running processes | `-h` (`--hosting`) |

For compatibility with existing scripts, `osxcross-codesign` accepts but ignores  
`--generate-entitlement-der` and `--single-threaded-signing`.

A successful verification tells you that the signature matches the content checked. It does  
not tell you whether macOS trusts the signer or will allow the app to run.

Verification rejects some files that Apple's `codesign` on macOS 26 accepts. Signing tools do not  
write them:

- Mach-O files with two `LC_CODE_SIGNATURE` commands, or whose signature precedes the code  
- CodeDirectories with different identifiers, or that do not cover all parts of the signature  
- apps with an architecture that does not seal the resources  
- resource rules or sets of requirements that need too much time or memory  
- bundles that contain themselves through symbolic links  
- certificates and signatures with RSA keys of less than 1024 or more than 8192 bits  
- CMS signatures whose signature algorithm is not RSA PKCS #1 v1.5 or ECDSA with SHA-1 or SHA-2,  
  or does not fit the key  
- time-stamp tokens that do not follow RFC 3161, such as those with an unknown version, a critical  
  extension or data after the content  

With `-a`, Apple's `codesign` ignores data between the slices of a universal file and checks nested  
code only for the architecture of the Mac. This tool checks both completely.

## Build options

The build checks for a working copy of OpenSSL (3.0 or later) or LibreSSL and prints the  
selected crypto backend. If the test fails, the build uses the built-in implementation.  
The test log and cached result are in `common/obj/<target>/probe-<id>/openssl-probe/`.
The crypto code is in [../common/crypto/](../common/crypto/), which the other tools build too; the
variables below work for every tool that uses it.

| Make variable | Effect |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | Probe the library (default), require it without probing, or disable it. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Override the flags from `pkg-config libcrypto` or the fallback `-lcrypto`. |
| `BUILTIN=0` | Omit the built-in backend. |
| `CRYPTO=openssl\|builtin` | Choose the default backend. |

If both backends are available, set `OSXCROSS_TOOLS_CRYPTO=openssl|builtin` (extension)  
to select one at run time. ECDSA signatures can vary between runs with LibreSSL or OpenSSL  
before 3.2 because these libraries use random nonces.

### Windows

With MinGW-w64, the build on Linux gives `codesign.exe`, which runs without other files. It uses  
the builtin crypto backend and the Windows API for files, the console and the network:

```sh
make CXX=x86_64-w64-mingw32-g++
```

Paths may be written as `C:\x\y`, `C:/x/y` or `\\server\share\x`; the output uses `C:/x/y`.  
Symbolic links in a bundle are read without special rights, but the tests of `tests/` do not run on  
Windows.

## Development

Run `make check` to build and run the [test suite](tests/README.md).

### Source layout

| Directory | Contents |
|---|---|
| `../common/` | Shared with the other tools: Apple's signature format (`codesign/`: the indexed blobs, CodeDirectory, entitlements, launch constraints, embedded and detached signatures, requirements), byte order, hexadecimal and base64 text, files, property lists (reading XML and binary, writing XML), hashes and signatures behind one interface, with DER, certificates, PKCS#12, keychain files and CMS (`crypto/`, with the OpenSSL and builtin backends), reading Mach-O files and making room for a signature (`macho/`), regular expressions of POSIX with the behavior of macOS for the rules of CodeResources (`util/regex`), HTTP POST requests to time-stamp authorities (`http/`), the interface to the operating system (`platform/`). See [../common/README.md](../common/README.md). |
| `src/dmg/` | The trailer of disk images (UDIF), where their signature goes, and reading it. |
| `src/policy/` | What codesign chooses and how it spells things: the option and display names of flags and hash types, the CodeDirectory that `-d` shows and the order in which it lists them. |
| `src/sign/` | Signing Mach-O files and disk images, including the executable segment flags that entitlements set. |
| `src/verify/` | Checking signatures. |
| `src/display/` | The output of `codesign -d`. |
| `src/identity/` | Finding identities in keychains (the files and the identities are read by `common/crypto/keychain/`; which files, which identity and the passwords are decided here), signing with them, checking CMS signatures. |
| `src/bundle/` | Bundles: their layout, `_CodeSignature/CodeResources`, contents that it does not seal, and nested code. |
| `src/program/` | The command line. |

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see  
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license). The tests use  
the test framework in [../test-framework/](../test-framework/).
