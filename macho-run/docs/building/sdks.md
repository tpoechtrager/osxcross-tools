# Pick an SDK

Put your SDKs in `sdks/`, extracted or as a tarball.  
For each platform, the build uses the newest SDK that supports the architecture.

`make` builds a runtime for every combination in this table whose SDK it finds.

| Platform | SDK | Architectures |
|---|---|---|
| macOS | `MacOSX` | `arm64`, `arm64e`, `x86_64`, `i386` |
| Mac Catalyst | `MacOSX` | `arm64`, `x86_64` |
| iOS and iPadOS | `iPhoneOS` | `arm64`, `armv7s`, `armv7`, `armv6` |
| iOS Simulator | `iPhoneSimulator` | `arm64`, `x86_64` |
| tvOS | `AppleTVOS` | `arm64` |
| tvOS Simulator | `AppleTVSimulator` | `arm64`, `x86_64` |
| watchOS | `WatchOS` | `arm64`, `arm64_32`, `armv7k` |
| watchOS Simulator | `WatchSimulator` | `arm64`, `x86_64` |
| visionOS | `XROS` | `arm64` |
| visionOS Simulator | `XRSimulator` | `arm64`, `x86_64` |

Newer SDKs lack the old 32-bit architectures:

- `i386` needs a MacOSX SDK of 10.13 or older.
- `armv7` and `armv7s` need an iPhoneOS SDK older than 16.0.
- `armv6` needs an iPhoneOS SDK older than 6.0.
