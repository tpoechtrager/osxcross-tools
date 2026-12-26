# Known limits

- **Languages:** Swift, Metal and `mig` (`.defs`) files in a target cannot be compiled.  
  The build stops with an error that names the file, before it compiles anything.
- **Build rules:** rules with a script run for the files of Compile Sources and Copy Bundle  
  Resources. Of the outputs of a script, sources and headers are used and `.o` files are linked;  
  other files are not processed further, also not `.y` or `.l` files. A rule that selects another  
  compiler than Clang is not run: for a source file, the build stops with an error.
- **Resources:** property lists, `.strings` and `.stringsdict` files are processed like in Xcode.  
  String catalogs (`.xcstrings`) become `.strings` and `.stringsdict` files for each language.  
  Other files are copied without a change. This includes files that an app needs in a compiled form:  
  asset catalogs, storyboards, `.xib` files and Core Data models.  
  The build prints a warning for each of them.
- **App icon:** of an asset catalog, only the icon set of `ASSETCATALOG_COMPILER_APPICON_NAME` is used.  
  For macOS it becomes `<name>.icns`, for iOS the PNG files of 60, 76 and 83.5 points,  
  with the `Info.plist` keys of Apple's `actool`. No `Assets.car` is made.  
  A set with only one large image (Xcode 14 and later) cannot be scaled, and you get a warning.  
  iOS was not tested on a device.
- **Actions:** you cannot run tests, and `-exportArchive` does not exist.  
  `install` and `archive` have [limits of their own](installing.md#differences-from-xcode).
- **Static analyzer:** the `CLANG_ANALYZER_*` settings that choose checkers have no effect.
- **Platforms:** Mac Catalyst is not supported.
- **Destinations:** you can choose a platform and an architecture, but not a certain device or simulator.  
  `-showdestinations` lists no devices.
- **Signing:** provisioning profiles are not supported.
- **dSYM files:** without `dsymutil` in OSXCross, the build prints a warning and creates no `.dSYM` directory.
- **Static libraries:** the settings `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` cause an error,  
  because LLVM's `libtool` does not support them.

## Scripts of a project

Scripts run with the programs of your system, which can differ from those of macOS.  
For example, `sed -i ''` and `ln -sfh` fail on Linux.  
Change the script, or put a program with the behavior of macOS into `PATH`.

## Errors in older projects

The compiler and SDK are often newer than the project. These settings help in some cases:

| Error | Setting |
|---|---|
| Warnings of the compiler stop the build. | `GCC_TREAT_WARNINGS_AS_ERRORS=NO` |
| `libarclite` is missing. | `MACOSX_DEPLOYMENT_TARGET=10.13`, or another newer version |
| `Ad Hoc code signing is not allowed` | `CODE_SIGNING_ALLOWED=NO`, or [a certificate](platforms.md#signing) |

Pass a setting at the end of the command line, for example `./xc-project-build -target MyApp CODE_SIGNING_ALLOWED=NO`.
