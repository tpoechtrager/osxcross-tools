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

Without them, the build takes a fitting profile if `CODE_SIGN_STYLE` is not `Manual`. It only takes  
a profile whose certificate you have and which allows the entitlements. Of several, it takes the  
newest one. On macOS, it only looks for a profile if an entitlement needs one. If no  
profile fits, the product is signed without one, with a warning.  
`PROVISIONING_PROFILE_REQUIRED=YES` (extension) makes this an error.

With `-destination id=<id>`, the profile must also name that device. A team in the specifier  
(`TEAM/name`) must be `DEVELOPMENT_TEAM`, if that is set.

With a profile, the certificate must be one of the profile's. `Apple Development`,  
`Apple Distribution` and `Developer ID Application`, and Xcode's older names for these, stand for  
any certificate of the profile of that kind. The profile is not used with an ad hoc signature  
(`CODE_SIGN_IDENTITY=-`).

Frameworks and other copied code are signed with this certificate. `OTHER_CODE_SIGN_FLAGS` cannot  
choose another one: options that change the certificate, identifier or entitlements, such as  
`--sign` or `--identifier`, fail the build, and `--deep` does if the product contains code with a  
profile of its own. After signing, the identifier and certificate are checked. A certificate that  
does not exist is an error, also if the product would be signed without a profile.

For a device, the profiles of code that is copied into the product are checked:

- A target of the build that signed an app extension with a profile keeps its signature. It must  
  be of the same team. Another certificate of that team gives a warning.
- A copy with a profile that is signed on copy needs the certificate of the app in that profile.
- An embedded profile must not have expired.
- The app and all its extensions must have a device in common, and so must those for the watch.  
  `-destination id=` counts for the targets of its platform.

A simulator uses no profile, and nothing of this is checked for it.  
[`codesign -v --check-profiles`](../../codesign/docs/verifying.md#checking-provisioning-profiles)  
checks all profiles of a finished app.

## Entitlements

With a profile, the signature gets the application identifier with the prefix of the profile, the  
team identifier and, except on macOS, `get-task-allow` of the profile. `get-task-allow` of the  
entitlements file is kept. The profile must allow all entitlements, or the build fails. No  
capability and no keychain group is added that the project does not ask for.

## Differences from Xcode

- Xcode creates and downloads profiles with automatic signing. Nothing is loaded from Apple.
- Without a fitting profile, Xcode stops with an error. `xc-project-build` warns and signs without  
  one, unless `PROVISIONING_PROFILE_REQUIRED=YES`.
- `OTHER_CODE_SIGN_FLAGS` with `--deep` fails the build if the product contains code with its own  
  profile.
- The names of the platforms in profiles of tvOS, watchOS and visionOS come from documentation and  
  are not confirmed with profiles of Apple.
- The profile is checked against Apple's root certificates, but revocation is not checked. The  
  second copy of its contents in `DER-Encoded-Profile`, which devices use, is not compared.
- This was tested with profiles of a test certificate authority only, not with profiles of Apple,  
  and no app was installed on a device.
