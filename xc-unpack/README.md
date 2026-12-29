# xc-unpack

`xc-unpack` lists and extracts the contents of Apple archives, installer packages and disk images.  
It opens files such as `Xcode_27.3.xip`, `Example.pkg` and `Example.dmg` on Linux, \*BSD and macOS, without mounting them.

If you only need the SDKs from Xcode, use [xc-sdk-gen](../xc-sdk-gen/README.md).

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Supported files](#supported-files)
- [Listing the contents](#listing-the-contents)
- [Extracting files](#extracting-files)
- [Reading disk images](#reading-disk-images)
- [Checking where a file comes from](#checking-where-a-file-comes-from)
- [Limits](#limits)
- [Documentation](#documentation)
- [License](#license)

## Supported files

- **Xcode downloads:** `.xip`, `.aea` and `.dmg`
- **Installer packages:** `.pkg`
- **Disk images:** `.dmg`, `.sparseimage` and `.sparsebundle` with HFS+ or APFS volumes
- **Other archives:** Apple Archive (`.aar`), XAR, cpio and pbzx
- **Compressed files:** gzip, xz and bzip2

The name of the file does not matter, because `xc-unpack` looks at the contents.

Some disk images need a build with [LZFSE support](docs/disk-images.md#lzfse-compression).

## Listing the contents

[Build](../README.md#building) `xc-unpack`, then list the files in a package:

```sh
./xc-unpack ls Example.pkg
```

```text
Payload/usr/local/bin  dir   755  1000  1000  1798234137  -   -
PackageInfo            file  644  -     -     1798234137  93  -
...
```

The columns are path, type, mode, user, group, time, size and link target.  
They are separated by tabs. [Reading the listing](docs/listing.md) explains them in detail.

`info` shows the format of a file and how it is compressed:

```sh
./xc-unpack info Example.pkg
```

## Extracting files

Extract everything into the directory `output`:

```sh
./xc-unpack x Example.pkg -C output
```

Without `-C`, the files go into the current directory.

To extract only some files or directories, add their paths from the listing:

```sh
./xc-unpack x Xcode_27.3.xip -C output Xcode.app/Contents/version.plist
```

`cat` prints a single file:

```sh
./xc-unpack cat Example.pkg PackageInfo
```

If a file already exists, `x` stops with an error. Use `-f` to replace existing files.  
See [Extracting files](docs/extracting.md) for more.

## Reading disk images

The same commands work with disk images. If an image contains several APFS volumes, `ls` prints their names:

```text
xc-unpack: Example.dmg: several volumes; choose one with --volume: 0 'First', 1 'Second'
```

Choose one by its name or number:

```sh
./xc-unpack ls --volume Second Example.dmg
./xc-unpack x --volume Second Example.dmg -C output
```

A package inside a disk image is a normal file. Extract the image first, then the package.

## Checking where a file comes from

`--verify-signature` checks that Apple signed an `.xip`, `.aea` or `.pkg` file:

```sh
./xc-unpack --verify-signature info Xcode_27.3.xip
```

The output then contains a line that starts like this:

```text
checked: Apple signature (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
```

If the check fails, the exit status is not 0. The option works in the same way with `ls`, `cat` and `x`.  
See [Checks](docs/checks.md) for disk images and expired certificates.

## Limits

- **Windows:** `x` does not work there. The other commands do.
- **Encrypted files:** encrypted volumes and archives cannot be read.
- **File attributes:** owners, extended attributes and resource forks are not extracted.

## Documentation

### Using xc-unpack

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What is supported. |
| [docs/extracting.md](docs/extracting.md) | Choosing files, replacing files, links and errors. |
| [docs/disk-images.md](docs/disk-images.md) | Volumes, LZFSE compression and resource forks. |
| [docs/listing.md](docs/listing.md) | The columns of `ls`, for use in scripts. |
| [docs/checks.md](docs/checks.md) | Checksums and signatures. |
| [docs/formats.md](docs/formats.md) | Which commands work with which formats. |
| [docs/options.md](docs/options.md) | All commands, options and exit statuses. |

### Development

| Guide | Covers |
|---|---|
| [docs/development.md](docs/development.md) | Building, tests, source layout and how files are checked. |
| [docs/extraction-rules.md](docs/extraction-rules.md) | The exact rules of `x`, for packages and hard links as well. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
