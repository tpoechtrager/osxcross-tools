# Signing

- [Certificates](#certificates)
- [Provisioning profiles](#provisioning-profiles)
- [Entitlements](#entitlements)
- [Differences from Xcode](#differences-from-xcode)

## Certificates

`CODE_SIGN_IDENTITY` names the certificate, and `DEVELOPMENT_TEAM` the team.  
`codesign` signs with it, so first make it  
[available to codesign](../../codesign/docs/identities.md#making-a-certificate-available-to-all-builds).

## Provisioning profiles

An app, app extension or XPC service for a device can embed a provisioning profile.  
Download the profile from Apple's developer website. `xc-project-build` searches these places:

- the files and directories of `-provisioningProfilePath <path>` (extension, you can repeat it)
- those of `OSXCROSS_TOOLS_XC_PROJECT_BUILD_PROVISIONING_PROFILES`, separated by `:` (extension)
- `~/.config/osxcross/provisioning-profiles` (extension), or the same below `XDG_CONFIG_HOME`
- `~/Library/Developer/Xcode/UserData/Provisioning Profiles` and
  `~/Library/MobileDevice/Provisioning Profiles`

```sh
./xc-project-build -project MyApp.xcodeproj -scheme MyApp -destination 'generic/platform=iOS' \
  CODE_SIGN_IDENTITY="Apple Development" DEVELOPMENT_TEAM=TEAMID1234 \
  -provisioningProfilePath MyApp.mobileprovision
```

A profile must be signed by Apple, not have expired, and fit the platform, the team and the bundle  
identifier. `PROVISIONING_PROFILE_SPECIFIER` (name or UUID) or `PROVISIONING_PROFILE` (UUID)  
chooses one. A profile that these settings name must exist and fit, or the build fails.

Without them, the build takes a fitting profile if `CODE_SIGN_STYLE` is not `Manual`. Of several,  
it takes the newest one. On macOS, it only looks for a profile if an entitlement needs one. If no  
profile fits, the product is signed without one, with a warning.  
`PROVISIONING_PROFILE_REQUIRED=YES` (extension) makes this an error.

With a profile, the certificate must be one of the profile's. `Apple Development`,  
`Apple Distribution` and `Developer ID Application`, and Xcode's older names for these, stand for  
any certificate of the profile of that kind. The profile is not used with an ad hoc signature  
(`CODE_SIGN_IDENTITY=-`).

## Entitlements

With a profile, the signature gets the application identifier with the prefix of the profile, the  
team identifier and, except on macOS, `get-task-allow` of the profile. `get-task-allow` of the  
entitlements file is kept. The profile must allow all entitlements, or the build fails. No  
capability and no keychain group is added that the project does not ask for.

## Differences from Xcode

- Xcode creates and downloads profiles with automatic signing. Nothing is loaded from Apple.
- Without a fitting profile, Xcode stops with an error. `xc-project-build` warns and signs without  
  one, unless `PROVISIONING_PROFILE_REQUIRED=YES`.
- A copy of an app extension with its own profile is not signed again with the certificate of the  
  app.
- The profile is checked against Apple's root certificates, but revocation is not checked. The  
  second copy of its contents in `DER-Encoded-Profile`, which devices use, is not compared.
- This was tested with profiles of a test certificate authority only, not with profiles of Apple,  
  and no app was installed on a device.
