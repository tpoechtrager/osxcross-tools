# Exporting

- [Exporting an archive](#exporting-an-archive)
- [Export options](#export-options)
- [Differences from Xcode](#differences-from-xcode)

## Exporting an archive

`-exportArchive` signs a copy of the app of an [archive](installing.md#archive) again, for  
distribution. The archive is not changed. For an app for a device, it writes an `.ipa`, for a macOS  
app a `.app` or an installer package.

```sh
./xc-project-build -exportArchive -archivePath MyApp.xcarchive -exportPath export \
  -exportOptionsPlist options.plist -provisioningProfilePath MyApp.mobileprovision
```

`options.plist` names the method, and the profile of the app and of each app extension, by bundle  
identifier:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
  <key>method</key>
  <string>release-testing</string>
  <key>provisioningProfiles</key>
  <dict>
    <key>com.example.myapp</key>
    <string>My Ad Hoc Profile</string>
  </dict>
</dict>
</plist>
```

All code is signed with one certificate, of the kind that the method needs, which every profile  
must have. The app and its extensions need a device in common. The methods for the App Store need  
profiles with an explicit App ID, not a wildcard. An archive whose `Info.plist` names another app  
or team than its app is an error; `teamID` chooses a team.

Of several profiles of one name, the export takes the newest one that fits. The app is chosen first,  
then each extension; not all combinations are tried. Name profiles by UUID if this picks the wrong  
ones.

The archive must not change while it is exported. The export checks it before it copies it, and does  
not defend against changes in between.

The profiles are searched in the same places as for a [build](signing.md#provisioning-profiles).  
Unlike a build, the export does not pick a profile by itself.

On macOS, only `app-store-connect` and `validation` always need a profile for the app. The other  
methods need one only for entitlements that a profile has to allow. For these two methods, the  
export makes the package with `productbuild`. Build [productbuild](../../productbuild/README.md) and  
put it in your `PATH`, or set `PRODUCTBUILD` (extension) to its location.

The export directory gets these files:

| File | Content |
|---|---|
| `MyApp.ipa` | the signed app of iOS, tvOS, watchOS and visionOS |
| `MyApp.app` | the signed macOS app |
| `MyApp.pkg` | the installer package, for `app-store-connect` and `validation` on macOS |
| `DistributionSummary.plist` | certificate, profile, team and versions of what was signed |
| `ExportOptions.plist` | the options as they were used |
| `manifest.plist` | with the `manifest` option, for installing from a web server |

With the method `mac-application`, the directory gets only the app.

Files and apps of these names are replaced, other files stay. If the export fails, the directory is not  
changed.

### App Clips

An App Clip is a small part of an iOS app that can be used without installing the app. It is built  
into `AppClips/` of the app and has its own profile. The export signs it like an app extension and  
then checks that the two name each other. Each of these entitlements needs exactly one entry, and  
the profile of the export must list it:

| Entitlement | Of | Value |
|---|---|---|
| `com.apple.developer.parent-application-identifiers` | the App Clip | `$(AppIdentifierPrefix)` and the bundle identifier of the app |
| `com.apple.developer.associated-appclip-app-identifiers` | the app | `$(AppIdentifierPrefix)` and the bundle identifier of the App Clip |

Put both into the entitlements files of the targets. Xcode may add the second one when it archives,  
which `xc-project-build` does not do. These rules follow Apple's documentation and were not tried  
with profiles from Apple.

### iMessage apps and watch apps of watchOS 2

For `app-store-connect` and `validation`, the `.ipa` also gets the folders  
`MessagesApplicationSupport/` and `WatchKitSupport2/` of the archive, which hold programs of  
Apple's. The folder `_WatchKitStub` of a watch app of watchOS 2 keeps such a program too, which is  
not signed again. All this follows what is known about Xcode. It was not compared with an export  
of Xcode and nothing was sent to the App Store.

## Export options

| Key | Value |
|---|---|
| `method` | `debugging` (default), `app-store-connect` or `validation`. Not on macOS: `release-testing` and `enterprise`. Only on macOS: `developer-id` and `mac-application`. The older names `development`, `ad-hoc` and `app-store` work too. |
| `provisioningProfiles` | the profile (name or UUID) by bundle identifier or by the path below `Products/` |
| `signingCertificate` | the certificate, as for `CODE_SIGN_IDENTITY`. The default fits the method. `-` (ad hoc) only works with `debugging`, `release-testing` and `mac-application`. |
| `installerSigningCertificate` | the certificate of the package. The default is the Mac installer certificate. It must be of the team. |
| `teamID` | the team, instead of the one of the archive |
| `iCloudContainerEnvironment` | `Development` or `Production` |
| `stripSwiftSymbols` | remove the symbols of embedded Swift libraries (default) |
| `manifest` | `appURL`, `displayImageURL` and `fullSizeImageURL` |

A `developer-id` signature gets a timestamp from Apple, unless  
`OSXCROSS_TOOLS_XC_PROJECT_BUILD_TIMESTAMP=none` (extension) is set or `OTHER_CODE_SIGN_FLAGS` has  
`--timestamp=none`. The export does not notarize the app.

`codesign` is found as for a build, see `CODESIGN`. `OTHER_CODE_SIGN_FLAGS` on the command line can  
name a keychain with `--keychain`.

## Differences from Xcode

- Signing is manual only: `signingStyle` `automatic`, `destination` `upload` and `thinning` are  
  errors. Nothing is sent to or loaded from Apple.
- No `Packaging.log`, `Symbols/` or `SwiftSupport/` is written, and the symbols are not uploaded.  
  An app with embedded Swift libraries cannot be exported for the App Store.
- The `.plist` files beside the app have fewer keys than Xcode's.
- This was tested with profiles and certificates of a test certificate authority only, not with  
  Apple's, and nothing was installed on a device or sent to the App Store.
