# pkgbuild

`pkgbuild` builds macOS installer packages (`.pkg`) without a Mac.  
It takes the options of Apple's `pkgbuild` and runs on Linux, \*BSD and macOS.

## Status

See [What works and what does not](docs/status.md).

## Contents

- [Building a package](#building-a-package)
- [Scripts](#scripts)
- [Reproducible packages](#reproducible-packages)
- [License](#license)

## Building a package

Put the files into a folder as they will be installed, for example `root/usr/local/bin/tool`.  
[Build](../README.md#building) `pkgbuild`, then pack the folder:

```sh
./pkgbuild --root root --identifier org.example.tool --version 1.0 Tool.pkg
```

The installer puts the contents of `root` into `/`.  
Use `--install-location <path>` for another place.

The files of the package belong to `root:wheel`.  
`--ownership preserve` keeps the owners and groups of your files.

`.DS_Store`, `.git`, `.hg`, `.svn` and `CVS` are left out.  
`--filter <regex>` replaces this list. The expression is matched against `./path`.

Extended attributes are stored as macOS stores them, in `._` entries.  
On Linux these are the attributes of the `user.` namespace.

## Scripts

`--scripts <directory>` packs the whole directory into the package.  
The installer runs `preinstall` before and `postinstall` after the installation.

`--nopayload` builds a package without files, only with scripts.

## Reproducible packages

With `SOURCE_DATE_EPOCH` set (extension), the same files give the same package:  
the package has that time, and later modification times of your files are cut to it.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
