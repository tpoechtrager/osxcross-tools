# osxcross-xc-project-build

`xc-project-build` builds Xcode projects and workspaces on Linux and BSD with OSXCross.  
It uses the targets, schemes and build settings in your project.

The build also creates the link `xcodebuild` to it, so that projects and scripts that call  
`xcodebuild` keep working.

## Contents

- [Supported projects](#supported-projects)
- [Inspecting a project](#inspecting-a-project)
- [Building a project](#building-a-project)
- [Building a workspace](#building-a-workspace)
- [Documentation](#documentation)
- [License](#license)

## Supported projects

You can build tools, libraries, frameworks and apps written in C, C++, Objective-C, Objective-C++
and assembly.  
Targets include macOS, iOS, tvOS, watchOS, visionOS and their simulators.

Only `build` and `clean` are supported.  
Swift, Metal and provisioning profiles are unsupported.  
The build processes property lists, `.strings` and `.stringsdict` files.  
Check the [resource limitations](docs/compatibility.md#compatibility-and-limitations) if your app uses storyboards
or asset catalogs.

See [examples of projects that build](tests/scripts/real-projects.txt).

## Inspecting a project

You can list targets, configurations and schemes without OSXCross or an SDK.  
Try the sample project included in this directory.

```sh
./xc-project-build -project tests/projects/tool/tool.xcodeproj -list
```

Look for the `tool` target and the `Debug` and `Release` configurations.

## Building a project

For a macOS build, you need OSXCross with a macOS SDK.  
Put its `xcrun` and the `clang` it uses on your `PATH`.  
Replace the example path with your installation and check which SDK `xcrun` finds.

```sh
export PATH="/path/to/osxcross/target/bin:$PATH"
xcrun --show-sdk-path
```

By default, macOS builds use ad hoc signing, which needs no certificate.  
If `codesign` is already on your `PATH`, skip this step.  
Otherwise, build [codesign](../codesign/README.md)
and set the `CODESIGN` environment variable (extension).

```sh
make -C ../codesign
export CODESIGN="$PWD/../codesign/codesign"
```

Use `-target` to build one target or `-alltargets` to build the entire project.  
To see the resolved settings, including values from `.xcconfig` files, add `-showBuildSettings`
to your build command.  
Both `-list` and `-showBuildSettings` accept `-json` for use in scripts.

```sh
./xc-project-build -project MyApp.xcodeproj -list
./xc-project-build -project MyApp.xcodeproj -target MyApp -configuration Release -showBuildSettings
./xc-project-build -project MyApp.xcodeproj -target MyApp -configuration Release
```

Target builds put products in `build/` next to the project by default.  
Check `TARGET_BUILD_DIR` and `FULL_PRODUCT_NAME` in the build settings to find the exact path.

## Building a workspace

A scheme selects the targets to build and can span several projects in a workspace.  
Use `-list` to find the scheme name.  
You can also use `-scheme` with `-project`.

```sh
./xc-project-build -workspace MyApp.xcworkspace -list
./xc-project-build -workspace MyApp.xcworkspace -scheme MyApp -derivedDataPath ./DerivedData
```

This puts products in `./DerivedData/Build/Products/`.  
Without `-derivedDataPath`, scheme builds use `~/Library/Developer/Xcode/DerivedData/<name>-<hash>/`.

## Documentation

| Guide | Covers |
|---|---|
| [docs/sample.md](docs/sample.md) | Build the included command-line tool and check the output. |
| [docs/build-settings.md](docs/build-settings.md) | Platforms, destinations, build settings and incremental builds. |
| [docs/compatibility.md](docs/compatibility.md) | Supported actions, resources, signing and host tools. |
| [docs/development.md](docs/development.md) | Tests and source layout. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
