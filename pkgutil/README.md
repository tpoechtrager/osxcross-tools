# pkgutil

`pkgutil` inspects and repacks macOS installer packages (`.pkg`) on Linux, BSD and macOS.  
Commands that access the macOS receipt database exit with status 2.

## Contents

- [Checking a signature](#checking-a-signature)
- [Listing package contents](#listing-package-contents)
- [Expanding and flattening packages](#expanding-and-flattening-packages)
- [Documentation](#documentation)
- [License](#license)

## Checking a signature

```sh
./pkgutil --check-signature Example.pkg
```

The output shows the signature status and certificate chain.  
See the [status descriptions](docs/commands.md) for how the tool decides which certificates to trust.

## Listing package contents

```sh
./pkgutil --payload-files Example.pkg
```

This prints the paths in each payload, one per line.  
Use `--bom` to locate the package's bills of materials.

## Expanding and flattening packages

Use a new directory for each expansion.  
`--expand` leaves the payload packed so you can reassemble the package with `--flatten`.

```sh
./pkgutil --expand Example.pkg expanded
./pkgutil --flatten expanded Repacked.pkg
```

`--flatten` replaces an existing output package.  
Use [productsign](../productsign/README.md) to sign the result.

To inspect the files that the installer would copy, unpack the payload too.

```sh
./pkgutil --expand-full Example.pkg contents
```

## Documentation

| Guide | Covers |
|---|---|
| [docs/commands.md](docs/commands.md) | Signature status, payloads, bills of materials and package layout. |
| [docs/development.md](docs/development.md) | Platforms, fuzz tests and comparison with Apple's pkgutil. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
