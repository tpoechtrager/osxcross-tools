# Compatibility and limitations

Development is ongoing.  
The build plans for macOS and iOS devices follow build logs from Xcode.  
The simulators, tvOS, watchOS and visionOS use the same rules.

- **Actions and destinations.**  
  Only `build` and `clean` are supported.  
  You cannot run tests,
  create archives, build for Mac Catalyst or use `-showdestinations`.  
  Destinations select a
  platform and optionally an architecture.  
  Device and simulator names and IDs are unsupported.
- **Languages and resources.**  
  Swift, Metal and `mig` sources (`.defs`) are unsupported.  
  Property lists, `.strings` and `.stringsdict` files are processed. Other resources are copied as-is.  
  You need additional tools to compile
  asset catalogs, `.xib`, `.storyboard` and `.xcstrings` files or Core Data models.
- **Signing.**  
  Provisioning profiles are unsupported.  
  Xcode fails if an entitlement needs one;
  `xc-project-build` signs without it.
- **Host tools.**  
  Build scripts use the host's tools, including `sed` and `ln`.  
  LLVM's `libtool`
  rejects `EXPORTED_SYMBOLS_FILE` and `UNEXPORTED_SYMBOLS_FILE` for static libraries.  
  If `dsymutil` is missing, the build warns and skips dSYM generation.
- **Build steps.**  
  The compiler receives arguments directly and prefix headers via `-include`,
  even with `GCC_PRECOMPILE_PREFIX_HEADER=YES`.  
  The build skips explicit module scans and
  precompilation, SDK stat caches, eager linking stubs and Launch Services registration.  
  `builtin-copy` leaves binaries unstripped.
- **Build metadata.**  
  SDK build numbers come from the installed SDK.  
  To include
  `BuildMachineOSBuild` in `Info.plist`, set `MAC_OS_X_PRODUCT_BUILD_VERSION`.
- **Synchronized folders.**  
  Each build reads these folders from disk.  
  For targets with several
  synchronized folders, files are grouped by folder, so compile and link order can differ
  from Xcode 26.6.
