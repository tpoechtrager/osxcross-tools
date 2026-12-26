# SDKs

The build needs an SDK for each platform whose programs you want to run.

- [Where to get an SDK](#where-to-get-an-sdk)
- [Adding an SDK](#adding-an-sdk)
- [Platforms and architectures](#platforms-and-architectures)
- [Old 32-bit architectures](#old-32-bit-architectures)

## Where to get an SDK

| Programs for | SDK |
|---|---|
| macOS | the [OSXCross Open SDK](https://github.com/tpoechtrager/osxcross-open-sdk), or Apple's SDK from Xcode or the Command Line Tools |
| other platforms, such as iOS | the SDK from Xcode |

[xc-sdk-gen](../../../xc-sdk-gen/README.md) extracts the SDKs from Xcode and the Command Line Tools on Linux.

The Open SDK comes in two versions:

- `MacOSX26.5-open-sdk-*.tar.xz` for `x86_64` and `arm64`
- `MacOSX10.13-open-core-sdk-*.tar.xz` for `i386`

## Adding an SDK

Copy the SDK into `sdks/`. These forms work:

- a directory, for example `sdks/MacOSX27.3.sdk`
- a symlink to a directory
- an archive (`.tar.xz`, `.tar.gz`, `.tar.bz2`, `.tar.zst`, `.tar` or `.zip`), such as a package made for OSXCross

`make` unpacks archives in `sdks/`. If you replace an archive, it unpacks the new one.  
It never changes a directory or symlink that you put there yourself.

If there are several SDKs for a platform, the build uses the newest one that supports the architecture.

## Platforms and architectures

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

## Old 32-bit architectures

Newer SDKs no longer support these architectures. You can keep an old and a new SDK in `sdks/` at the same time.

| Architecture | Newest SDK that supports it |
|---|---|
| `i386` | macOS 10.13 |
| `armv7`, `armv7s` | the last iPhoneOS SDK before 16.0 |
| `armv6` | the last iPhoneOS SDK before 6.0 |
