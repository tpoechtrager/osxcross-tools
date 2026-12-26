# Configuring a build

- [Devices and simulators](#devices-and-simulators)
- [Build options](#build-options)
- [Rebuilding and cleaning](#rebuilding-and-cleaning)

## Devices and simulators

Use `-destination` to select a platform.  
OSXCross needs the matching SDK for each destination.  
These commands build the sample iOS app for the simulator and for a device.

```sh
app=tests/projects/ios-app/ios-app.xcodeproj
./xc-project-build -project "$app" -scheme ios-app -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=YES
./xc-project-build -project "$app" -scheme ios-app -destination 'generic/platform=iOS' CODE_SIGNING_ALLOWED=NO
```

The sample project disables signing.  
The first command enables ad hoc signing for the simulator.  
The second builds an unsigned device app.  
To sign a device build, you need a development team (`DEVELOPMENT_TEAM`) and a signing identity.

## Build options

| Option or setting | Effect |
|---|---|
| `-sdk <name or path>` | Select an SDK by name or specify a path to one that `xcrun` cannot find. |
| `-destination <specifier>` | Choose `generic/platform=<platform>` or `platform=<platform>[,arch=<arch>]`. |
| `-xcconfig <file>` | Load additional build settings from a file. |
| `<SETTING>=<value>` | Override a build setting for all targets. |
| `-jobs <num>` | Limit parallel commands. The default is the number of processors. |
| `-dry-run` (extension) | Print the build steps without running them. |
| `COLOR_DIAGNOSTICS=YES` | Enable colored compiler diagnostics. On terminals, color is automatic unless `NO_COLOR` is set (extension). |

## Rebuilding and cleaning

`build` is the default action.  
Run the same command again to rebuild only what changed.  
A step runs again if its command changes, an output is missing or an input changes, including
headers listed in compiler dependency files and libraries that the linker read.  
Another version of the compiler builds everything again.  
A resource or header that you remove from a target is also removed from its bundle.  
A target is signed again if any of its steps ran.  
Scripts without declared outputs and copies of embedded frameworks run on every build.

The files in the input and output file lists (`.xcfilelist`) of a script count as its inputs and outputs.  
The script gets the lists in `SCRIPT_INPUT_FILE_LIST_<n>` and `SCRIPT_OUTPUT_FILE_LIST_<n>`,
as copies with settings and relative paths resolved.  
A list that does not exist is an error.

Build state is stored in `<OBJROOT>/XCBuildData/osxcross-build-state.txt`.  
To start over, pass `clean build`.  
Actions run in the order you specify.

```sh
./xc-project-build -project MyApp.xcodeproj -alltargets clean build
```

For a target build, `clean` removes the entire `build/` directory,
or the directories specified by `SYMROOT`, `OBJROOT` and `CONFIGURATION_BUILD_DIR`.  
For a scheme build, it removes the selected targets' products and intermediate files.

`clean` only removes directories that a build created.  
A build marks them with the file `.xc-project-build-directory`.  
A directory that was there before the build gets no mark, even if it was empty.
If a directory to remove has no mark, or is or contains a file or folder of the project,
`clean` removes nothing and exits with status 65.  
This also applies in the DerivedData directory of a scheme, where Xcode needs no mark.

**Everything in a marked directory is removed**, including files that you put there.  
A copy of a marked directory does not count as marked.  
On macOS, directories that Xcode created count as marked.

Build directories of older versions have no mark. Delete them yourself.  
Files outside of the build directories stay, such as outputs of scripts next to the sources.

Only one build or `clean` can run in an `OBJROOT` at a time.  
A second one stops at once with an error and status 65.
This includes a script phase that builds the same project.  
Set another `OBJROOT` for builds that run at the same time.  
On file systems without `flock()` for directories, such as NFS,
overlapping builds are not detected.

If a compilation fails, other sources can still compile.  
The build skips linking, lists the failed steps on standard error and exits with status 65.
