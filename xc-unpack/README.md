# xc-unpack

`xc-unpack` lists and extracts files from Apple archives and disk images.  
To extract just the SDKs from Xcode, use [xc-sdk-gen](../xc-sdk-gen/README.md).

## Contents

- [Supported formats](#supported-formats)
- [Inspecting an archive](#inspecting-an-archive)
- [Extracting files](#extracting-files)
- [Checking signatures](#checking-signatures)
- [Documentation](#documentation)
- [License](#license)

## Supported formats

- Xcode downloads (`.xip`, `.aea`) and installer packages (`.pkg`)
- Disk images (`.dmg`, `.dmg.bin`) with HFS+ or APFS volumes
- Standalone APFS containers, including macOS and iOS cryptexes
- XAR, pbzx, Apple Archive, cpio, gzip, xz and bzip2

To read disk images that use [LZFSE compression](docs/formats.md#lzfse-lzvn-and-lzbitmap), build with `make LZFSE=1`.

## Inspecting an archive

See [Building](../README.md#building) for build and install commands.

Use `info` to identify the format and `ls` to list the entries.

```sh
./xc-unpack info Example.pkg
./xc-unpack ls Example.pkg
```

For example, list the readable volume in `Runtime.dmg` or extract APFS volume 0 from `os.dmg`.

```sh
./xc-unpack ls Runtime.dmg
./xc-unpack x os.dmg --volume 0 -C out
```

See [APFS volumes](docs/formats.md#apfs) for volume selection and format limits.

## Extracting files

Copy a path from the listing to print one file or extract it into a directory.

```sh
./xc-unpack cat Example.pkg PackageInfo
./xc-unpack x Example.pkg -C output PackageInfo
```

Omit the path to extract everything.  
Without `-C`, files go into the current directory.  
Existing files and symbolic links cause an error unless you pass `-f` to replace them.

```sh
./xc-unpack x Xcode.xip -C Xcode
```

## Checking signatures

```sh
./xc-unpack --verify-signature info Xcode.xip
```

For `.xip`, `.aea` and `.pkg`, this requires an Apple signature.  
For disk images it requires a match against a [known Xcode download](docs/checks.md#signatures).  
See [checks](docs/checks.md#checks) for the data each command checks by default.

## Documentation

| Guide | Covers |
|---|---|
| [docs/command-line.md](docs/command-line.md) | Commands, options and exit codes. |
| [docs/formats.md](docs/formats.md) | Archive layers, disk images, listing columns and extraction rules. |
| [docs/checks.md](docs/checks.md) | Checksums, signatures and known Xcode downloads. |
| [docs/development.md](docs/development.md) | Build options, tests, fuzzing and source layout. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
