# Pick an SDK

[env.sh](../../env.sh) selects the newest SDK for the platform whose libSystem stub lists the requested
architecture.  
Set `EMU_SDK_DIR=<dir>` to search another directory.  
To pin an SDK, point it at a directory containing just that SDK.  
Use `CLANG_DIR=<dir>` to select the LLVM bin directory.

| `EMU_ARCH` | Default target | Example SDK | Default Unicorn CPU |
|---|---|---|---|
| `armv6` | iOS | `iPhoneOS4.2.sdk` | `1176` |
| `armv7` (default) | iOS | `iPhoneOS11.4.sdk` | `a8` |
| `armv7s` | iOS | `iPhoneOS11.4.sdk` | `a15` |
| `armv7k` | watchOS | `WatchOS27.3.sdk` | `a7` |
| `arm64_32` | watchOS | `WatchOS27.3.sdk` | `max` |
| `arm64` | iOS and iPadOS | `iPhoneOS27.3.sdk` | `max` |
| `arm64e` | macOS | `MacOSX27.3.sdk` | `max` |
| `x86_64` | iOS Simulator | `iPhoneSimulator27.2.sdk` | `haswell` |
| `i386` | macOS | `MacOSX10.12.sdk` | `penryn` |

For `armv6` you need an iPhoneOS SDK older than 6.0.  
For `armv7` and `armv7s` use one older than 16.0.  
For `i386` you need a MacOSX SDK of 10.13 or older.  
`i386` runs for macOS only.  
The runtime for `arm64e` exists for macOS only (see [`arm64e`](../development/architectures.md#arm64e-and-pointer-authentication)).  
`arm64_32` runs `AArch64` instructions with 32-bit pointers.  
The loader keeps its mappings below 4 GB.

On `arm64` and `x86_64`, set `EMU_PLATFORM` to build for another platform.  
`x86_64` supports the simulators, Mac Catalyst and macOS.  
Both Mac targets use the MacOSX SDK.

| Platform | Device | Simulator |
|---|---|---|
| iOS | `ios` | `ios-sim` |
| tvOS | `tvos` | `tvos-sim` |
| watchOS | `watchos` | `watchos-sim` |
| visionOS | `xros` | `xros-sim` |
| Mac Catalyst | `macabi` | |
| macOS | `macos` | |

To build and test the `arm64` macOS runtime on Linux, run these commands in a subshell so the
settings don't carry over to the next test.

```sh
(
  export EMU_ARCH=arm64 EMU_PLATFORM=macos
  src/macho-runtime/build.sh && EMU_RUN=macho-run tests/selftest.sh -v
)
```
