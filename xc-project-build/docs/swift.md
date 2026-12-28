# Swift

- [Requirements](#requirements)
- [Targets](#targets)
- [Packages](#packages)
- [The sandbox for Package.swift](#the-sandbox-for-packageswift)
- [Swift with other languages](#swift-with-other-languages)
- [Modules](#modules)
- [Module interfaces](#module-interfaces)
- [Linking](#linking)
- [Libraries of the Swift runtime](#libraries-of-the-swift-runtime)
- [Settings without an effect](#settings-without-an-effect)
- [Building again](#building-again)
- [Macros of SwiftUI](#macros-of-swiftui)
- [What stops the build](#what-stops-the-build)

## Requirements

`xcrun --sdk macosx swiftc --version` must find a Swift compiler, and it must be able to read the Swift modules of the SDK.  
Without one, the build of a target with Swift sources stops with an error. Other targets need no Swift compiler.

To use a certain compiler, pass the build setting `SWIFT_EXEC=<path>`.  
`SWIFT_VERSION` must be set to 4.0, 4.2, 5.0 or 6.0, as with Xcode.

## Targets

Programs, dynamic and static libraries, frameworks, bundles and apps can be built for macOS, iOS  
and the iOS Simulator. Other platforms were not tried. Objective-C targets can use and link them.  
Debug builds compile only the affected files again. Release builds compile the whole module, as the project sets it.

The programs use the Swift libraries of the system. The deployment target must be macOS 10.14.4 or iOS 12.2  
or later, and macOS 12 or iOS 15 or later for code with `async`.  
For an older one, the build stops before it compiles anything, unless the compiler has the files  
that it needs for those systems, as Apple's does.

## Packages

The Swift packages of a project are built with it: local packages, remote packages from a git  
repository, and the packages that they depend on. Xcode's `Package.resolved` of the project or  
workspace is used and updated.

`swift package` of the Swift toolchain resolves the packages and reads their manifests. It is the  
`swift` next to `SWIFT_EXEC`, or the one that `xcrun -f swift` finds. Without one, the packages are  
left out with a warning. `git` fetches the repositories and never asks for a password.

`Package.swift` is a program, and resolving runs it, in [a sandbox](#the-sandbox-for-packageswift).  
`clean` with a scheme does this too, to find the products of the packages, but keeps the resolved versions.

Their targets are built as targets of the project, with its configuration, platform and  
architectures. As with Xcode, a configuration with `debug` in its name builds them for debugging,  
every other one for release. The package products are in the products directory: libraries as `lib<Target>.a`,  
dynamic products as frameworks in `PackageFrameworks`, and resources as `<Package>_<Target>.bundle`,  
which `Bundle.module` finds. A dynamic product is embedded into an app only if the project has an  
*Embed Frameworks* phase with it, as with Xcode. A binary target is used as an  
[XCFramework](status.md#projects-and-packages).

Not supported:

- Macros and build tool plugins.
- C++ interoperability of Swift targets.
- Packages from a package registry.
- Versioned Core Data models in the resources of a package.
- `Bundle.module` for C and Objective-C targets (a warning).
- Importing a Swift target of a package into Objective-C.
- `-list` and `-showBuildSettings` do not resolve the packages.

## The sandbox for Package.swift

On macOS, SwiftPM runs each `Package.swift` in its own sandbox. On Linux it has none, so  
`xc-project-build` puts the program and its compiler into one. There, a `Package.swift`

- reads only its package directory, the Swift toolchain and system directories such as `/usr`,
- writes only into an empty `/tmp` of its own,
- has no network and sees no other processes,
- gets none of your environment variables except `LD_LIBRARY_PATH`. `HOME` is its `/tmp`.

Processes that it leaves behind are ended. While SwiftPM chooses a version, it also runs manifests that are  
not checked out yet. These see no package directory, as without the sandbox.

The sandbox needs Linux 5.12 or later on `x86_64` or `arm64`, and user namespaces for normal users.  
Some systems forbid them, such as Ubuntu 24.04 in its default settings and many containers.  
There, and on FreeBSD and OpenBSD, resolving stops with an error.  
`-IDEPackageSupportDisableManifestSandbox=YES`, as with Xcode, runs `Package.swift` without a sandbox.  
It can then read and write whatever you can.

**The sandbox does not make a package safe to build.** It does not cover:

- SwiftPM itself and `git`, which need the network and your home directory. The package chooses the  
  addresses of its dependencies and binary targets, so it can make them contact any server.
- What the manifest says: the sources, compiler flags and binary targets of the package are used in the build.
- Build script phases of the project, which run without a sandbox.
- The product, when you run it.
- Memory and processor time, which are not limited.
- Everything in the package directory, which the manifest can read. For a package at the top of your  
  project, that is the whole project with its `.git` directory. The manifest cannot send it anywhere itself, but  
  its result can contain it, for example in the address of a dependency.

A package directory that is your home directory or contains it is an error.

## Swift with other languages

A target can have C, C++, Objective-C and Objective-C++ sources next to the Swift ones, as with Xcode:

- In a framework, the Swift code sees the public Objective-C headers. It needs `DEFINES_MODULE=YES` and  
  an umbrella header `<module>.h` or a module map (`MODULEMAP_FILE`).
- In other targets, it sees the headers that the bridging header includes (`SWIFT_OBJC_BRIDGING_HEADER=<header>`).
- The other sources include the Objective-C interface of the Swift code: `<Name/Name-Swift.h>` in a framework,  
  `"Name-Swift.h"` elsewhere.

A script phase that writes a header for the Swift code or the module map must stand before Compile Sources  
and declare the file as an output.

## Modules

A target can import the module of another target if it depends on it. The module is written to these places:

| Target | Module |
|---|---|
| Framework | `<name>.framework/Modules/<module>.swiftmodule/` |
| Others | `<module>.swiftmodule/` next to the product |

This also works for a target of another project, even if that project has its own `build/` directory (extension).  
Xcode finds the module there only if both projects build into the same directory.

A framework with `DEFINES_MODULE=YES` and no umbrella header gets a module map for the Objective-C header  
of its Swift code, so that Objective-C code can import it, as with Xcode.

`install` puts no module of a library into `DSTROOT`, and `installhdrs` compiles nothing, so it installs  
the module map of such a framework without the header that the map names, as Xcode does.

If a module gets another name, or is no longer built for an architecture, the next build removes the old files.

## Module interfaces

A module (`.swiftmodule`) can only be read by the compiler version that wrote it.  
With `BUILD_LIBRARY_FOR_DISTRIBUTION=YES`, a target is compiled with library evolution and also writes  
`<triple>.swiftinterface` and `<triple>.private.swiftinterface` beside the module, which other versions  
can read. The compiler checks both in the same run. `SWIFT_ENABLE_LIBRARY_EVOLUTION` and  
`SWIFT_EMIT_MODULE_INTERFACE` set the two halves on their own, as in Xcode.

## Linking

The link of a target with Swift sources has the runpath `/usr/lib/swift`, the library directories of the  
Swift runtime and the module of the target for the debugger, as with Xcode.

A target without Swift sources gets the library directories if its link takes a static library with  
Swift objects for that architecture (extension), one of this build or one from elsewhere.  
The libraries are those that the linker selects from the arguments of the link.  
Xcode needs no directories there, as Apple's linker finds the Swift runtime itself.

## Libraries of the Swift runtime

The products use the Swift libraries of the system, and none are embedded, also with  
`ALWAYS_EMBED_SWIFT_STANDARD_LIBRARIES=YES`. A link that takes Swift objects warns if its product  
loads a library of Swift from `@rpath`. Code with `async` does that below macOS 12 and iOS 15:  
`libswift_Concurrency.dylib` is then expected in the product, and Swift toolchains for Linux do not have it.

## Settings without an effect

These settings give a warning and are not passed to the compiler:  
`SWIFT_WARNINGS_AS_ERRORS_GROUPS`, `SWIFT_WARNINGS_AS_WARNINGS_GROUPS`, `SWIFT_SKIP_AUTOLINKING_*`,  
`SWIFT_MODULES_AUTOLINK=NO`, `SWIFT_OMIT_FRAME_POINTERS`, `SWIFT_ENABLE_OPAQUE_TYPE_ERASURE`,  
`SWIFT_ENABLE_EMBEDDED`, `SWIFT_LIBFUZZER` and `SWIFT_ENABLE_PREFIX_MAPPING`.

`ENABLE_DEBUG_DYLIB=YES` in a project gives a warning, and the executable is built as with `NO`.  
The debug dylib of Xcode serves its previews.

## Building again

Run the same command again after a change. A module that changed builds the targets that import it again.  
After an error, the next build compiles all Swift files of the target.

## Macros of SwiftUI

Some macros need a compiler plugin that Apple ships only with Xcode, not with the SDK or the  
Swift toolchain. A target that uses one fails to compile, with a line that names the missing plugin:

| Macro | Plugin | Needed with |
|---|---|---|
| `@State` | `SwiftUIMacros` | SDKs of version 27; in version 26 it is no macro |
| `@Entry`, `@Animatable` | `SwiftUIMacros` | SDKs of version 26 and 27 |
| `#Preview`, `@Previewable` | `PreviewsMacros` | SDKs of version 26 and 27 |

This includes the packages of a project. `@Observable` and `#Predicate` work, their plugins are part of the  
Swift toolchain. To build an app with `@State`, use an SDK of version 26.

## What stops the build

These targets stop the build with an error before anything is compiled:

- A framework with `SWIFT_OBJC_BRIDGING_HEADER`, as with Xcode.
- A script phase after Compile Sources that writes the module map or a header which the Swift code imports.
- A framework with Objective-C headers whose `SWIFT_MODULE_NAME` is not its `PRODUCT_MODULE_NAME`, as with Xcode.
- A header of the framework or an output of a script with the path of the generated `Name-Swift.h`, as with Xcode.
- Two targets that write the module of the same name for the same architecture into one products directory, as with Xcode.
- Swift for Mac Catalyst.
- Sanitizers, macros and C++ interoperability.
