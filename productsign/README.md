# productsign

`productsign` signs macOS installer packages (`.pkg`) without a Mac.  
It takes the same options as Apple's `productsign` and runs on Linux, \*BSD and macOS.

## Status

See [What works and what does not](docs/status.md).

## Contents

- [Signing a package](#signing-a-package)
- [Checking the signature](#checking-the-signature)
- [Limits](#limits)
- [Documentation](#documentation)
- [License](#license)

## Signing a package

You need a certificate for installer packages, such as *Developer ID Installer*, with its private key.  
A *Developer ID Application* certificate is only for apps and does not work here.

Export the certificate as a `.p12` file, for example from Keychain Access.  
[Build](../README.md#building) `productsign`, then sign the package:

```sh
./productsign --keychain identity.p12 --sign "Developer ID Installer" Example.pkg Signed.pkg
```

`productsign` asks for the password of the file and writes the signed package to `Signed.pkg`.  
`Example.pkg` stays unchanged. If `Signed.pkg` exists, it is replaced.

The signature gets a timestamp from Apple, which needs a network connection.  
Add `--timestamp=none` to sign without one.

See [Signing options](docs/signing.md) for passwords in automated builds and other certificates.

## Checking the signature

Use [pkgutil](../pkgutil/README.md):

```sh
../pkgutil/pkgutil --check-signature Signed.pkg
```

For a package signed with a certificate from Apple, the output contains

```text
Status: signed by a developer certificate issued by Apple for distribution
```

## Limits

- **Keys:** only RSA keys work.
- **Certificates:** `productsign` does not check whether a certificate is trusted or has been revoked.
- **Notarization:** `productsign` cannot notarize a package.
- **Missing options:** `--signature-size` and `--tool-version` end with an error.

## Documentation

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What works and what does not. |
| [docs/signing.md](docs/signing.md) | Options, certificates, passwords and timestamps. |
| [docs/building.md](docs/building.md) | Building, tests and Windows. |
| [docs/package-format.md](docs/package-format.md) | For developers: the format of a signed package. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
