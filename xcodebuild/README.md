# osxcross-xcodebuild

`osxcross-xcodebuild`, installed as `xcodebuild`, builds Xcode projects and workspaces on Linux  
and BSD with OSXCross. It supports a [subset of Apple's command-line interface](#compatibility-and-limitations)  
and uses the targets, schemes and build settings already in your project.

You can build tools, libraries, frameworks, bundles and apps written in C, C++, Objective-C,  
Objective-C++ and assembly. Supported platforms include macOS, iOS, tvOS, watchOS, visionOS  
and their simulators. See [open source projects that build with this tool](tests/scripts/real-projects.txt).

## Getting started

You need GNU Make and a C++11 compiler (Clang or GCC). Run these commands from the `xcodebuild/`  
directory of the osxcross-tools repository. On BSD, use `gmake` in place of `make`.

### Inspect a project

Build `xcodebuild` and list the targets, configurations and schemes in the sample project.  
This works without OSXCross or an Apple SDK.

```sh
make
project=tests/projects/tool/tool.xcodeproj
./xcodebuild -project "$project" -list
```

You should see a target named `tool` and two configurations, `Debug` and `Release`.  
To install `xcodebuild` in `$HOME/.local/bin/`, run `make install PREFIX="$HOME/.local"`.

### Build the sample tool

For a macOS build, you need OSXCross with a macOS SDK. Put its `xcrun` and the Clang it uses  
on your `PATH`. Replace the example path with your installation and check which SDK `xcrun` finds.

```sh
export PATH="/path/to/osxcross/target/bin:$PATH"
xcrun --show-sdk-path
```

By default, macOS builds use ad hoc signing, which needs no certificate. If `codesign` is  
already on your `PATH`, skip this step. Otherwise, build [codesign](../codesign/README.md)  
and set the `CODESIGN` environment variable (extension).

```sh
make -C ../codesign
export CODESIGN="$PWD/../codesign/codesign"
```

Build the `tool` target in the `Release` configuration and inspect the resulting executable.

```sh
./xcodebuild -project "$project" -target tool -configuration Release
file tests/projects/tool/build/Release/tool
```

Look for `** BUILD SUCCEEDED **` at the end of the log. The `file` command should identify  
a Mach-O executable. To skip signing, append `CODE_SIGNING_ALLOWED=NO` to the build command.

## Building your own project

Use `-target` to build one target or `-alltargets` to build the entire project.  
To see the resolved settings, including values from `.xcconfig` files, add `-showBuildSettings`  
to your build command. Both `-list` and `-showBuildSettings` accept `-json` for use in scripts.

```sh
./xcodebuild -project MyApp.xcodeproj -list
./xcodebuild -project MyApp.xcodeproj -target MyApp -configuration Release -showBuildSettings
./xcodebuild -project MyApp.xcodeproj -target MyApp -configuration Release
```

Target builds put products in `build/` next to the project by default. Check `TARGET_BUILD_DIR`  
and `FULL_PRODUCT_NAME` in the build settings to find the exact path.

### Workspaces and schemes

A scheme selects the targets to build and can span several projects in a workspace.  
Use `-list` to find the scheme name. You can also use `-scheme` with `-project`.

```sh
./xcodebuild -workspace MyApp.xcworkspace -list
./xcodebuild -workspace MyApp.xcworkspace -scheme MyApp -derivedDataPath ./DerivedData
```

This puts products in `./DerivedData/Build/Products/`. Without `-derivedDataPath`, scheme builds  
use `~/Library/Developer/Xcode/DerivedData/<name>-<hash>/`.

### Devices and simulators

Use `-destination` to select a platform. OSXCross needs the matching SDK for each destination.  
These commands build the sample iOS app for the simulator and for a device.

```sh
app=tests/projects/ios-app/ios-app.xcodeproj
./xcodebuild -project "$app" -scheme ios-app -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=YES
./xcodebuild -project "$app" -scheme ios-app -destination 'generic/platform=iOS' CODE_SIGNING_ALLOWED=NO
```

The sample project disables signing. The first command enables ad hoc signing for the simulator.  
The second builds an unsigned device app. To sign a device build, you need a development team  
(`DEVELOPMENT_TEAM`) and a signing identity.

### Build options

| Option or setting | Effect |
|---|---|
| `-sdk <name or path>` | Select an SDK by name or specify a path to one that `xcrun` cannot find. |
| `-destination <specifier>` | Choose `generic/platform=<platform>` or `platform=<platform>[,arch=<arch>]`. |
| `-xcconfig <file>` | Load additional build settings from a file. |
| `<SETTING>=<value>` | Override a build setting for all targets. |
| `-jobs <num>` | Limit parallel commands. The default is the number of processors. |
| `-dry-run` (extension) | Print the build steps without running them. |
| `COLOR_DIAGNOSTICS=YES` | Enable colored compiler diagnostics. On terminals, color is automatic unless `NO_COLOR` is set (extension). |

### Rebuilding and cleaning

`build` is the default action. Run the same command again to rebuild only what changed.  
A step runs again if its command changes, an output is missing or an input changes, including  
headers listed in compiler dependency files. A target is signed again if any of its steps ran.  
Scripts without declared outputs and copies of embedded frameworks run on every build.

Build state is stored in `<OBJROOT>/XCBuildData/osxcross-build-state.txt`. To start over, pass  
`clean build`. Actions run in the order you specify.

```sh
./xcodebuild -project MyApp.xcodeproj -alltargets clean build
```

**Check the output paths before cleaning.** For a target build, `clean` removes the entire  
`build/` directory or the directories specified by `SYMROOT` and `OBJROOT`. For a scheme build,  
it removes the selected targets' products and intermediate files.

If a compilation fails, other sources can still compile. The build skips linking, lists the  
failed steps on standard error and exits with status 65.

## Compatibility and limitations

Development is ongoing. The build plans for macOS and iOS devices follow build logs from Xcode.  
The simulators, tvOS, watchOS and visionOS use the same rules.

- **Actions and destinations.** Only `build` and `clean` are supported. You cannot run tests,  
  create archives, build for Mac Catalyst or use `-showdestinations`. Destinations select a  
  platform and optionally an architecture. Device and simulator names and IDs are unsupported.
- **Languages and resources.** Swift, Metal and `mig` sources (`.defs`) are unsupported.  
  Apart from `.strings` files, resources are copied as-is. You need additional tools to compile  
  asset catalogs, `.xib`, `.storyboard` and `.xcstrings` files or Core Data models.
- **Signing.** Simulator entitlements go to `codesign`. Xcode embeds them in the executable's  
  `__entitlements` section. For DER entitlements, `xcodebuild` passes `--generate-entitlement-der`  
  to `codesign` and skips Xcode's separate `derq` step.
- **Host tools.** Build scripts use the host's tools, including `sed` and `ln`. LLVM's `libtool`  
  rejects `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` for static libraries.  
  If `dsymutil` is missing, the build warns and skips dSYM generation.
- **Build steps.** The compiler receives arguments directly and prefix headers via `-include`,  
  even with `GCC_PRECOMPILE_PREFIX_HEADER=YES`. The build skips explicit module scans and  
  precompilation, SDK stat caches, eager linking stubs and Launch Services registration.  
  `builtin-copy` leaves binaries unstripped.
- **Build metadata.** SDK build numbers come from the installed SDK. To include  
  `BuildMachineOSBuild` in `Info.plist`, set `MAC_OS_X_PRODUCT_BUILD_VERSION`.
- **Synchronized folders.** Each build reads these folders from disk. For targets with several  
  synchronized folders, files are grouped by folder, so compile and link order can differ  
  from Xcode 26.6.

## Development

See the [test guide](tests/README.md) for instructions on running the tests.

| Directory | Contents |
|---|---|
| `src/program/` | Command-line options, target selection and actions |
| `src/project/` | Projects, workspaces, schemes and their file formats (the XML of workspaces and schemes is read with `../common/base/xml/`) |
| `src/settings/`, `src/build/`, `src/sdk/` | Build settings, `.xcconfig` files, SDKs and platforms |
| `src/graph/` | Target dependencies, build phases and the header maps that they need (the format is in `../common/base/hmap/`) |
| `src/plan/`, `src/exec/` | Build planning, parallel execution and incremental builds |
| [`../common/`](../common/README.md) | File handling, text encodings, byte order, property lists (also the OpenStep format of `project.pbxproj`), XML, JSON input and output and MD5, shared with the other tools |

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see  
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license). The tests use  
the [test framework](../test-framework/).
