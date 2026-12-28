# pkgbuild

`pkgbuild` builds macOS installer packages (`.pkg`) without a Mac.  
It takes the options of Apple's `pkgbuild` and runs on Linux, \*BSD and macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Building a package](#building-a-package)
- [Applications and other bundles](#applications-and-other-bundles)
- [Scripts](#scripts)
- [Compression and minimum system version](#compression-and-minimum-system-version)
- [Updates](#updates)
- [Signing](#signing)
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
`--quiet` leaves out the messages about the progress. Errors and warnings are still printed.

`.DS_Store`, `.git`, `.hg`, `.svn` and `CVS` are left out.  
`--filter <regex>` replaces this list. The expression is matched against `./path`.

Extended attributes are stored as macOS stores them, in `._` entries.  
On Linux these are the attributes of the `user.` namespace.

## Applications and other bundles

A bundle is a folder with an `Info.plist` that names an identifier, such as an application.  
`--component` packs one bundle, to be installed in the folder that holds it.  
Identifier and version of the package come from the bundle:

```sh
./pkgbuild --component build/Tool.app Tool.pkg
./pkgbuild --component build/Tool.app --install-location /Applications Tool.pkg
```

With several `--component` options, `--identifier` is required.

`--root` packs a folder and lists the bundles in it. To change what the installer does with them,  
write their component property list, edit it and pass it back:

```sh
./pkgbuild --analyze --root root components.plist
./pkgbuild --root root --component-plist components.plist --identifier org.example.tool Tool.pkg
```

The keys are those of Apple's `pkgbuild`. A key that is missing means off.

## Scripts

`--scripts <directory>` packs the whole directory into the package.  
The installer runs `preinstall` before and `postinstall` after the installation.

`--nopayload` builds a package without files, only with scripts.

## Compression and minimum system version

The payload is compressed with gzip. For macOS 10.10 and later, pbzx is smaller:

```sh
./pkgbuild --root root --identifier org.example.tool \
  --min-os-version 12.0 --compression latest Tool.pkg
```

`--min-os-version` alone records the oldest system that may install the package.

A file of 8 GiB or more needs `--large-payload`, which in turn needs `--min-os-version 12.0` or  
later:

```sh
./pkgbuild --root root --identifier org.example.tool \
  --large-payload --min-os-version 12.0 Tool.pkg
```

## Updates

`--prior <package>` takes identifier and install location from an earlier package and counts its  
version up by one. Options that are given win.

## Signing

`--sign` signs the package with a "Developer ID Installer" identity, as  
[productsign](../productsign/README.md) does, which describes how to get the identity and where  
`--keychain` looks for it:

```sh
./pkgbuild --root root --identifier org.example.tool \
  --sign "Developer ID Installer" --keychain identity.p12 Tool.pkg
```

The password of the file is asked for, or comes from `OSXCROSS_TOOLS_PKGBUILD_PASSWORD` or  
`OSXCROSS_TOOLS_PKGBUILD_PASSWORD_FILE` (extension).  
The signature gets a time stamp from Apple unless `--timestamp=none` is given.  
`--timestamp=<url>` or `OSXCROSS_TOOLS_PKGBUILD_TIMESTAMP_URL` names another server (extension).  
The URL starts with `http://` or `https://`. For `https`, the same rules apply  
[as for codesign](../codesign/docs/identities.md#timestamps).

A downloaded installer that is not signed with a Developer ID certificate and notarized is  
blocked by macOS at first.

## Reproducible packages

With `SOURCE_DATE_EPOCH` set (extension), the same files give the same package:  
the package has that time, and later modification times of your files are cut to it.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
