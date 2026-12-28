# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

**No message** means that the build succeeds and does not say that it left something out.  
Tables about your project come first. Check [settings](#build-settings) and [options](#options-of-apples-xcodebuild) too.

- [Languages](#languages)
- [Resources](#resources)
- [Targets](#targets)
- [Build phases](#build-phases)
- [Projects and packages](#projects-and-packages)
- [Platforms](#platforms)
- [Actions](#actions)
- [Signing](#signing)
- [Building](#building)
- [Build settings](#build-settings)
- [Options of Apple's xcodebuild](#options-of-apples-xcodebuild)
- [Hosts](#hosts)

## Languages

| Language | | Notes |
|---|---|---|
| C, C++, Objective-C, Objective-C++ | ✅ | |
| Assembly (`.s`, `.S`) | ✅ | |
| Prefix headers | ✅ | included as text, not precompiled |
| Modules and module maps | ✅ | |
| Swift | ⚠️ | for macOS and iOS, also together with C or Objective-C in a target, see [Swift](swift.md) |
| `BUILD_LIBRARY_FOR_DISTRIBUTION` for Swift | ✅ | [module interfaces](swift.md#module-interfaces), also into XCFrameworks |
| Bridging headers, and frameworks with Swift and Objective-C | ✅ | [Swift with other languages](swift.md#swift-with-other-languages) |
| Objective-C targets that use Swift libraries or frameworks | ✅ | |
| Swift cross-import overlays | ✅ | |
| Swift modules of projects with their own build directories | ✅ | extension, see [Modules](swift.md#modules) |
| Embedding the Swift libraries for old systems | ❌ | the products use [those of the system](swift.md#libraries-of-the-swift-runtime), with a warning if one is missing there |
| Documentation compiler (DocC) | ❌ | no `.doccarchive` is built |
| Metal, `mig` (`.defs`) | ❌ | the build stops with an error that names the file, before it compiles anything |
| Lex, Yacc (`.l`, `.lm`, `.y`, `.ym`, ...) | ✅ | needs `lex` and `yacc`, or `flex` and `bison`, on the host |
| OpenCL, DTrace, `.iig`, `.asm`, NASM | ❌ | the build stops with an error; a build rule with a script can handle them |

## Resources

| File | | Notes |
|---|---|---|
| Property lists, `.strings`, `.stringsdict` | ✅ | |
| `Info.plist`, also generated (`GENERATE_INFOPLIST_FILE`, `INFOPLIST_KEY_*`) | ✅ | |
| Localized files (`.lproj`) | ✅ | |
| Images, sounds and other files | ✅ | copied without a change |
| String catalogs (`.xcstrings`) | ✅ | |
| Asset catalogs (`.xcassets`) with an `actool` | ⚠️ | `actool` from `ACTOOL` or `PATH` compiles all catalogs of a target. With [actool](../../actool/docs/status.md) of these tools, what it does not support is left out and named. |
| Asset symbols (`ImageResource`, `ACImageName…`) with an `actool` | ⚠️ | written before the sources are compiled, if the target has a bundle identifier. A catalog that a later script phase makes or changes has its symbols from before, as in Xcode, which stops with a cycle if that script declares the catalog as an output. `actool` must be able to generate them. No project with Swift sources has been built. |
| App icon of an asset catalog, macOS, without `actool` | ✅ | as `.icns` file, without `Assets.car` |
| App icon of an asset catalog, iOS and iPadOS, without `actool` | ⚠️ | as PNG files of 60, 76 and 83.5 points, without `Assets.car`. A set with only one large image gives a warning. Not tested on a device. |
| Storyboards, `.xib` | ⚠️ | only with an installed `ibtool`, see [Interface files](external-tools.md), otherwise copied with a warning. No free `ibtool` has been tried. |
| Other content of asset catalogs without `actool` | ❌ | copied, not compiled, with a warning. The app cannot use them. |
| Core Data models, intent definitions, Core ML models, `.scnassets` | ❌ | the same. In *Compile Sources*, they are left out with a warning. |
| Icon Composer icons (`.icon`), Reality Composer projects (`.rcproject`) | ❌ | copied, not compiled, with a warning |

## Targets

| Target | | Notes |
|---|---|---|
| Command-line program | ✅ | |
| App | ✅ | |
| Framework, static framework | ✅ | |
| Dynamic library | ✅ | |
| Static library | ✅ | LLVM's `libtool` rejects `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` |
| Bundle | ✅ | |
| Aggregate target | ✅ | |
| App extension, ExtensionKit extension, XPC service | ✅ | |
| System, driver and kernel extension | ❌ | the build stops with an error |
| watchOS 2 watch app, iMessage app, App Clip, object file | ❌ | the same |
| Unit test bundle | ⚠️ | built, not run. Needs `XCTest.framework`, which is not in the SDK; give it with `FRAMEWORK_SEARCH_PATHS`. |
| UI test bundle | ❌ | the build stops with an error |
| External build system (legacy target) | ✅ | the command runs, also for `clean` |

## Build phases

| Phase | | Notes |
|---|---|---|
| Compile, link, headers, resources | ✅ | |
| Copy files, embed frameworks | ✅ | |
| Run script | ✅ | uses the programs of your system; `sed -i ''` and `ln -h` work, see [Scripts](rebuilding.md#scripts) |
| Own build rules with a script | ⚠️ | for files in *Compile Sources* and *Copy Bundle Resources*. Of the outputs, sources, headers and `.o` files are used, but not `.l` and `.y` files. |
| Own build rules with another compiler than Clang | ❌ | error for a source, warning for a resource |
| AppleScript, Rez | ❌ | left out, with a warning |

## Projects and packages

| Feature | | Notes |
|---|---|---|
| Projects (`.xcodeproj`) and workspaces | ✅ | |
| Projects inside of a project | ✅ | |
| Synchronized folders (Xcode 16) | ✅ | |
| Schemes: shared, of the user, and one for each target without one | ✅ | programs and apps: without one that runs them |
| Pre-actions and post-actions of a scheme | ✅ | those of the build |
| Code coverage of the test action of a scheme | ✅ | also in builds with the scheme, as in Xcode |
| Configurations, `.xcconfig` files | ✅ | |
| Settings for an SDK, architecture or configuration | ✅ | |
| [Swift packages](swift.md#packages) | ⚠️ | local and remote packages; no macros and no build tool plugins. Needs a Swift toolchain. |
| XCFrameworks | ✅ | the library for the platform is copied, linked and embedded |
| CocoaPods | ❔ | not tried with a project that CocoaPods generated |

## Platforms

Each platform needs its SDK, which `xcrun` must find.

| Platform | Device or Mac | Simulator | Notes |
|---|---|---|---|
| macOS | ✅ | | |
| iOS and iPadOS | ✅ | ✅ | |
| tvOS | ✅ | ✅ | |
| watchOS | ✅ | ✅ | |
| visionOS | ✅ | ✅ | |
| Mac Catalyst | ⚠️ | | iOS targets with `SUPPORTS_MACCATALYST`. No Swift. |

## Actions

| Action | | Notes |
|---|---|---|
| `build` | ✅ | |
| `clean` | ✅ | [deletes only directories that a build has created](rebuilding.md#cleaning) |
| `test`, `build-for-testing`, `test-without-building` | ❌ | error |
| `analyze` | ✅ | builds, and prints the warnings of the static analyzer |
| `install`, `installhdrs` | ✅ | [products in `DSTROOT`](installing.md), with [differences from Xcode](installing.md#differences-from-xcode) |
| `archive` | ✅ | [needs `-scheme` and `-archivePath`](installing.md#archive) |
| `installsrc`, `docbuild` | ❌ | error |

## Signing

| Feature | | Notes |
|---|---|---|
| Ad hoc signature | ✅ | default for macOS and simulators |
| Signature with a certificate | ✅ | from [files of codesign](../../codesign/docs/identities.md#making-a-certificate-available-to-all-builds) |
| Entitlements | ✅ | |
| [Provisioning profiles](signing.md#provisioning-profiles) | ⚠️ | from files; tested with a test certificate authority, no device |
| Automatic signing | ❌ | nothing is loaded from Apple |

## Building

| Feature | | Notes |
|---|---|---|
| Several architectures, universal binaries | ✅ | |
| [Building again only what has changed](rebuilding.md#building-again) | ✅ | |
| Several commands at the same time | ✅ | `-jobs <n>` |
| [Lock against a second build in the same directory](rebuilding.md#builds-at-the-same-time) | ✅ | the second one ends with an error |
| Sanitizers, LTO | ✅ | the compiler needs compiler-rt; apps and extensions get the libraries of the sanitizers |
| dSYM files | ✅ | needs `dsymutil`, else a warning |

## Build settings

`xc-project-build` ignores a setting that it does not use, with **no message**.  
`-showBuildSettings` still prints it. These change what Xcode builds:

| Setting | | Effect in `xc-project-build` |
|---|---|---|
| `OTHER_CODE_SIGN_FLAGS` | ✅ | passed to `codesign` |
| `MACOSX_DEPLOYMENT_TARGET` and those of the other platforms | ⚠️ | below the range of the SDK: [a warning](development.md#differences-from-xcode), Xcode stops with an error |
| `PROVISIONING_PROFILE`, `PROVISIONING_PROFILE_SPECIFIER` | ✅ | [choose the profile](signing.md#provisioning-profiles) |
| `CC`, `CPLUSPLUS`, `LD`, `LDPLUSPLUS`, `LIBTOOL` | ✅ | |
| `ENABLE_DEBUG_DYLIB` | ❌ | the executable is built as with `NO`, with a warning |
| `TOOLCHAINS` | ❌ | the build runs the tools that `xcrun` finds, with a warning |
| `CLANG_ANALYZER_*` | ❌ | the analyzer runs with the default checkers of Xcode |
| `ASSETCATALOG_*` | ⚠️ | only `ASSETCATALOG_COMPILER_APPICON_NAME`, and for asset symbols `ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOLS`, `..._GENERATE_SWIFT_ASSET_SYMBOL_EXTENSIONS`, `..._GENERATE_ASSET_SYMBOL_FRAMEWORKS` and `..._BUNDLE_IDENTIFIER` |
| `ENABLE_ON_DEMAND_RESOURCES`, `MERGED_BINARY_TYPE` | ❌ | no effect |
| `ENABLE_USER_SCRIPT_SANDBOXING` | ❌ | scripts run without a sandbox |

## Options of Apple's xcodebuild

The options that work are in [Options](options.md). Any other option ends with `invalid option`.

| Option | | Notes |
|---|---|---|
| `-project`, `-workspace`, `-scheme`, `-target`, `-alltargets`, `-configuration` | ✅ | |
| `-sdk`, `-derivedDataPath`, `-jobs`, `-quiet` | ✅ | |
| `-list`, `-showBuildSettings`, `-json` | ✅ | |
| `-arch` | ✅ | an unknown name builds nothing, with Xcode's warning |
| `-xcconfig` | ✅ | a file that does not exist is an error |
| `-destination` | ⚠️ | platform, `arch=` and `variant=Mac Catalyst`. `name=`, `id=` and `OS=` have no effect, with a warning; other variants are an error. Several build one after the other. |
| `-verbose`, `-parallelizeTargets`, `-hideShellScriptEnvironment` | ⚠️ | accepted without an effect |
| `-showdestinations` | ⚠️ | generic destinations only, no devices |
| `-showTestPlans`, `-showBuildTimingSummary` | ❌ | |
| `-version`, `-showsdks`, `-help`, `-usage` | ✅ | |
| `-license check`, `-license accept` | ✅ | there is nothing to accept |
| `-archivePath` | ✅ | |
| `-enableAddressSanitizer`, `-enableThreadSanitizer`, `-enableUndefinedBehaviorSanitizer` | ✅ | |
| the other `-enable...` options | ❌ | |
| `-toolchain`, `-userdefault`, `-allowProvisioningUpdates` | ❌ | |
| `-exportArchive` | ⚠️ | manual signing, nothing is uploaded, see [Exporting](exporting.md) |
| `-exportNotarizedApp`, `-exportLocalizations`, `-importLocalizations` | ❌ | |
| `-create-xcframework` | ✅ | not with `-archive` and `.bcsymbolmap` |
| `-resolvePackageDependencies`, `-clonedSourcePackagesDirPath`, `-disableAutomaticPackageResolution`, `-skipPackageUpdates` | ✅ | see [Packages](swift.md#packages) |
| `-IDEPackageSupportDisableManifestSandbox` | ✅ | [the sandbox for `Package.swift`](swift.md#the-sandbox-for-packageswift) |
| `-IDEPackageSupportDisablePluginExecutionSandbox` | ⚠️ | accepted without an effect, plugins are not run |
| `-resultBundlePath`, `-testPlan` and the other test options | ❌ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | tests run on FreeBSD 15.1 |
| OpenBSD | ❔ | only parts were tried |
| Windows | ❌ | |
