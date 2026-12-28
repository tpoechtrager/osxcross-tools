# Development

- [Tests](#tests)
- [Source layout](#source-layout)
- [Incremental builds](#incremental-builds)
- [Differences from Xcode](#differences-from-xcode)

## Tests

`make check` builds and runs the tests. The [test guide](../tests/README.md) also describes the comparison with Apple's `xcodebuild`.

## Source layout

| Directory | Contents |
|---|---|
| `src/program/` | Command-line options, target selection and actions |
| `src/project/` | Projects, workspaces, schemes and synchronized folders |
| `src/settings/`, `src/build/`, `src/sdk/` | Build settings, `.xcconfig` files, SDKs and platforms |
| `src/graph/` | Target dependencies, build phases and the header maps that they need |
| `src/plan/` | The steps of a build and their command lines |
| `src/package/` | Swift packages: resolving with SwiftPM, manifests, their sandbox and their targets |
| `src/xcframework/` | Reading, using and creating XCFrameworks |
| `src/exec/` | Running the steps in parallel, incremental builds and `clean` |

The readers of property lists (also the OpenStep format of `project.pbxproj`), XML, JSON and header maps are in [common](../../common/README.md).

## Incremental builds

The state of a build is in `<OBJROOT>/XCBuildData/osxcross-build-state.txt`.  
A step runs again if its command changed, an output is missing or an input changed. It also runs again  
if a step that this build does not have wrote an output last, such as the compile of `x.m` for the `x.o` of `x.c`.  
The inputs include the headers in the dependency files of the compiler and the libraries that the linker read.  
Another compiler version builds everything again.

The state also lists the files that each target made in its bundle and of its Swift module. A build removes those  
that no step makes any more. A file counts only from the time when a step made it: one that was there before  
and that a failed build did not replace is left alone.

- A Swift compile that failed or was interrupted loses the build record of the driver (`.priors`).  
  The driver would otherwise keep objects that are only half written.
- The compile step of Swift fails if `swiftc` does not write one of its outputs or the dependency file.
- The results of an [`ibtool`](external-tools.md) are listed in `<step directory>.published`, and only those files are removed.
- `-jobs` is in the arguments of `swiftc`, but does not count as a change.
- A target is signed again if any of its steps ran.
- Copies of embedded frameworks run in every build.
- A script gets copies of its file lists, with settings and relative paths resolved,  
  in `SCRIPT_INPUT_FILE_LIST_<n>` and `SCRIPT_OUTPUT_FILE_LIST_<n>`. A list that does not exist is an error.

The file `.xc-project-build-directory` marks a directory that a build created.  
It contains the device, inode and path, so that a copy of the directory does not count as marked.  
On macOS, the attribute with which Xcode marks its directories counts too.  
`clean` refuses a directory that contains the project, even if it is marked.

The lock on `OBJROOT` uses `flock()` on the directory.  
Where this does not work, for example on NFS, builds run without a lock.

## Differences from Xcode

The steps for macOS and iOS devices follow build logs of Xcode.  
Those for the simulators, tvOS, watchOS and visionOS use the same rules.

- **Deployment targets** below the range that the SDK gives for the platform  
  (`MinimumDeploymentTarget` in `SDKSettings.json`) give a warning, once per target and platform.  
  Xcode 27.3 stops with an error. A target above the range builds without a message.
- **Prefix headers** are passed with `-include`, even with `GCC_PRECOMPILE_PREFIX_HEADER=YES`.
- **Arguments** go directly to the compiler, not through a response file.
- **Skipped steps:** the scan and precompilation of modules, SDK stat caches,  
  eager linking stubs and Launch Services registration, `ValidateEmbeddedBinary` and the  
  generated `Info.plist` part of ExtensionKit extensions.
- **Swift** is one step for each architecture. Xcode runs the jobs of the driver itself, so that a target  
  can start as soon as the modules that it imports are there. Here it starts after the targets that it depends on.  
  Explicitly built modules, constant values, the index store and `-save-temps` are left out.
- **Linker options** that are passed by default or for a setting, such as `-reproducible`,  
  `-no_warn_duplicate_libraries`, `-make_mergeable` and `-add_mergeable_debug_hook`, are left  
  out if the linker does not take them (ld64 711 and 957, `ld64.lld`). A build asks this with  
  `-Wl,-v`, as the link runs: from `SRCROOT`, with `SDKROOT` and with `-B`, `-fuse-ld=`,  
  `--ld-path=`, `-resource-dir` and `-Xarch_<arch>` of `OTHER_LDFLAGS`. Options in an `@` file  
  are not seen. `-dry-run` and `clean` do not ask. `OTHER_LDFLAGS` is passed unchanged.
- **Mergeable libraries:** only a dynamic library gets `-add_mergeable_debug_hook`. Apple's  
  linker refuses it for other products, and Xcode 27.3 passes it to them.
- **Sanitizer libraries** come from the compiler that links, with `-print-file-name` or  
  `-print-resource-dir`, for each architecture. The build fails if one of these compilers has no  
  library for the platform, or if none of the libraries has all the architectures. With  
  `ENABLE_SYSTEM_SANITIZERS=YES` there is no copy of the ASan library, as with Xcode 27.3.  
  A build without the sanitizer removes the library from the bundle; Xcode leaves it there.
- **Host apps of test bundles** are signed again after the bundle is built into them.
- **lex and yacc** are the programs of the host. Without `lex` or `yacc` in `PATH`, `flex` and `bison -y` run.
- **`COPY_PHASE_STRIP`** strips with `strip -D -S`, without the `-no_atom_info` of Apple's `strip`.
- **The Xcode version** in the settings, `-version` and `Info.plist` files is 27.3 (27C47),  
  whatever Xcode is installed.
- **SDK build numbers** come from the installed SDK.
- **`BuildMachineOSBuild`** is only written into `Info.plist` if `MAC_OS_X_PRODUCT_BUILD_VERSION` is set.
- **Synchronized folders:** with several folders in a target, the files are grouped by folder.  
  The order in which they are compiled and linked can differ from Xcode 26.6.
- **A second build in the same `OBJROOT`** stops at once.  
  Xcode waits five seconds, and it does not stop a `clean` during a build.
- **`clean`** checks all directories before it deletes the first one.
