# osxcross-xcodebuild

An `xcodebuild` for Linux and BSD hosts that reads Xcode projects and builds them with the OSXCross
compilers. It is written for OSXCross in C++11.

Work in progress: it reads projects, workspaces, schemes and `.xcconfig` files, resolves build
settings, prints `-list` and `-showBuildSettings`, and builds targets written in C, C++,
Objective-C and assembler for macOS, iOS, tvOS, watchOS and visionOS and their simulators: tools,
libraries, frameworks, bundles and apps. [tests/scripts/real-projects.txt](tests/scripts/real-projects.txt)
lists open source projects that it builds.

## Building xcodebuild

```sh
make
make install PREFIX=/usr/local
```

Tests: [tests/README.md](tests/README.md).

## Building a project

The compilers and tools come from OSXCross through its `xcrun`, which must be in `PATH` together
with the Clang that OSXCross uses. Products are signed ad hoc, as Xcode does without a team, by the
`codesign` of OSXCross (osxcross-codesign), which xcodebuild runs as a program:

```sh
export PATH=/path/to/osxcross/target/bin:$PATH
export CODESIGN=/path/to/osxcross-codesign/codesign
xcodebuild -project Foo.xcodeproj -alltargets
xcodebuild -project Foo.xcodeproj -target Foo -configuration Release
xcodebuild -workspace Foo.xcworkspace -scheme Foo
xcodebuild -project Foo.xcodeproj -alltargets clean build
```

The products go where Xcode puts them: into `build/` next to the project, or with `-scheme` into
`~/Library/Developer/Xcode/DerivedData/<name>-<hash>/Build/` (`-derivedDataPath <dir>` sets
another directory). The log has the steps in the form of Xcode's log, each with its command and
what the command printed, and ends with `** BUILD SUCCEEDED **`. After a failed step, the other
sources are still compiled, but nothing is linked; the build ends with `** BUILD FAILED **` and the
list of the failed steps on stderr, and exit code 65.

| Option or variable | Meaning |
|---|---|
| `build`, `clean` | The actions, in the order of the command line; `build` if none is given. `clean` removes the build directory (`build/` next to the project, or `SYMROOT` and `OBJROOT`); with `-scheme`, it removes the products and intermediate files of the targets. Other actions are not supported. |
| `-jobs <num>` | How many commands run at the same time; the number of processors by default. |
| `-sdk <name or path>` | The SDK, as for Xcode; a path also selects an SDK that `xcrun` does not know. |
| `-destination <specifier>` | `generic/platform=<platform>` or `platform=<platform>[,arch=<arch>]`, as for Xcode, with the platform names of Xcode (`iOS`, `iOS Simulator`, `macOS`, ...). The platform needs its SDK in OSXCross. |
| `-dry-run` | Prints the steps without running them (extension; Xcode 26 rejects the option). |
| `<SETTING>=<value>` | Build settings for all targets, as for Xcode. `CODE_SIGNING_ALLOWED=NO` builds without signing. |
| `CODESIGN=<path>` | The codesign program (extension); `codesign` in `PATH` if not set. |
| `COLOR_DIAGNOSTICS=YES` | Colored warnings and errors of the compiler, as for Xcode. Without the setting, they are colored if the output goes to a terminal and `NO_COLOR` is not set (extension; Apple's xcodebuild colors them only with the setting). |

A second build runs only what is out of date: a step runs again if its command changed, an output
is missing, an input or a header that the compiler listed in its `.d` file changed, or, for signing,
another step of the target ran. Scripts without output files and the copies of embedded frameworks
run in every build, as in Xcode. The
records lie in `<OBJROOT>/XCBuildData/osxcross-build-state.txt`, next to Xcode's own build database.

### Differences from Apple's xcodebuild

- Asset catalogs, `.xib` and `.storyboard` files, `.xcstrings`, Core Data models, Metal and Swift
  are not supported; resources other than `.strings` files are copied as they are.
- The log has no steps of Xcode's own build system: explicit modules (`ScanDependencies`,
  `PrecompileModule`), the stat cache of the SDK, response files, eager linking stubs and the
  registration of apps with Launch Services. The compiler arguments are on the command line.
