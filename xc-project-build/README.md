# xc-project-build

`xc-project-build` builds Xcode projects and workspaces on Linux and \*BSD with [OSXCross](https://github.com/tpoechtrager/osxcross),  
and on a Mac with Xcode.  
It takes the same options as Apple's `xcodebuild` and reads targets, schemes and build settings from the project.

It builds programs, libraries, frameworks, apps, app extensions, XPC services and unit test bundles  
for these platforms:

- macOS
- iOS and iPadOS (device and simulator)
- tvOS (device and simulator)
- watchOS (device and simulator)
- visionOS (device and simulator)

The code can be C, C++, Objective-C, Objective-C++ or assembly, also written by lex and yacc.  
[Swift](docs/swift.md) can be built too, for macOS and iOS, with [Swift packages](docs/swift.md#packages). Metal is **not** supported.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Requirements](#requirements)
- [Building a first project](#building-a-first-project)
- [Building your own project](#building-your-own-project)
- [Building a workspace](#building-a-workspace)
- [Using it as xcodebuild](#using-it-as-xcodebuild)
- [Limits](#limits)
- [Documentation](#documentation)
- [License](#license)

## Requirements

To build a project, `xc-project-build` needs OSXCross with an SDK for each platform that you want to build for.  
On a Mac, Xcode is enough.

With OSXCross, put the directory with its `xcrun` in front of your `PATH`:

```sh
export PATH="/path/to/osxcross/target/bin:$PATH"
xcrun --show-sdk-path
```

The second command prints the macOS SDK that will be used.

For `.l` and `.y` files, you also need `lex` and `yacc`, or `flex` and `bison`, from your system.

Then [build](../README.md#building) `xc-project-build` and [codesign](../codesign/README.md), which signs the products.  
If `codesign` is not in your `PATH`, set `CODESIGN` (extension) to its location:

```sh
export CODESIGN="$PWD/../codesign/codesign"
```

## Building a first project

The directory `tests/projects/` contains small projects to try.  
List the targets and configurations of one, then build it:

```sh
./xc-project-build -project tests/projects/tool/tool.xcodeproj -list
./xc-project-build -project tests/projects/tool/tool.xcodeproj -target tool
```

At the end, it prints `** BUILD SUCCEEDED **`.  
The program is in `tests/projects/tool/build/Release/tool`. It contains `x86_64` and `arm64` code.

## Building your own project

```sh
./xc-project-build -project MyApp.xcodeproj -target MyApp -configuration Release
```

Use `-alltargets` instead of `-target` to build everything.  
The products are in `build/<configuration>/` next to the project.

You can change build settings on the command line. This builds only for `arm64` and does not sign the app:

```sh
./xc-project-build -project MyApp.xcodeproj -target MyApp ARCHS=arm64 CODE_SIGNING_ALLOWED=NO
```

Add `-showBuildSettings` to see all settings and their values instead of building.

The compiler and SDK are often newer than the project. These settings help in some cases:

| Error | Setting |
|---|---|
| Warnings of the compiler stop the build. | `GCC_TREAT_WARNINGS_AS_ERRORS=NO` |
| `libarclite` is missing. | `MACOSX_DEPLOYMENT_TARGET=10.13`, or another newer version |
| `Ad Hoc code signing is not allowed` | `CODE_SIGNING_ALLOWED=NO`, or [a certificate](docs/platforms.md#signing) |

See [iOS and other platforms](docs/platforms.md) to build for a device or simulator, and to sign with a certificate.

## Building a workspace

A workspace contains several projects. A scheme selects the targets to build:

```sh
./xc-project-build -workspace MyApp.xcworkspace -list
./xc-project-build -workspace MyApp.xcworkspace -scheme MyApp -derivedDataPath DerivedData
```

The products are in `DerivedData/Build/Products/`.  
Without `-derivedDataPath`, they are below `~/Library/Developer/Xcode/DerivedData/`, as with Xcode.

You can use `-scheme` with `-project` too.

## Installing and archiving

```sh
./xc-project-build -project MyApp.xcodeproj -alltargets install DSTROOT=/tmp/root
./xc-project-build -project MyApp.xcodeproj -scheme MyApp -archivePath MyApp archive
```

`install` puts the products into `DSTROOT`, and `archive` writes `MyApp.xcarchive`.  
See [Installing and archiving](docs/installing.md).

## Using it as xcodebuild

The build also creates a link with the name `xcodebuild`, and `make install` installs it.  
Scripts that call `xcodebuild` then use `xc-project-build`.

OSXCross has an `xcodebuild` of its own, which only answers questions about the SDK and version.  
`xc-project-build` answers them in the same way. Put the directory of `xc-project-build` in front of that of OSXCross in your `PATH`.

## Limits

- **Languages:** a target with Metal or `mig` (`.defs`) files cannot be built.
- **Resources:** asset catalogs are compiled only with an `actool`, such as [actool](../actool/README.md)  
  in `PATH` or named by `ACTOOL` (extension). Without one, only their app icon works, and no asset  
  symbols are generated.  
  Storyboards and `.xib` files need an installed `ibtool`, see [Interface files](docs/external-tools.md).
- **Tests:** unit test bundles are built, but not run.

These [open source projects](tests/scripts/real-projects.txt) were built for testing.

## Documentation

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What is supported. |
| [docs/swift.md](docs/swift.md) | Building Swift targets. |
| [docs/external-tools.md](docs/external-tools.md) | Compiling storyboards and `.xib` files with an `ibtool`. |
| [docs/platforms.md](docs/platforms.md) | Building for iOS and other platforms, and signing. |
| [docs/signing.md](docs/signing.md) | Certificates and provisioning profiles. |
| [docs/exporting.md](docs/exporting.md) | Signing an archive again for distribution. |
| [docs/installing.md](docs/installing.md) | The actions `installsrc`, `install`, `installhdrs` and `archive`. |
| [docs/xcframeworks.md](docs/xcframeworks.md) | Building with XCFrameworks and creating them. |
| [docs/rebuilding.md](docs/rebuilding.md) | What is built again after a change, and how `clean` works. |
| [docs/options.md](docs/options.md) | All options, environment variables and exit statuses. |
| [docs/development.md](docs/development.md) | Source layout, tests and differences from Apple's `xcodebuild`. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
