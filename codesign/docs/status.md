# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

- [Signing](#signing)
- [Checking](#checking)
- [Showing](#showing)
- [Files and bundles](#files-and-bundles)
- [Certificates and keys](#certificates-and-keys)
- [Timestamps](#timestamps)
- [Requirements](#requirements)
- [Distribution](#distribution)
- [Options of Apple's codesign](#options-of-apples-codesign)
- [Hosts](#hosts)

## Signing

| Feature | | Notes |
|---|---|---|
| Ad hoc signature (`-s -`) | ✅ | |
| Signature with a certificate | ✅ | From a [file](identities.md#file-formats) |
| Replacing a signature (`-f`) | ✅ | |
| Removing a signature | ⚠️ | Not from disk images other than encrypted ones, as with Apple's tool. Files in `_CodeSignature/` that do not belong to the signature stay, Apple's tool deletes them. |
| Frameworks and plug-ins of an app (`--deep`) | ✅ | The same options apply to all of them |
| Entitlements | ✅ | As XML and DER |
| Hardened runtime and other flags (`-o`) | ✅ | |
| Hashes (`--digest-algorithm`) | ✅ | The defaults are those of macOS 27; `sha1` alone is refused, as with Apple's tool. For releases before Mac OS X 10.11.4, add `--digest-algorithm=sha1,sha256`. |
| Identifiers (`-i`, `--prefix`) | ✅ | |
| Launch and library constraints | ✅ | |
| Keeping parts of the old signature | ✅ | |
| Detached signature | ⚠️ | Not for two variants of one CPU, such as `arm64` and `arm64e`. Apple's tool writes such a file but cannot verify it. |
| Same result on every run | ✅ | With `SOURCE_DATE_EPOCH` and without a timestamp. Elliptic curve keys need OpenSSL 3.2 or later, or the built-in code. |
| Very large files | ⚠️ | A program, and a script or other file that is signed in its attributes, needs its size in memory or more |
| Large disk images and resources | ✅ | Without loading them; a disk image is signed without a copy of it |

## Checking

| Feature | | Notes |
|---|---|---|
| Programs, all architectures | ✅ | |
| Damaged or unusual signatures | ⚠️ | Some are refused that Apple's tool accepts, see the [comparison](development.md#comparison-with-apples-codesign) |
| Resources of an app, list of changed files | ✅ | |
| Frameworks and plug-ins (`--deep`) | ✅ | |
| Additional checks (`--strict`) | ⚠️ | No check for Finder information on Windows and OpenBSD |
| Several files in one call | ✅ | Stops at the first error without `--continue`, as Apple's tool does |
| Chain of certificates | ✅ | |
| Expired certificates | ✅ | The time of the timestamp counts |
| Revoked certificates | ❌ | |
| Trust settings of a Mac | ❌ | |
| Running processes | ❌ | |

## Showing

| Feature | | Notes |
|---|---|---|
| Identifier, flags, team, certificates, hashes | ✅ | |
| Entitlements as text, XML or DER | ✅ | |
| Requirements | ✅ | |
| Saving the certificates to files | ✅ | |
| Notarization ticket of an app | ⚠️ | `codesign` only shows that there is one; `stapler validate` checks it |
| Frameworks and plug-ins with `-d --deep` | ✅ | One level |

## Files and bundles

| Type | Sign | Check | Notes |
|---|---|---|---|
| Programs and libraries, 32 and 64 bit | ✅ | ✅ | Also `ppc` and `ppc64` |
| Universal binaries | ✅ | ✅ | |
| Apps, plug-ins, XPC services | ✅ | ✅ | |
| Apps for iOS, tvOS, watchOS and visionOS | ✅ | ✅ | Sign frameworks and extensions first, `--deep` does not find them |
| Frameworks | ✅ | ✅ | One version at a time, as with Apple's tool |
| Bundles without a program | ✅ | ✅ | |
| Kernel extensions | ✅ | ✅ | |
| Disk images: UDZO, UDBZ, ULFO, ULMO, UDRO | ✅ | ✅ | |
| Disk images: encrypted | ✅ | ✅ | The signature is in the image, no password needed. Not `.sparsebundle`. See [Encrypted images](file-types.md#encrypted-images). |

| Type | macOS | FreeBSD | Linux | OpenBSD, Windows | Notes |
|---|---|---|---|---|---|
| Scripts | ✅ | ✅ | ⚠️ | ❌ | The signature does not cover the program that runs the script |
| Object files, static libraries | ✅ | ✅ | ⚠️ | ❌ | |
| Disk images: writable and CD masters, not encrypted | ✅ | ✅ | ⚠️ | ❌ | |
| Installer packages (`.pkg`) | ✅ | ✅ | ⚠️ | ❌ | The package itself stays unsigned, use [productsign](../../productsign/README.md) and [pkgutil](../../pkgutil/README.md) instead |

`codesign` stores the signature of these files in [file attributes](file-types.md#scripts-and-static-libraries). Whether signing and checking work depends on the host:

- Linux: macOS does not see a signature that was made on Linux, and ext4 has little room for certificates.
- OpenBSD and Windows: use a [detached signature](detached-signatures.md).

In practice this is hardly a drawback:

- Such a signature is easily lost when the file is copied or downloaded, so it is of little use on a Mac either.  
  It only shows changes as long as the file stays on the same computer.
- Files inside an app do not need it: the signature of the app covers them, also if the app was signed on Linux.

## Certificates and keys

| Feature | | Notes |
|---|---|---|
| PKCS#12 (`.p12`, `.pfx`) | ✅ | Password from a prompt, file or variable |
| PEM and DER | ✅ | Keys with a password: PKCS#8 and the old OpenSSL form, AES or triple DES |
| RSA, P-256 and P-384 keys | ✅ | |
| Other keys | ❌ | Such a key in a directory does not stop the search |
| Selecting by name or fingerprint | ✅ | A full name wins over a part; upper and lower case do not matter |
| Certificates of Apple's issuers | ✅ | Included |
| Keychains of macOS | ❌ | Export the certificate as a `.p12` file |
| Smart cards, tokens, signing services | ❌ | |

## Timestamps

| Feature | | Notes |
|---|---|---|
| Service of Apple | ✅ | By default for *Developer ID Application* |
| Other services | ✅ | With `http://`, or with `https://` (extension); DigiCert and Sectigo work |

## Requirements

| Feature | | Notes |
|---|---|---|
| Setting and checking requirements | ✅ | As text, file or compiled |
| `identifier`, `anchor apple`, `anchor apple generic`, `certificate`, `cdhash`, `info`, `entitlement` | ✅ | |
| `notarized`, `legacy`, `anchor trusted`, `certificate … trusted`, named anchors and named requirements | ❌ | Accepted, never met; `-R` says so |
| Reading them from standard input (`-r-`, `-R-`) | ✅ | |

## Distribution

| Feature | | Notes |
|---|---|---|
| Signature with Developer ID, hardened runtime and timestamp | ✅ | |
| Notarization | ❔ | [notarytool](../../notarytool/README.md) checks if the software meets the requirements, and submits it. Submitting was never tried with Apple's service |
| Attaching the ticket | ⚠️ | [`stapler`](../../stapler/README.md). Fetching the ticket was not tried with Apple's service by `stapler` itself |
| Provisioning profiles | ✅ | `-v --check-profiles` checks them (extension)<br>System extensions are not covered |

## Options of Apple's codesign

All others work as described in [Options](options.md). An option that does not work ends with status 2.

| Option | | Notes |
|---|---|---|
| `--generate-entitlement-der`, `--single-threaded-signing` | ℹ️ | Accepted without an effect. DER entitlements are always written. |
| `--check-notarization` | ❌ | |
| `-h`, `--hosting` | ❌ | |
| `--detached-database` | ❌ | Use a [detached signature](detached-signatures.md) |
| `--signature-slot`, `--use-software-signing-cert` | ❌ | |
| `--input-detached-certificates` and the other options for detached certificates | ❌ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ⚠️ | [Scripts and static libraries](file-types.md#scripts-and-static-libraries) only with a detached signature, no check for Finder information |
| Windows | ⚠️ | As on OpenBSD |
