# iOS and other platforms

- [Choosing a platform](#choosing-a-platform)
- [Mac Catalyst](#mac-catalyst)
- [Signing](#signing)

## Choosing a platform

OSXCross needs an SDK for the platform. `xcrun --sdk iphoneos --show-sdk-path` prints its path if it has one.  
The commands of a build get `SDKROOT` with the SDK of their target, so that `xcrun` runs the compiler  
for its platform.

With a scheme, choose the platform with `-destination`.  
These commands build a sample app for the iOS Simulator and for devices:

```sh
app=tests/projects/ios-app/ios-app.xcodeproj
./xc-project-build -project "$app" -scheme ios-app -derivedDataPath DerivedData \
  -destination 'generic/platform=iOS Simulator'
./xc-project-build -project "$app" -scheme ios-app -derivedDataPath DerivedData \
  -destination 'generic/platform=iOS'
```

The apps are in `DerivedData/Build/Products/`, in `Debug-iphonesimulator/` and `Debug-iphoneos/`.

| Platform | Device or Mac | Simulator |
|---|---|---|
| macOS | `macOS` | |
| iOS | `iOS` | `iOS Simulator` |
| tvOS | `tvOS` | `tvOS Simulator` |
| watchOS | `watchOS` | `watchOS Simulator` |
| visionOS | `visionOS` | `visionOS Simulator` |

Add `,arch=arm64` to build for only one architecture. If `ARCHS` does not contain it, all of `ARCHS` are built.  
You cannot choose a certain device or simulator: `name=`, `id=` and `OS=` have no effect.

With `-target`, use `-sdk` instead, for example `-sdk iphoneos` or `-sdk iphonesimulator`.  
You can also pass the path of an SDK.

## Mac Catalyst

An iOS target with `SUPPORTS_MACCATALYST = YES` also builds for the Mac. As with Xcode, `YES` is  
the default for libraries, frameworks, tools, bundles, XPC services and test bundles, not for apps  
and app extensions:

```sh
./xc-project-build -project MyApp.xcodeproj -scheme MyApp -derivedDataPath DerivedData \
  -destination 'generic/platform=macOS,variant=Mac Catalyst'
```

It needs Clang 9 or later and a macOS SDK with `System/iOSSupport` and the Mac Catalyst versions in  
its `SDKSettings`, which the SDK from Xcode has.  
The products are in `DerivedData/Build/Products/Debug-maccatalyst/`.  
The minimum macOS version follows from `IPHONEOS_DEPLOYMENT_TARGET`;  
`MACOSX_DEPLOYMENT_TARGET` has no effect.

As with Xcode, such a project builds for Mac Catalyst if you give `-scheme` and no `-destination`,  
or `platform=macOS`, and it has no native macOS destination. With several targets in a scheme, the  
program that the scheme runs decides. Without one, a target of the scheme that builds natively for  
macOS goes first.  
With such a target in the scheme, `platform=macOS` leaves an iOS app without Mac Catalyst an iOS  
app.  
`archive` and `install` without `-destination` build such a project for iOS; add  
`-destination 'generic/platform=macOS'` for Mac Catalyst.  
A dependency that does not support Mac Catalyst is built for iOS, with a warning.

As with Xcode, the products have the hardened runtime. A program that is signed ad hoc then cannot  
load the frameworks of the project. Add `ENABLE_HARDENED_RUNTIME=NO` to run it.

## Programs of Apple's

Some products have no code of their own. Xcode gives them a program of Apple's, which  
`xc-project-build` copies from the place that the setting names. It does not come with a  
replacement and downloads nothing. If the file is missing, the build stops and names the setting  
and the path.

| Product type | Setting | Default | Where Xcode has the file |
|---|---|---|---|
| iMessage app | `MESSAGES_APPLICATION_PRODUCT_BINARY_SOURCE_PATH` | `$(PLATFORM_DIR)/Library/Application Support/MessagesApplicationStub/MessagesApplicationStub` | in `iPhoneOS.platform` |
| watchOS 2 watch app | `PRODUCT_BINARY_SOURCE_PATH` | `$(SDKROOT)/Library/Application Support/WatchKit/WK` | in the watchOS SDK |
| iOS container of a watch-only app | `PRODUCT_BINARY_SOURCE_PATH` | `$(PLATFORM_DIR)/Library/Application Support/MessagesApplicationStub/MessagesApplicationStub` | in `iPhoneOS.platform` |

`PLATFORM_DIR` is only set for an SDK that lies in the folder layout of Xcode. With another SDK,  
set the setting to a copy of the file. The container also takes the icons in  
`MessagesApplicationStub.xcassets` next to its program. Without them they are left out with a  
warning.

## Signing

| Platform | Default |
|---|---|
| macOS and simulators | An ad hoc signature, which needs no certificate. |
| Devices | A certificate and a development team are required. |

The settings of the project can differ. The sample app above, for example, turns signing off.

Add `CODE_SIGNING_ALLOWED=NO` to build without a signature.  
To sign with a certificate, first make it [available to codesign](../../codesign/docs/identities.md#making-a-certificate-available-to-all-builds).  
Then pass its name and the ID of your team:

```sh
./xc-project-build -project MyApp.xcodeproj -scheme MyApp -destination 'generic/platform=iOS' \
  CODE_SIGN_IDENTITY="Apple Development" DEVELOPMENT_TEAM=TEAMID1234
```

An app for a device can also embed a [provisioning profile](signing.md#provisioning-profiles).
