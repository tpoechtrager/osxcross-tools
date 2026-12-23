# Apple root and intermediate certificates

xc-sdk-gen and xc-unpack check the signatures of AEA, XIP and package archives against Apple root  
certificates that are built into the programs. codesign and productsign complete the chain of a  
signing identity with Apple intermediates and roots that are built in the same way. The repository  
holds no Apple certificate. It holds [manifest.txt](manifest.txt) (the roots) and  
[intermediates.txt](intermediates.txt), one line per certificate with four fields separated by tabs:

| Field | Meaning |
|---|---|
| file name | The name of the file in the download directory, without a path |
| URL | The official Apple HTTPS URL of the DER file |
| SHA-256 | The reviewed SHA-256 of the whole DER file, 64 lowercase hex digits |
| check time | The time in UTC of the last manual comparison with the file that Apple publishes, e.g. `2026-12-21T14:22:38Z` |

The validity of a certificate comes from the certificate itself, never from the check time.

## Build

`fetch-roots.sh`, run by `apple-roots.mk` whenever a tool or the tests build the `formats` or  
the `crypto` library, downloads each file into `download/` (git-ignored) unless it is there,  
checks its SHA-256 against the manifest and writes `apple-roots.inc` and  
`apple-intermediates.inc` in `common/obj/apple-roots/` with the bytes as C++ arrays.  
`formats/archive/apple-roots.cpp` and `crypto/identity/apple-certificates.cpp` include them. The  
script writes each only when its contents change, so a build without a change recompiles nothing. It uses `od` and  
`sed` and the download and checksum tools of [fetch.sh](../README.md#download-and-checksum).

| Variable | Meaning |
|---|---|
| `APPLE_ROOTS_SOURCE=<dir>` | Take the files from this directory instead of downloading them. The SHA-256 is checked as well. |
| `OFFLINE=1` | Never download, and skip the weekly comparison. The files must be in `download/` or in `APPLE_ROOTS_SOURCE`, else the build stops. |

A file whose SHA-256 differs from the manifest stops the build, whether it was downloaded or  
given. The build never changes the manifest.

## Weekly comparison with Apple

When a week (604800 seconds) has passed since the check time of the manifest or the last  
successful comparison, a build downloads each file again from its URL (with time limits) and  
compares it with the pin. A match is recorded in `download/<file name>.checked`; nothing is  
recompiled. Other bytes or a failed download print a warning, the build goes on with the pinned  
certificate and the check stays due. A malformed or future time in the `.checked` file is  
ignored. The build never changes the manifest: update the check time there by hand after a  
review.

| Variable | Meaning |
|---|---|
| `UPDATE_CERTS=1` | Compare now, even if the last check is recent. A difference or a failed download stops the build. Not with `OFFLINE=1`. |

The comparison only covers the URLs in the manifest. It cannot find a new root, does not check  
revocation and does not change programs that were built before.

## Which roots and why

| File | Needed for | Evidence |
|---|---|---|
| `AppleIncRootCertificate.cer` (Apple Root CA, 2006 to 2035) | XIP and package signatures | The chains of Xcode 12.5.1 and 27.3 XIPs and of the Command Line Tools 10.12, 10.13 and 10.14 packages end at it: signer "Software Update" (extended key usage 1.2.840.113635.100.4.1), issued by "Apple Software Update Certification Authority", issued by this root. |
| `AppleRootCA-G3.cer` (Apple Root CA - G3, 2014 to 2039) | Profile 0 AEA signatures | The Xcode 27.3 AEA signer chains through Apple Platform Signing ECC CA 1 - G1 to this root. The embedded root matches the file from Apple. |

## Which intermediates

The ones that issue the certificates of developers and that have not expired:

| File | Issues | Root above it |
|---|---|---|
| `DeveloperIDCA.cer` (until 2027-02-01), `DeveloperIDG2CA.cer` | Developer ID Application and Installer | Apple Root CA |
| `AppleWWDRCAG3.cer`, `G4`, `G5` | Apple Development, Apple Distribution, Mac App Store | Apple Root CA |
| `AppleWWDRCAG2.cer`, `AppleWWDRCAG6.cer` | the same, with ECDSA | Apple Root CA - G3 |

An intermediate of them is only used to build the chain of a signing identity: if the files of the  
keychain have no certificate with the name of the issuer, and if it has the key identifier that the  
certificate below names and has signed it. It is not a trust anchor, and verification does not use  
it. Apple's page also has the "Apple WWDR MP CA 1 - G1" below Apple Root CA - G2; it is not built  
in.

## Rotation

1. Download the new file from <https://www.apple.com/certificateauthority/> and compare its  
   fingerprint with a second source, such as the keychain of a Mac (`security find-certificate  
   -a -Z -c "<name>" /System/Library/Keychains/SystemRootCertificates.keychain`).
2. Check that the signatures that the tools verify actually chain to it.
3. Change the file name, URL, SHA-256 and check time in the manifest and the tests together.
4. Keep an old root as long as archives that users still have are signed under it.

## Redistribution

The programs contain the bytes of these certificates. Apple's Certificate Policy does not grant  
redistribution explicitly (sections 5.3 and 5.4 of v7.0 cover confidentiality and ownership).  
This question is open; see the report of the work that added them.
