# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

**No message** means that the command ends without saying that it left something out.

## Packages

| Feature | | Notes |
|---|---|---|
| Product archives | ✅ | |
| Component packages | ✅ | |
| Already signed packages | ✅ | the signature is replaced |
| Stapled notarization ticket | ⚠️ | dropped with a warning. It belongs to the old signature. |
| Other XAR archives | ⚠️ | signed like a package, **no message** |
| Damaged files in the package | ✅ | refused |
| Old packages that are directories | ❌ | refused |

## Certificates and keys

| Feature | | Notes |
|---|---|---|
| *Developer ID Installer* and the Mac App Store installer | ✅ | other kinds are never selected |
| PKCS#12 (`.p12`, `.pfx`) | ✅ | password from a prompt, file or variable |
| PEM and DER [files](../../codesign/docs/identities.md#file-formats) | ✅ | keys may have a password |
| RSA keys | ✅ | |
| Other keys | ❌ | |
| Selecting by name, SHA-1 or file | ✅ | a full name wins over a part, an ambiguous name is an error |
| Certificates of Apple's issuers | ✅ | included |
| Other issuers | ✅ | from the same file or directory, a missing one is an error |
| Expired signing certificate | ✅ | refused |
| Trust and revocation of the certificate | ❌ | not checked, **no message** |
| Keychains of macOS | ❌ | export the certificate as a `.p12` file |
| Smart cards, tokens, signing services | ❌ | |

## Signature and timestamp

| Feature | | Notes |
|---|---|---|
| RSA and CMS signature with SHA-1 digest, as Apple's tool writes it | ✅ | no option for another digest |
| Timestamp of Apple | ✅ | by default for every certificate. Apple's man page names only *Developer ID*. |
| Without timestamp (`--timestamp=none`) | ✅ | |
| Other timestamp services (`--timestamp=<url>`) | ✅ | extension, with `http://` or `https://`; DigiCert and Sectigo work |
| Access through a proxy | ⚠️ | only for `https`, with `https_proxy` (extension). `http_proxy` is ignored, **no message** |
| Same result on every run | ✅ | with `SOURCE_DATE_EPOCH` (extension) and without a timestamp |

## Related steps

| Step | | Notes |
|---|---|---|
| [Checking the signature](../README.md#checking-the-signature) | ✅ | with `pkgutil`. `productsign` does not check the finished package. |
| Building a package | ✅ | with [pkgbuild](../../pkgbuild/README.md) and [productbuild](../../productbuild/README.md), which can sign too |
| Notarization | ❔ | [notarytool](../../notarytool/docs/submitting.md) submits packages, but was never tried with Apple's service |

## Options of Apple's productsign

| Option | | Notes |
|---|---|---|
| `--sign` | ✅ | |
| `--keychain` | ✅ | a file or directory, can be repeated |
| `--timestamp`, `--timestamp=none` | ✅ | `--timestamp=<url>` is an extension |
| `--cert` | ✅ | whole common name, can be repeated |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | measured at e2b4815b: 14 tests passed, 1 skipped |
| Windows | ✅ | |
