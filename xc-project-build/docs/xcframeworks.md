# XCFrameworks

An XCFramework holds a library or framework for several platforms.  
`xc-project-build` creates them.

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
`-allow-internal-distribution` is accepted and has no effect.
