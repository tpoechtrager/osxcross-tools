# xc-project-build

`xc-project-build` builds Xcode projects and workspaces on Linux and \*BSD with [OSXCross](https://github.com/tpoechtrager/osxcross).  
It takes the same options as Apple's `xcodebuild` and reads targets, schemes and build settings from the project.

It builds programs, libraries, frameworks, apps, app extensions, XPC services and unit test bundles  
for these platforms:

- macOS
- iOS and iPadOS (device and simulator)
- tvOS (device and simulator)
- watchOS (device and simulator)
- visionOS (device and simulator)

The code can be C, C++, Objective-C, Objective-C++ or assembly, also written by lex and yacc.  
Swift and Metal are **not** supported.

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

You need OSXCross with an SDK for each platform that you want to build for.  
Put the directory with its `xcrun` in front of your `PATH`:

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

- **Languages:** a target with Swift, Metal or `mig` (`.defs`) files cannot be built.  
  The build stops with an error that names the file.
- **Resources:** storyboards, `.xib` files and asset catalogs are copied, but not compiled.  
  Only the app icon of an asset catalog is used.  
  An app cannot use them in this form. The build prints a warning for each of them.
- **Targets:** UI tests, system, driver and kernel extensions, watchOS 2 apps, iMessage apps and App  
  Clips cannot be built. The build stops with an error.
- **Tests:** unit test bundles are built, but not run. They need `XCTest.framework`, which is not  
  in the SDK; give its directory with `FRAMEWORK_SEARCH_PATHS`.
- **Actions:** there is no `test` action and no `-exportArchive`.

See [Known limits](docs/limits.md) for more, and the [list of open source projects](tests/scripts/real-projects.txt)
that were built for testing.

## Documentation

| Guide | Covers |
|---|---|
| [docs/platforms.md](docs/platforms.md) | Building for iOS and other platforms, and signing. |
| [docs/installing.md](docs/installing.md) | The actions `install`, `installhdrs` and `archive`. |
| [docs/xcframeworks.md](docs/xcframeworks.md) | Building with XCFrameworks and creating them. |
| [docs/rebuilding.md](docs/rebuilding.md) | What is built again after a change, and how `clean` works. |
| [docs/options.md](docs/options.md) | All options, environment variables and exit statuses. |
| [docs/limits.md](docs/limits.md) | What does not work, and what to do about it. |
| [docs/development.md](docs/development.md) | Source layout, tests and differences from Apple's `xcodebuild`. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
