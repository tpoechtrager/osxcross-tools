# pkgutil

`pkgutil` shows what is in a macOS installer package (`.pkg`), checks its signature and unpacks it.  
It can also build a package again after you changed it.  
`lsbom`, which is built with it, lists the [bill of materials](docs/commands.md#extracting-the-bill-of-materials) of a package.

It takes the same options as Apple's `pkgutil` and runs on Linux, \*BSD and macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Listing the files](#listing-the-files)
- [Unpacking a package](#unpacking-a-package)
- [Changing a package](#changing-a-package)
- [Checking a signature](#checking-a-signature)
- [Limits](#limits)
- [Documentation](#documentation)
- [License](#license)

## Listing the files

[Build](../README.md#building) `pkgutil`, then list the files that a package installs:

```sh
./pkgutil --payload-files Example.pkg
```

```text
.
./usr
./usr/local
./usr/local/bin
./usr/local/bin/example
```

## Unpacking a package

`--expand-full` unpacks everything into a new directory:

```sh
./pkgutil --expand-full Example.pkg contents
```

The installed files are then in `contents/Payload/`, and the install scripts in `contents/Scripts/`.  
A package can consist of several others. Each of them gets its own directory, such as `contents/Example.pkg/Payload/`.

## Changing a package

`--expand` unpacks the scripts, but keeps the installed files in one packed file.  
`--flatten` builds a package from such a directory:

```sh
./pkgutil --expand Example.pkg expanded
# Change a file, such as expanded/Scripts/postinstall.
./pkgutil --flatten expanded Changed.pkg
```

If `Changed.pkg` exists, it is replaced. The new package has no signature.  
Use [productsign](../productsign/README.md) to sign it.

`--flatten` refuses a directory from `--expand-full`, because `Payload` has to be a packed file there.  
`--flatten-full` packs such a directory, so that you can change the installed files:

```sh
./pkgutil --expand-full Example.pkg contents
# Change a file below contents/Payload/.
./pkgutil --flatten-full contents Changed.pkg
```

## Checking a signature

```sh
./pkgutil --check-signature Example.pkg
```

The second line of the output is the result, for example

```text
Status: signed Apple Software
```

The certificates follow below. The exit status is 0 if the signature is valid and trusted, and 1 if not.  
See [Signatures](docs/signatures.md) for the other results.

## Limits

- **Installed packages:** options such as `--pkgs`, `--files` and `--forget` need a database that only exists on a Mac.  
  They end with status 2, also on macOS.
- **Certificates:** `pkgutil` does not check whether a certificate has been revoked.

## Documentation

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What is supported. |
| [docs/commands.md](docs/commands.md) | All commands with their limits. |
| [docs/signatures.md](docs/signatures.md) | What the results of `--check-signature` mean, and your own certificates. |
| [docs/development.md](docs/development.md) | Building, tests and a detailed comparison with Apple's tool. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
