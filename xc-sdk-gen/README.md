# xc-sdk-gen

`xc-sdk-gen` extracts SDKs from Xcode and Command Line Tools downloads.  
It runs on Linux, \*BSD, macOS and Windows.

All Xcode versions 1.x through 27.x and later are supported.

## Contents

- [Supported inputs](#supported-inputs)
- [Extracting SDKs from Xcode](#extracting-sdks-from-xcode)
- [Extracting SDKs from the Command Line Tools](#extracting-sdks-from-the-command-line-tools)
- [Using an SDK with OSXCross](#using-an-sdk-with-osxcross)
- [Documentation](#documentation)
- [License](#license)

## Supported inputs

| Download | Formats | SDKs |
|---|---|---|
| Xcode | `.xip`, `.aea`, `.dmg`, `.dmg.bin` | All platforms included in the release |
| Command Line Tools | `.dmg` | macOS only |

On hosts other than Windows, you can also point the tool at an installed `Xcode.app` or a
Command Line Tools directory.

## Extracting SDKs from Xcode

List the SDKs in your download, then use the platform name from the listing to select one.

```sh
./xc-sdk-gen --list Xcode_27.3.xip
./xc-sdk-gen -p macos -o sdks Xcode_27.3.xip
```

This creates `sdks/MacOSX27.3.sdk.tar.gz`.  
Use `-p ios` for the iPhoneOS SDK or omit `-p` to extract every SDK.  
The tool checks payload integrity by default.  
See the
[signature checks](docs/supported-inputs.md#signature-check) for what `--verify-signature` checks for each format.

## Extracting SDKs from the Command Line Tools

Omit `-p` to extract all macOS SDKs in the image.  
The only supported platform is `macos`.

```sh
./xc-sdk-gen --list Command_Line_Tools.dmg
./xc-sdk-gen -o sdks Command_Line_Tools.dmg
```

Some images contain two macOS SDKs.  
You get a separate tarball for each version.

## Using an SDK with OSXCross

Copy the compressed archive into `tarballs/` in your [OSXCross](https://github.com/tpoechtrager/osxcross)
checkout.  
Its `build.sh` script unpacks the SDK for you.

## Documentation

### Building and using xc-sdk-gen

| Guide | Covers |
|---|---|
| [docs/building.md](docs/building.md) | Dependencies, offline builds and Windows builds. |
| [docs/command-line.md](docs/command-line.md) | Platform names, options and input directories. |
| [docs/supported-inputs.md](docs/supported-inputs.md) | Xcode releases, disk images and signature checks. |
| [docs/compression.md](docs/compression.md) | Compression levels, memory use and reproducible archives. |
| [docs/limits.md](docs/limits.md) | Paths, existing files, resource limits and diagnostics. |

### Development

| Guide | Covers |
|---|---|
| [docs/implementation.md](docs/implementation.md) | SDK names, hard links and parallel compression. |
| [docs/testing.md](docs/testing.md) | Tests, fuzzing and comparisons with the OSXCross scripts. |

## License

`xc-sdk-gen` and [common](../common/) are licensed under GPL-2.0-only with an exception for linking
with OpenSSL and LibreSSL.  
See [COPYING](COPYING) and the [third-party library licenses](../common/formats/third_party/README.md).
