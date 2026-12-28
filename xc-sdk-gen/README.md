# xc-sdk-gen

`xc-sdk-gen` extracts SDKs from Xcode and Command Line Tools downloads  
and writes them as tarballs for [OSXCross](https://github.com/tpoechtrager/osxcross).

Every version from Xcode 1 to 27.3 is supported.  
You do not need a Mac. Linux, \*BSD and even Windows work, too.

`xc-sdk-gen` is blazing fast. Extracting all 9 SDKs of `Xcode_27.3.aea` takes [**1.9 seconds**](docs/compression.md#speed)  
on an AMD Ryzen 9 9950X3D with 16 cores.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Extracting an SDK from Xcode](#extracting-an-sdk-from-xcode)
- [Extracting SDKs from the Command Line Tools](#extracting-sdks-from-the-command-line-tools)
- [Using an SDK with OSXCross](#using-an-sdk-with-osxcross)
- [Checking the download](#checking-the-download)
- [Documentation](#documentation)
- [License](#license)

## Extracting an SDK from Xcode

Download Xcode from [xcodereleases.com](https://xcodereleases.com/). Its links lead to Apple, where you need an Apple account.

Then [build](../README.md#building) `xc-sdk-gen` and list the SDKs in the download:

```sh
./xc-sdk-gen --list Xcode_27.3.xip
```

```text
Xcode.app has 9 SDKs:
  MacOSX27.3.sdk             -p macos
  iPhoneOS27.3.sdk           -p ios
  iPhoneSimulator27.3.sdk    -p ios-simulator
  ...
```

Pass the name after `-p` to extract one of them:

```sh
./xc-sdk-gen -p macos -o sdks Xcode_27.3.xip
```

This writes `sdks/MacOSX27.3.sdk.tar.gz`. Without `-p`, all SDKs are extracted.  
Separate several names with commas, for example `-p macos,ios,ios-simulator`.

Do not unpack the download first. `xc-sdk-gen` reads it directly and only needs disk space for the tarballs.

## Extracting SDKs from the Command Line Tools

If you only need a macOS SDK, the Command Line Tools are a much smaller download:

```sh
./xc-sdk-gen -o sdks Command_Line_Tools_for_Xcode_27.3.dmg
```

Many of them contain two macOS SDKs. You get a tarball for each one.  
The Command Line Tools before Xcode 8.2 contain no SDK that can be used.

## Using an SDK with OSXCross

Copy the tarball into the directory `tarballs/` of OSXCross and run its `build.sh`:

```sh
cp sdks/MacOSX27.3.sdk.tar.gz /path/to/osxcross/tarballs/
```

OSXCross needs a macOS SDK, even if you build for another platform.

## Checking the download

`xc-sdk-gen` always compares checksums, so it notices a damaged download.  
With `--verify-signature`, it also checks that the file comes from Apple:

```sh
./xc-sdk-gen --verify-signature -p macos -o sdks Xcode_27.3.xip
```

```text
Apple signature: ok (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
```

See [Checking downloads](docs/checks.md) for older versions of Xcode.

## Documentation

### Using xc-sdk-gen

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What is supported. |
| [docs/supported-inputs.md](docs/supported-inputs.md) | Which downloads work, and what you get from old versions of Xcode. |
| [docs/options.md](docs/options.md) | All options, platform names and exit statuses. |
| [docs/compression.md](docs/compression.md) | Smaller tarballs, memory use, speed and reproducible tarballs. |
| [docs/checks.md](docs/checks.md) | Checksums and signatures. |
| [docs/limits.md](docs/limits.md) | Errors and limits. |

### Building and development

| Guide | Covers |
|---|---|
| [docs/building.md](docs/building.md) | Libraries and Windows. |
| [docs/implementation.md](docs/implementation.md) | How `xc-sdk-gen` works, and its source layout. |
| [docs/testing.md](docs/testing.md) | Tests, fuzzing and comparisons with the scripts of OSXCross. |

## License

`xc-sdk-gen` and [common](../common/) are licensed under GPL-2.0-only with an exception for linking  
with OpenSSL and LibreSSL.  
See [COPYING](COPYING) and the [third-party library licenses](../common/formats/third_party/README.md).
