# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

**No message** means that the command ends without saying that it left something out.

## Packages

| Feature | | Notes |
|---|---|---|
| Product archives | ✅ | |
| Component packages | ✅ | |
| Already signed packages | ✅ | The signature is replaced |
| Stapled notarization ticket | ℹ️ | Dropped with a warning. It belongs to the old signature. |
| Other XAR archives | ⚠️ | Signed like a package, **no message** |
| Damaged files in the package | ✅ | Refused |
| Old packages that are directories | ❌ | Refused |

## Certificates and keys

| Feature | | Notes |
|---|---|---|
| *Developer ID Installer* and the Mac App Store installer | ✅ | Other kinds are never selected |
| PKCS#12 (`.p12`, `.pfx`) | ✅ | Password from a prompt, file or variable |
| PEM and DER [files](../../codesign/docs/identities.md#file-formats) | ✅ | Keys may have a password |
| RSA keys | ✅ | |
| Other keys | ❌ | |
| Selecting by name, SHA-1 or file | ✅ | A full name wins over a part, an ambiguous name is an error |
| Certificates of Apple's issuers | ✅ | Included |
| Other issuers | ✅ | From the same file or directory, a missing one is an error |
| Expired signing certificate | ✅ | Refused |
| Trust and revocation of the certificate | ❌ | Not checked, **no message** |
| Keychains of macOS | ❌ | Export the certificate as a `.p12` file |
| Smart cards, tokens, signing services | ❌ | |

## Signature and timestamp

| Feature | | Notes |
|---|---|---|
| RSA and CMS signature with SHA-1 digest, as Apple's tool writes it | ✅ | No option for another digest |
| Timestamp of Apple | ✅ | By default for every certificate. Apple's man page names only *Developer ID*. |
| Without timestamp (`--timestamp=none`) | ✅ | |
| Other timestamp services (`--timestamp=<url>`) | ✅ | Extension, with `http://` or `https://`; DigiCert and Sectigo work |
| Access through a proxy | ⚠️ | Only for `https`, with `https_proxy` (extension). `http_proxy` is ignored, **no message** |
| Same result on every run | ✅ | With `SOURCE_DATE_EPOCH` (extension) and without a timestamp |

## Related steps

| Step | | Notes |
|---|---|---|
| [Checking the signature](../README.md#checking-the-signature) | ✅ | With `pkgutil`. `productsign` does not check the finished package. |
| Building a package | ✅ | With [pkgbuild](../../pkgbuild/README.md) and [productbuild](../../productbuild/README.md), which can sign too |
| Notarization | ❔ | [notarytool](../../notarytool/docs/submitting.md) submits packages, but was never tried with Apple's service |

## Options of Apple's productsign

| Option | | Notes |
|---|---|---|
| `--sign` | ✅ | |
| `--keychain` | ✅ | A file or directory, can be repeated |
| `--timestamp`, `--timestamp=none` | ✅ | `--timestamp=<url>` is an extension |
| `--cert` | ✅ | Whole common name, can be repeated |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | Measured: 14 tests passed, 1 skipped |
| Windows | ✅ | |
