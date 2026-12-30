# Apple root and intermediate certificates

This directory contains certificates of Apple that are built into the programs:

- **Roots:** xc-sdk-gen, xc-unpack and other tools check Apple's signatures against them.
- **Intermediates:** codesign and productsign use them to complete the certificate chain of a signing identity.

The files come from <https://www.apple.com/certificateauthority/> and are unchanged.  
[roots.txt](roots.txt) and [intermediates.txt](intermediates.txt) list them with their URLs.

The build does not download anything for them. `make-tables.sh` turns the files into C++ arrays  
in `common/obj/apple-roots/`.

## Updating

`update-certs.sh` compares the files with the ones that Apple publishes:

```sh
./update-certs.sh           # only show the differences
./update-certs.sh --write   # also replace the changed files
```

It shows the subject, the dates and the SHA-256 of a changed certificate.  
It also reports certificates that expire within 90 days, files that cannot be downloaded,  
and new certificates on Apple's page. The script needs `openssl`.

The exit status is 1 for a changed file that was not replaced, a failed download, a new  
certificate, or a page without certificate names. An expiry notice does not change it.  
The [weekly GitHub Actions workflow](../../../../.github/workflows/weekly.yml) runs the script without `--write`.

Before you commit a changed or new root, compare its SHA-256 with a second source, such as the keychain of a Mac:

```sh
security find-certificate -a -Z -c "Apple Root CA" /System/Library/Keychains/SystemRootCertificates.keychain
```

To add a certificate, add a line with its name and URL to one of the lists and run `./update-certs.sh --write`.  
If the tools do not need a new certificate, add its name to `ignored` in the script.

Keep old certificates. Older downloads and signing identities can still need them.

A new intermediate for `.aea` files has to be entered in  
[aea-signature.cpp](../../archive/aea-signature.cpp), because its SHA-256 is fixed there.

## Which roots and why

| File | Needed for | Evidence |
|---|---|---|
| `AppleIncRootCertificate.cer` (Apple Root CA, 2006 to 2035) | XIP and package signatures | The chains of Xcode 12.5.1 and 27.3 XIPs and of the Command Line Tools 10.12, 10.13 and 10.14 packages end at it: signer "Software Update" (extended key usage 1.2.840.113635.100.4.1), issued by "Apple Software Update Certification Authority", issued by this root. |
| `AppleRootCA-G3.cer` (Apple Root CA - G3, 2014 to 2039) | Profile 0 AEA signatures | The Xcode 27.3 AEA signer chains through Apple Platform Signing ECC CA 1 - G1 to this root. The embedded root matches the file from Apple. |

## Which intermediates

The ones that issue the certificates of developers:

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

## Redistribution

Apple offers these certificates for download on its website.  
Apple's Certificate Policy does not explicitly grant redistribution (sections 5.3 and 5.4 of v7.0  
cover confidentiality and ownership).
