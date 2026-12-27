# XCFrameworks

An XCFramework holds a library or framework for several platforms.  
`xc-project-build` builds with them and creates them.

## Building with XCFrameworks

Add the XCFramework to the frameworks or embed phase of a target, as in Xcode.  
The build takes the library for the platform and variant (such as the iOS simulator) of the target.

- The library or framework is copied into the directory of the products, its headers into `include/`  
  there, and its debug symbols next to it. The `.swiftmodule` directories next to a library are  
  copied with it, so that Swift targets can import it.
- After an update of the XCFramework, the build removes the module files that it copied before and  
  that are gone. Other files in these directories stay.
- The build stops if a `.swiftmodule` directory would be filled by an XCFramework and by another  
  XCFramework or target.
- Nothing is written or removed through a link below the directory of the products: the build stops.  
  A module or headers directory that is a link in the XCFramework is copied as a directory (extension).
- Frameworks and dynamic libraries in an embed phase go into the app and are signed there.
- Without a library for the platform, the build stops with an error.
- A library without one of the architectures of the build gives a note.  
  The linker then decides whether it can use it.

## Creating an XCFramework

```sh
xc-project-build -create-xcframework \
  -library macos/libGreet.a -headers include \
  -library ios/libGreet.a -headers include \
  -output Greet.xcframework
```

`-framework <path>` takes a framework instead of a library.  
`-headers <path>` follows the `-library` that it belongs to.  
`-debug-symbols <path>` (a `.dSYM`) follows the `-framework` or `-library` that it belongs to.  
As with Apple's `xcodebuild`, its path must be absolute.

The platform, variant and architectures come from the binaries.  
Each platform and variant can be there only once; combine architectures with `lipo` first.

`-archive` and `.bcsymbolmap` files are not supported.

## Swift modules

A Swift framework must be built with [`BUILD_LIBRARY_FOR_DISTRIBUTION=YES`](swift.md#module-interfaces).  
Without a `.swiftinterface` file in its `.swiftmodule` directories, it is refused.  
For a library, the directory `<name>.swiftmodule` next to `lib<name>.a` or `lib<name>.dylib` is taken along.

The binary `.swiftmodule` files are left out of both, as only one compiler version can read them.  
`-allow-internal-distribution` keeps them and takes frameworks without interfaces.  
A framework whose `Modules` or module directory is a link out of the framework is refused  
(extension), as removing the binary files through it could change files that are not in the output.
