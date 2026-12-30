# osxcross-tools

osxcross-tools brings Apple development and packaging tools to Linux, \*BSD and other systems.  
Use it to extract SDKs, build Xcode projects, sign software and create installers without a Mac.  
On Linux, `macho-run` also runs command-line programs built for macOS, iOS and other Apple platforms.

Most tools work on their own.

`xc-project-build` uses the compiler and linker from [OSXCross](https://github.com/tpoechtrager/osxcross).
On macOS, it can also use Xcode's toolchain.

## Contents

- [Tools](#tools)
- [Building](#building)
- [First steps](#first-steps)
- [Development](#development)
- [Built with](#built-with)
- [License](#license)

## Tools

| Tool | What it does |
|---|---|
| [xc-sdk-gen](xc-sdk-gen/README.md) | Extracts SDKs from Xcode and Command Line Tools downloads. |
| [xc-unpack](xc-unpack/README.md) | Lists and extracts Apple archives, installer packages and disk images. |
| [xc-project-build](xc-project-build/README.md) | Builds Xcode projects and workspaces with OSXCross or Xcode. |
| [codesign](codesign/README.md) | Signs programs, apps and disk images, and checks signatures. |
| [pkgbuild](pkgbuild/README.md) | Builds installer packages from a folder. |
| [hdiutil](hdiutil/README.md) | Makes disk images from folders, converts them and checks their checksums. |
| [diskutil](diskutil/README.md) | Makes disk images from folders or other images, and shows their format and size. |
| [productbuild](productbuild/README.md) | Builds installers from packages, apps and folders. |
| [productsign](productsign/README.md) | Signs installer packages. |
| [pkgutil](pkgutil/README.md) | Shows, unpacks and rebuilds installer packages, and checks their signatures. |
| [csreq](csreq/README.md) | Checks and converts code requirements. |
| [actool](actool/README.md) | Compiles asset catalogs into `Assets.car`. |
| [ibtool](ibtool/README.md) | Compiles XIBs and storyboards; so far only the menus of macOS. |
| [plutil](plutil/README.md) | Checks, converts and edits property lists. |
| [PlistBuddy](PlistBuddy/README.md) | Reads and edits entries of property lists. |
| [ditto](ditto/README.md) | Copies files and trees, creates and extracts CPIO and PKZip archives. |
| [notarytool](notarytool/README.md) | Finds what Apple's notary service would refuse, and submits software to it. |
| [stapler](stapler/README.md) | Attaches the ticket of Apple's notary service to apps, disk images and packages. |
| [macho-run](macho-run/README.md) | Runs command-line programs for macOS, iOS and other Apple platforms on Linux. |

`codesign`, `hdiutil`, `diskutil`, `pkgbuild`, `productbuild`, `productsign`, `pkgutil`, `csreq`, `stapler`,  
`actool`, `plutil`, `PlistBuddy` and `ditto` have the options of Apple's tools; `ditto` does not have all of them, and  
`diskutil` only has the `image` commands.  
`xc-project-build` has the same options as `xcodebuild`.

## Building

`macho-run` has its own [build instructions](macho-run/README.md#building). This section is for the other tools.

You need GNU Make and Clang or GCC. On Debian and Ubuntu, install everything with

```sh
sudo apt install build-essential curl liblzma-dev libdeflate-dev libbz2-dev libssl-dev
```

On BSD systems, use `gmake` instead of `make` in the commands below.

Then build and install the tools:

```sh
make
make install PREFIX="$HOME/.local"
```

The programs are now in `~/.local/bin`. Without `PREFIX`, they go into `/usr/local/bin`.  
On macOS, that directory usually comes before `/usr/bin` in `PATH`. The shell then runs these programs  
instead of Apple's `codesign`, `hdiutil`, `pkgutil`, `plutil` and others with the same name.  
`ditto` is the exception: `make install` in the root leaves it out on macOS.

To build a single tool, run the same commands in its directory:

```sh
cd xc-sdk-gen
make
make install PREFIX="$HOME/.local"
```

### Which build is it?

Every tool, `macho-run` too, prints the commit and the date of its build with `--version`:

```text
OSXCross xc-unpack 1a2b3c4d (built 2026-12-26)
https://github.com/tpoechtrager/osxcross-tools/commit/<full hash>
```

`(modified; built ...)` means that the sources had local changes.  
A build from an archive of `git archive`, such as a download from GitHub, knows its commit, too.  
The date is in UTC. Set `SOURCE_DATE_EPOCH=<seconds>` to use a fixed one.

### Libraries

All libraries are optional:

- **`liblzma`, `libdeflate` and `libbz2`:** if one is missing, the build downloads and compiles it.  
  This needs `curl` or `wget`.
- **OpenSSL or LibreSSL:** without them, the tools use their own cryptographic functions.  
  For timestamp services with `https`, `codesign`, `productsign`, `pkgbuild` and `productbuild` then use [Mbed TLS](common/docs/building.md#variables-of-the-tls-library),  
  as do `notarytool` and `stapler` for their connections to Apple.  
  If it is not installed, the build downloads and compiles it.

## First steps

- [Extract an SDK for OSXCross](xc-sdk-gen/README.md#extracting-an-sdk-from-xcode)
- [Build an Xcode project](xc-project-build/README.md)
- [Sign a program or an app](codesign/README.md)
- [Check software before notarization](notarytool/README.md)
- [Build an installer package](pkgbuild/README.md#building-a-package)
- [Make a disk image](hdiutil/README.md#making-an-image)
- [Make a signed installer of a program](productbuild/README.md#from-a-program-to-a-signed-installer)
- [Sign an installer package](productsign/README.md#signing-a-package)
- [Attach a notary ticket](stapler/README.md#stapling-and-validating)
- [Compile and run a small macOS program](macho-run/README.md#compiling-a-first-test)

## Development

Run the tests of all tools except `macho-run`. They need Python 3:

```sh
make check
```

`make -C macho-run check` runs the tests of `macho-run`.

| Guide | Covers |
|---|---|
| [common](common/README.md) | The code that the tools share. |
| [test-framework](test-framework/README.md) | Writing and running tests. |
| [CODING_STYLE.md](CODING_STYLE.md) | Rules for the C++ code. |

## Built with

- **Claude:** Planning and implementation
- **Codex Astra:** Plan and code reviews

## License

Each directory contains its own license file. [LICENSE](LICENSE) has an overview.  
`macho-run` and its runtime have separate [license terms](macho-run/docs/development/licenses.md).

Apple, Xcode and macOS are trademarks of Apple Inc.  
This project is not affiliated with Apple.
