# Options

- [What to build](#what-to-build)
- [How to build](#how-to-build)
- [Showing information](#showing-information)
- [Environment variables](#environment-variables)
- [Exit statuses](#exit-statuses)

```text
xc-project-build [options] [<setting>=<value>...] [<action>...]
```

The actions are `build`, `analyze`, `clean`, `install`, `installhdrs`, `installsrc` and `archive`  
([Installing and archiving](installing.md)). Without an action, `xc-project-build` builds.  
Several actions run in the given order.

`analyze` builds and runs the static analyzer of Clang on each source. It prints the warnings,  
and the build succeeds with them. With a scheme, it uses the configuration and targets of its  
Analyze action. `RUN_CLANG_STATIC_ANALYZER=YES` analyzes in `build`, without the slower checks.

## What to build

| Option | Effect |
|---|---|
| `-project <path>` | Use this project. You can leave it out if the current directory contains only one. |
| `-workspace <path>` | Use this workspace. It needs `-scheme`. |
| `-scheme <name>` | Build the targets of this scheme. |
| `-target <name>` | Build this target and the targets it depends on. You can repeat this option. |
| `-alltargets` | Build all targets of the project. |

`-create-xcframework` does not build a project.  
It [creates an XCFramework](xcframeworks.md#creating-an-xcframework).

## How to build

| Option | Effect |
|---|---|
| `-configuration <name>` | Use this configuration, such as `Debug` or `Release`. |
| `-destination <platform>` | [Choose a platform](platforms.md#choosing-a-platform) for a scheme. |
| `-sdk <name or path>` | Use this SDK, for example `iphoneos`. |
| `-arch <name>` | Build only for this architecture. You can repeat this option. |
| `<setting>=<value>` | Set a build setting for all targets. |
| `-xcconfig <file>` | Read build settings from this file. |
| `-enableAddressSanitizer YES\|NO` | Build with AddressSanitizer. |
| `-enableThreadSanitizer YES\|NO` | Build with ThreadSanitizer. |
| `-enableUndefinedBehaviorSanitizer YES\|NO` | Build with UndefinedBehaviorSanitizer. |
| `-derivedDataPath <path>` | Put the products and intermediate files of a scheme into this directory, unless [the project has its own](#derived-data). |
| `-resolvePackageDependencies` | Resolve the [Swift packages](swift.md#packages). Without a build action, nothing is built. |
| `-clonedSourcePackagesDirPath <path>` | Where packages are checked out. The default is `SourcePackages` in the derived data. |
| `-disableAutomaticPackageResolution` | Use the versions of `Package.resolved` and fail if they do not fit. `-onlyUsePackageVersionsFromResolvedFile` is the same. |
| `-skipPackageUpdates` | Do not fetch the repositories of the packages again. |
| `-IDEPackageSupportDisableManifestSandbox=YES` | Run `Package.swift` without [a sandbox](swift.md#the-sandbox-for-packageswift). |
| `-archivePath <path>` | Write the archive of the `archive` action to this path. It needs `-scheme`. |
| `-exportArchive` | [Export an archive](exporting.md) instead of building. |
| `-exportPath <directory>`, `-exportOptionsPlist <file>` | Where the export goes, and its options. |
| `-quiet` | Print only warnings, errors and the output of the commands. |
| `-showBuildTimingSummary` | With `-scheme`, print how long each kind of step took. |
| `-compileCommands <file>` (extension) | Write the compile commands as a [compilation database](#compilation-database). |
| `-provisioningProfilePath <path>` (extension) | A [provisioning profile](signing.md#provisioning-profiles) or a directory of them. You can repeat this option. |
| `-jobs <n>` | Run at most this many commands at the same time. The default is the number of processors. |

A sanitizer option overrides the setting of the project and its `.xcconfig` files,  
but not a setting on the command line or in `-xcconfig`.

## Derived data

A build of a scheme writes into derived data: the directory of `-derivedDataPath`, or one in  
`~/Library/Developer/Xcode/DerivedData`. As in Xcode, a project of `-project` that sets `SYMROOT`  
or `OBJROOT` keeps its own directories instead, and so do the projects that it refers to. It is  
enough that one configuration of the project or of a target, or its `.xcconfig` file, sets one of  
them without a condition. Workspaces and the actions `archive`, `install` and `installhdrs` always  
use derived data. Derived data overrides these settings of the project; settings on the command  
line and in `-xcconfig` override it.

## Other programs

The build runs the tools that `xcrun` finds. The build settings `CC`, `CPLUSPLUS`, `LD`,  
`LDPLUSPLUS` and `LIBTOOL` name other programs, from the command line, an `.xcconfig` file or the  
project. As in Xcode, `CC` also compiles C++ unless `CPLUSPLUS` is set, `LD` links C,  
`LDPLUSPLUS` links C++, and `CXX` is not used. A value is one program, a path (relative to  
`SRCROOT`) or a name that `xcrun` or `PATH` finds, without arguments.  
`TOOLCHAINS` has no effect.

## Compilation database

`-compileCommands compile_commands.json` writes the database that clangd and other tools read,  
with one entry for each file and architecture. With `-dry-run`, nothing is built.  
The header maps, the overlay and the generated sources that the commands name are written too.  
Run the build if the project has sources that scripts generate.

## Showing information

| Option | Effect |
|---|---|
| `-list` | List the targets, configurations and schemes. |
| `-showBuildSettings` | Print the build settings of the selected targets. |
| `-json` | Print the output of the two options above as JSON. |
| `-dry-run`, `-n` (extension) | Print the commands of the build, but do not run them. The compiler and linker of the project are not asked, so that all linker options are printed; a build leaves out those that the linker does not take. |
| `-version` | Print the Xcode version and build that the settings name. Needs no project. |
| `-version -sdk [<name or path>] [<item>...]` | Print the values of an SDK, all SDKs without a name, or only the named items such as `SDKVersion` and `Path`. |
| `-showdestinations` | List the generic destinations of the platforms of a scheme (needs `-scheme`). Devices are not listed. |
| `-showsdks` | List the SDKs. With `-json`, as JSON. |
| `-license check`, `-license accept` | Do nothing and succeed. There is no Xcode here whose license could be accepted. |
| `-usage`, `-help` | Print the usage, or the usage and the options. |
| `--version` (extension) | Print the commit and the build date. |

`-verbose`, `-parallelizeTargets`, `-hideShellScriptEnvironment` and  
`-IDEPackageSupportDisablePluginExecutionSandbox` are accepted, but have no effect.

## Environment variables

| Variable | Effect |
|---|---|
| `ACTOOL=<path>` (extension) | Compile [asset catalogs](status.md) with this `actool` instead of the one in `PATH`. Empty: with none. |
| `CODESIGN=<path>` (extension) | Use this `codesign` instead of the one in `PATH`. |
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_STRICT_ASSET_CATALOGS=YES` (extension) | Fail for content of an asset catalog that `actool` of these tools does not support, instead of leaving it out. Also a build setting. |
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES` or `NO` (extension) | Compile [interface files](external-tools.md) with an installed `ibtool`, or never. Also a build setting; the command line wins. |
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_PROVISIONING_PROFILES=<paths>` (extension) | More [provisioning profiles](signing.md#provisioning-profiles). |
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_TIMESTAMP=none` (extension) | Sign without a timestamp from Apple in an export. |
| `PRODUCTBUILD=<path>` (extension) | Use this `productbuild` for a [macOS package](exporting.md). |
| `NO_COLOR=1` (extension) | Turn off colored compiler messages. They are on by default in a terminal. |

To get colors in a log file, pass the build setting `COLOR_DIAGNOSTICS=YES`.

## Exit statuses

| Status | Meaning |
|---|---|
| 0 | Success |
| 64 | Wrong option or unsupported action |
| 65 | The build failed, or the project cannot be read |
| 66 | There is no project or workspace |
| 70 | The destination does not fit the project, or `-create-xcframework` failed |
| 78 | The current directory contains several projects or workspaces |