- A prefix header (`GCC_PREFIX_HEADER`) is passed with `-include` and not precompiled, also with
  `GCC_PRECOMPILE_PREFIX_HEADER = YES`.
- `Info.plist` has no `BuildMachineOSBuild` unless `MAC_OS_X_PRODUCT_BUILD_VERSION` is set, as
  only a Mac knows its build. The builds of the SDK come from the SDK of OSXCross.
- Signatures have no DER entitlements file of their own (`ProcessProductPackagingDER` needs `derq`
  of macOS); `--generate-entitlement-der` is passed to codesign.
- `builtin-copy` does not strip binaries. Without `dsymutil`, no dSYM file is made (a warning).
- The build plans of macOS and iOS device builds follow measured logs; those of the simulators,
  tvOS, watchOS and visionOS use the same rules. Products of the simulators are signed ad hoc, as
  their SDKs say; their entitlements are passed to codesign instead of being linked into the
  binary (`__entitlements`), as Xcode does. A device build without `DEVELOPMENT_TEAM` or with ad hoc
  signing stops before the first step, as in Xcode; `CODE_SIGNING_ALLOWED=NO` builds it unsigned.
  Mac Catalyst is not supported.
- Sources for `mig` (`.defs`) are not supported, and Xcode's tools that scripts call, such as `sed`
  and `ln`, are those of the host.
- Some tools of OSXCross do less than those of Xcode: its codesign does not sign a static framework
  (set `CODE_SIGNING_ALLOWED = NO` for such a target), and the libtool of LLVM rejects
  `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` for static libraries, which Apple's libtool
  ignores.
- Synchronized folders (Xcode 16 and later) are read from disk in every build, with the file
  types, build phases and order that Xcode 26.6 uses. If a target has two or more such folders,
  the files of each folder follow those of the previous one; Xcode puts them somewhere inside the
  first folder, so the order of compiling and linking differs.
- `-showdestinations` is not supported. `-destination` knows only `platform`, `generic` and
  `arch`; there are no devices or simulators to choose by name or ID.
- A scheme of a platform without an SDK has no destination; Xcode can fall back to Mac Catalyst for
  a library, which this xcodebuild does not build.

## Source layout

| Directory | Contents |
|---|---|
| `../common/` | Shared with codesign: byte order, text encodings, files, property lists (reading XML and binary, writing XML and binary). See [../common/README.md](../common/README.md). |
| `src/util/` | Running programs, MD5. |
| `src/plist/` | Reading OpenStep property lists. |
| `src/xml/` | Reading plain XML files such as workspaces and schemes. |
| `src/project/` | The object model of `project.pbxproj`, workspaces and schemes. |
| `src/settings/` | Build settings: assignments, conditions, `.xcconfig` files, references and modifiers. |
| `src/hmap/` | Header maps (`.hmap`): writing, reading, lookup. |
| `src/json/` | Reading JSON, and JSON output in the layout of Apple's xcodebuild. |
| `src/sdk/` | SDKs and the platforms they are for. |
| `src/build/` | The build settings of a target: defaults and levels. |
| `src/graph/` | The targets to build, their dependencies, build phases and header maps. |
| `src/plan/` | The steps that build a target, in the form of Apple's build log. |
| `src/exec/` | Running the steps in parallel and only when needed, and the steps that xcodebuild does itself, such as copying files and writing Info.plist. |
| `src/program/` | The command line, the selection of targets, `-list`, `-showBuildSettings` and the actions. |

## License

MIT, see [LICENSE](../LICENSE). The tests use the test framework in
[../test-framework/](../test-framework/), which is GPLv2 or later and is not part of
xcodebuild itself.
