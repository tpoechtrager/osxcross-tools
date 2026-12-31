# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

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
| Prefix headers | ✅ | Included as text, not precompiled |
| Modules and module maps | ✅ | |
| Swift | ⚠️ | For macOS and iOS, also together with C or Objective-C in a target, see [Swift](swift.md) |
| `BUILD_LIBRARY_FOR_DISTRIBUTION` for Swift | ✅ | [Module interfaces](swift.md#module-interfaces), also into XCFrameworks |
| Bridging headers, and frameworks with Swift and Objective-C | ✅ | [Swift with other languages](swift.md#swift-with-other-languages) |
| Objective-C targets that use Swift libraries or frameworks | ✅ | |
| Swift cross-import overlays | ✅ | |
| Swift modules of projects with their own build directories | ✅ | Extension, see [Modules](swift.md#modules) |
| Embedding the Swift libraries for old systems | ❌ | The products use [those of the system](swift.md#libraries-of-the-swift-runtime), with a warning if one is missing there |
| Documentation compiler (DocC) | ❌ | No `.doccarchive` is built |
| Metal, `mig` (`.defs`) | ❌ | The build stops with an error that names the file, before it compiles anything |
| Lex, Yacc (`.l`, `.lm`, `.y`, `.ym`, ...) | ✅ | Needs `lex` and `yacc`, or `flex` and `bison`, on the host |
| OpenCL, DTrace, `.iig`, `.asm`, NASM | ❌ | The build stops with an error; a build rule with a script can handle them |

## Resources

| File | | Notes |
|---|---|---|
| Property lists, `.strings`, `.stringsdict` | ✅ | |
| `Info.plist`, also generated (`GENERATE_INFOPLIST_FILE`, `INFOPLIST_KEY_*`) | ✅ | |
| Localized files (`.lproj`) | ✅ | |
| Images, sounds and other files | ✅ | Copied without a change |
| String catalogs (`.xcstrings`) | ✅ | |
| Asset catalogs (`.xcassets`) with an `actool` | ⚠️ | `actool` from `ACTOOL` or `PATH` compiles all catalogs of a target. With [actool](../../actool/docs/status.md) of these tools, what it does not support is left out and named. |
| Asset symbols (`ImageResource`, `ACImageName…`) with an `actool` | ⚠️ | Written before the sources are compiled, if the target has a bundle identifier. A catalog that a later script phase makes or changes has its symbols from before, as in Xcode, which stops with a cycle if that script declares the catalog as an output. `actool` must be able to generate them. No project with Swift sources has been built. |
| App icon of an asset catalog, macOS, without `actool` | ✅ | As `.icns` file, without `Assets.car` |
| App icon of an asset catalog, iOS and iPadOS, without `actool` | ⚠️ | As PNG files of 60, 76 and 83.5 points, without `Assets.car`. A set with only one large image gives a warning. Not tested on a device. |
| Storyboards, `.xib` | ⚠️ | Only with an installed `ibtool`, see [Interface files](external-tools.md), otherwise copied with a warning. No free `ibtool` has been tried. |
| Other content of asset catalogs without `actool` | ❌ | Copied, not compiled, with a warning. The app cannot use them. |
| Core Data models, intent definitions, Core ML models, `.scnassets` | ❌ | The same. In *Compile Sources*, they are left out with a warning. |
| Icon Composer icons (`.icon`), Reality Composer projects (`.rcproject`) | ❌ | Copied, not compiled, with a warning |

## Targets

| Target | | Notes |
|---|---|---|
| Command-line program | ✅ | |
| App | ✅ | |
| Framework, static framework | ✅ | |
| Dynamic library | ✅ | |
| Static library | ✅ | LLVM's `libtool` rejects `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` |
| Object file | ⚠️ | Needs the `ld64` of cctools, `ld64.lld` cannot write object files |
| Bundle | ✅ | |
| Aggregate target | ✅ | |
| App extension, ExtensionKit extension, XPC service | ✅ | |
| System, driver and kernel extension | ❌ | The build stops with an error |
| App Clip | ✅ | iOS only<br>The entitlements that pair it with the app must be in the project, see [App Clips](exporting.md#app-clips) |
| Watch app (an app target of watchOS) | ✅ | Also inside an iOS app. A library that both apps use must be one target for each platform, Xcode needs only one. |
| watchOS 2 watch app and its extension, iOS container of a watch-only app | ✅ | They need programs of Apple's from Xcode, see [Programs of Apple's](platforms.md#programs-of-apples). Watch apps of this kind end with a deployment target of watchOS 9.2. |
| iMessage app and iMessage extension | ✅ | iOS only. The app needs a program of Apple's from Xcode, see [Programs of Apple's](platforms.md#programs-of-apples). |
| Sticker pack | ❌ | The build stops with an error |
| Unit test bundle | ⚠️ | Built, not run. Needs `XCTest.framework`, which is not in the SDK; give it with `FRAMEWORK_SEARCH_PATHS`. |
| UI test bundle | ❌ | The build stops with an error |
| External build system (legacy target) | ✅ | The command runs, also for `clean` |

## Build phases

| Phase | | Notes |
|---|---|---|
| Compile, link, headers, resources | ✅ | |
| Copy files, embed frameworks | ✅ | |
| Run script | ✅ | Uses the programs of your system; `sed -i ''`, `ln -h`, `plutil`, `PlistBuddy` and `ditto` work, see [Scripts](rebuilding.md#scripts) |
| Own build rules with a script | ⚠️ | For files in *Compile Sources* and *Copy Bundle Resources*. Of the outputs, sources, headers, `.o` files and the sources of Lex and Yacc are used. |
| Own build rules with another compiler than Clang | ❌ | Error for a source, warning for a resource |
| AppleScript, Rez | ❌ | Left out, with a warning |

## Projects and packages

| Feature | | Notes |
|---|---|---|
| Projects (`.xcodeproj`) and workspaces | ✅ | |
| Projects inside of a project | ✅ | |
| Synchronized folders (Xcode 16) | ✅ | |
| Schemes: shared, of the user, and one for each target without one | ✅ | Programs and apps: without one that runs them |
| Pre-actions and post-actions of a scheme | ✅ | Those of the build |
| Code coverage of the test action of a scheme | ✅ | Also in builds with the scheme, as in Xcode |
| Configurations, `.xcconfig` files | ✅ | |
| Settings for an SDK, architecture or configuration | ✅ | |
| [Swift packages](swift.md#packages) | ⚠️ | Local and remote packages; no macros and no build tool plugins. Needs a Swift toolchain. |
| XCFrameworks | ✅ | The library for the platform is copied, linked and embedded |
| CocoaPods | ✅ | Tried with static libraries |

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
| `clean` | ✅ | [Deletes only directories that a build has created](rebuilding.md#cleaning) |
| `build-for-testing` | ⚠️ | Needs `-scheme`. Unit test bundles only. Writes the `.xctestrun` file for macOS, without code coverage information.<br>Options of a test plan that it does not write give a warning. |
| `test`, `test-without-building` | ❌ | Error |
| `analyze` | ✅ | Builds, and prints the warnings of the static analyzer |
| `install`, `installhdrs` | ✅ | [Products in `DSTROOT`](installing.md), with [differences from Xcode](installing.md#differences-from-xcode) |
| `archive` | ✅ | [Needs `-scheme` and `-archivePath`](installing.md#archive) |
| `installsrc` | ✅ | [Copies the project folder](installing.md#installsrc) |
| `docbuild` | ❌ | Error |

## Signing

| Feature | | Notes |
|---|---|---|
| Ad hoc signature | ✅ | Default for macOS and simulators |
| Signature with a certificate | ✅ | From [files of codesign](../../codesign/docs/identities.md#making-a-certificate-available-to-all-builds) |
| Entitlements | ✅ | |
| [Provisioning profiles](signing.md#provisioning-profiles) | ⚠️ | From files; tested with a test certificate authority, no device |
| Automatic signing | ❌ | Nothing is loaded from Apple |

## Building

| Feature | | Notes |
|---|---|---|
| Several architectures, universal binaries | ✅ | |
| [Building again only what has changed](rebuilding.md#building-again) | ✅ | |
| Several commands at the same time | ✅ | `-jobs <n>` |
| [Lock against a second build in the same directory](rebuilding.md#builds-at-the-same-time) | ✅ | The second one ends with an error |
| Sanitizers, LTO | ✅ | The compiler needs compiler-rt; apps and extensions get the libraries of the sanitizers |
| DSYM files | ✅ | Needs `dsymutil`, else a warning |

## Build settings

`xc-project-build` ignores a setting that it does not use, with **no message**.  
`-showBuildSettings` still prints it. These change what Xcode builds:

| Setting | | Effect in `xc-project-build` |
|---|---|---|
| `OTHER_CODE_SIGN_FLAGS` | ✅ | Passed to `codesign` |
| `MACOSX_DEPLOYMENT_TARGET` and those of the other platforms | ℹ️ | Below the range of the SDK: [a warning](development.md#differences-from-xcode), Xcode stops with an error |
| `PROVISIONING_PROFILE`, `PROVISIONING_PROFILE_SPECIFIER` | ✅ | [Choose the profile](signing.md#provisioning-profiles) |
| `CC`, `CPLUSPLUS`, `LD`, `LDPLUSPLUS`, `LIBTOOL` | ✅ | |
| `ENABLE_DEBUG_DYLIB` | ❌ | The executable is built as with `NO`, with a warning |
| `TOOLCHAINS` | ❌ | The build runs the tools that `xcrun` finds, with a warning |
| `CLANG_ANALYZER_*`, `CLANG_STATIC_ANALYZER_MODE*` | ✅ | |
| `ASSETCATALOG_*` | ⚠️ | For compiling the catalogs `ASSETCATALOG_COMPILER_APPICON_NAME`, `..._STANDALONE_ICON_BEHAVIOR`, `..._ALTERNATE_APPICON_NAMES`, `..._INCLUDE_ALL_APPICON_ASSETS`, `..._GLOBAL_ACCENT_COLOR_NAME`, `..._COMPRESS_PNGS`, `..._INCLUDE_INFOPLIST_LOCALIZATIONS` and `ASSETCATALOG_OTHER_FLAGS`. For asset symbols `ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOLS`, `..._GENERATE_SWIFT_ASSET_SYMBOL_EXTENSIONS`, `..._GENERATE_ASSET_SYMBOL_FRAMEWORKS` and `..._BUNDLE_IDENTIFIER` |
| `ENABLE_ON_DEMAND_RESOURCES`, `MERGED_BINARY_TYPE` | ❌ | No effect |
| `ENABLE_USER_SCRIPT_SANDBOXING` | ❌ | Scripts run without a sandbox |

## Options of Apple's xcodebuild

The options that work are in [Options](options.md). Any other option ends with `invalid option`.

| Option | | Notes |
|---|---|---|
| `-project`, `-workspace`, `-scheme`, `-target`, `-alltargets`, `-configuration` | ✅ | |
| `-sdk`, `-derivedDataPath`, `-jobs`, `-quiet` | ✅ | |
| `-list`, `-showBuildSettings`, `-json` | ✅ | |
| `-arch` | ✅ | An unknown name builds nothing, with Xcode's warning |
| `-xcconfig` | ✅ | A file that does not exist is an error |
| `-destination` | ⚠️ | Platform, `arch=` and `variant=Mac Catalyst`. `name=`, `id=` and `OS=` have no effect, with a warning; other variants are an error. Several build one after the other. |
| `-verbose`, `-parallelizeTargets`, `-hideShellScriptEnvironment` | ⚠️ | Accepted without an effect |
| `-showdestinations` | ⚠️ | Generic destinations only, no devices |
| `-showBuildTimingSummary` | ✅ | With `-scheme`, as with Xcode |
| `-showTestPlans` | ✅ | |
| `-version`, `-showsdks`, `-help`, `-usage` | ✅ | |
| `-license check`, `-license accept` | ✅ | There is nothing to accept |
| `-archivePath` | ✅ | |
| `-enableAddressSanitizer`, `-enableThreadSanitizer`, `-enableUndefinedBehaviorSanitizer` | ✅ | |
| The other `-enable...` options | ❌ | |
| `-toolchain`, `-userdefault`, `-allowProvisioningUpdates` | ❌ | |
| `-exportArchive` | ⚠️ | Manual signing, nothing is uploaded, see [Exporting](exporting.md) |
| `-exportNotarizedApp`, `-exportLocalizations`, `-importLocalizations` | ❌ | |
| `-create-xcframework` | ✅ | Not with `-archive` and `.bcsymbolmap` |
| `-resolvePackageDependencies`, `-clonedSourcePackagesDirPath`, `-disableAutomaticPackageResolution`, `-skipPackageUpdates` | ✅ | See [Packages](swift.md#packages) |
| `-IDEPackageSupportDisableManifestSandbox` | ✅ | [The sandbox for `Package.swift`](swift.md#the-sandbox-for-packageswift) |
| `-IDEPackageSupportDisablePluginExecutionSandbox` | ⚠️ | Accepted without an effect, plugins are not run |
| `-resultBundlePath`, `-testPlan` and the other test options | ❌ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ❔ | Only parts were tried |
| Windows | ⚠️ | Only reads projects (`-list`, `-showBuildSettings`, `-showTestPlans`, `-version`), with a MinGW build. An SDK only works as a path. Nothing is built |
