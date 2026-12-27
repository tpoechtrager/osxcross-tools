# Signing options

- [Options](#options)
- [Certificates](#certificates)
- [Passwords in automated builds](#passwords-in-automated-builds)
- [Timestamps](#timestamps)
- [Reproducible packages](#reproducible-packages)

```text
productsign [options] --sign <identity> <input> <output>
```

## Options

| Option | Effect |
|---|---|
| `--sign <identity>` | Sign with this certificate: a part of its name (a whole name wins over a part), its SHA-1 fingerprint, or a file that contains only this certificate and its key. |
| `--keychain <path>` | Look for the certificate in this file or directory. You can repeat this option.<br>The default is `~/.config/osxcross/keychains`. |
| `--cert <name>` | Put the certificate with this common name into the signature, too. You can repeat this option. |
| `--timestamp` | Request a timestamp from Apple. This is the default. |
| `--timestamp=<url>` | Use another [timestamp service](#timestamps) (extension). |
| `--timestamp=none` | Do not request a timestamp. |
| `--version` | Print the commit and the build date (extension). |

The exit status is 0 on success and 1 after an error.

## Certificates

`productsign` reads the same [file formats](../../codesign/docs/identities.md#file-formats) as `codesign`: PKCS#12, PEM and DER.  
It only uses certificates for installer packages.  
For example, `--sign "Developer ID"` never selects a *Developer ID Application* certificate.

The signed package also contains the certificates of the issuer.  
For certificates from Apple, `productsign` already has them.  
For other issuers, put them into the same directory or file. If one is missing, the error names it.

`--cert` adds further certificates, such as a second issuer that an older system needs.  
`productsign` looks for them in the same files, then among Apple's certificates that it has.

## Passwords in automated builds

Set one of these variables, so that `productsign` does not ask for the password of a `.p12` file  
or of an [encrypted PEM key](../../codesign/docs/identities.md#file-formats):

| Variable | Effect |
|---|---|
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE=<path>` (extension) | Read the password from this file. |
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD=<password>` (extension) | Use this password. |

```sh
export OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE=/run/secrets/signing-password
./productsign --keychain identity.p12 --sign "Developer ID Installer" Example.pkg Signed.pkg
```

## Timestamps

A timestamp proves when the package was signed, so the signature stays valid after the certificate expires.  
Notarization requires one.

Apple's service is asked by default, with the SHA-256 of the signature.  
Other services do not get Apple's policy in the request, which DigiCert and Sectigo refuse.

To use another service, pass `--timestamp=<url>` or set `OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL=<url>` (extensions).  
The URL starts with `http://` or `https://`. For `https`, the same rules apply  
[as for codesign](../../codesign/docs/identities.md#timestamps).

Use a service that macOS trusts. Apple's `pkgutil` reports a package with a timestamp of another one  
as `invalid signature`.

## Reproducible packages

A signature contains the time of signing. Set `SOURCE_DATE_EPOCH` (extension) to use a fixed time.  
Leave out the timestamp, because it is different every time:

```sh
SOURCE_DATE_EPOCH=1700000000 ./productsign --timestamp=none \
  --keychain identity.p12 --sign "Developer ID Installer" Example.pkg Signed.pkg
```

The number is the time in seconds since 1970.
