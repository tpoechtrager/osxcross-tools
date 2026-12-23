# productsign

`productsign` signs macOS installer packages (`.pkg`) without a Mac.  
It reads the installer certificate and private key from a file.

## Contents

- [Signing a package](#signing-a-package)
- [Checking the signature](#checking-the-signature)
- [Limitations](#limitations)
- [Documentation](#documentation)
- [License](#license)

## Signing a package

Use an installer identity such as *Developer ID Installer*.  
A *Developer ID Application* certificate cannot sign installer packages.

```sh
./productsign --keychain identity.p12 --sign "Developer ID Installer" Example.pkg Signed.pkg
```

Choose a different path for the signed package.  
An existing output file will be replaced.

By default, `productsign` contacts Apple's timestamp service.  
To sign offline, add `--timestamp=none`.  
For unattended builds, see [password files](docs/signing.md#passwords-and-timestamps).

## Checking the signature

Use [pkgutil](../pkgutil/README.md) to inspect the signature and certificate chain.

```sh
pkgutil --check-signature Signed.pkg
```

## Limitations

Only RSA keys are supported.  
Signing does not check certificate trust or revocation.  
The `--cert` option is unsupported.

## Documentation

| Guide | Covers |
|---|---|
| [docs/signing.md](docs/signing.md) | Identity selection, password files, timestamps and exit status. |
| [docs/package-format.md](docs/package-format.md) | Archive layout, signatures and output file handling. |
| [docs/building.md](docs/building.md) | Compiler requirements, tests and MinGW support. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
