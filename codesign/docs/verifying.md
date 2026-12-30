# Checking and showing signatures

- [Checking a signature](#checking-a-signature)
- [Checking an app](#checking-an-app)
- [Checking provisioning profiles](#checking-provisioning-profiles)
- [Checking who signed it](#checking-who-signed-it)
- [Showing a signature](#showing-a-signature)

## Checking a signature

```sh
./codesign -v program
```

`-v` prints nothing if the signature is valid. Add more `v` to see more:

| Option | Effect |
|---|---|
| `-v` | Check the signature. |
| `-vv` | Also check the designated requirement, print the result and list the changed files of an app. |
| `-vvv` | Also list the frameworks and plug-ins that are checked. |

If the program was changed after signing, the check fails with status 1:

```text
program: invalid signature (code or signature have been modified)
In architecture: x86_64
```

For a universal binary, all architectures are checked. Use `-a arm64` to select one.

## Checking an app

`codesign` checks the main program, `Info.plist` and all resources of the app.  
With `-vv`, it lists the files that were changed:

```text
Example.app: a sealed resource is missing or invalid
file modified: /path/to/Example.app/Contents/Resources/data.txt
```

These options change what is checked:

| Option | Effect |
|---|---|
| `--deep` | Check frameworks and plug-ins completely. Without it, only their signatures are checked, not their resources. |
| `--strict` | Also check symbolic links and look for Finder information and resource forks. |
| `--strict=symlinks` | Of these two checks, do only the one for symbolic links. |
| `--strict=sideband` | Of these two checks, do only the one for Finder information and resource forks. |
| `--strict=none`, `--no-strict` | Allow files next to `Contents/` and other layouts that are normally refused. |
| `--ignore-resources` | Check only the main program and `Info.plist`. |

For example, check everything before you ship an app:

```sh
./codesign -vv --deep --strict Example.app
```

The names can be shortened, as in `--strict=side`. `s` is `symlinks`.  
Only one name is accepted, not a list.

With `--strict`, a symbolic link must point to a file inside of the app that belongs to the signature,  
or to an existing path in `/System/` or `/Library/`. On Linux, links to `/System/` therefore fail.

Finder information and resource forks are extended attributes.  
With `-v` as in `-vv --strict`, `codesign` also names the file and the attribute:

```text
Example.app: resource fork, Finder information, or similar detritus not allowed
file with invalid attached data: Disallowed xattr user.com.apple.FinderInfo found on /path/to/Example.app/Contents/Resources/data.txt
```

On Linux, `codesign` looks for them with the prefix `user.`, such as `user.com.apple.FinderInfo`.  
On FreeBSD, it looks for `com.apple.FinderInfo` in the `user` namespace.  
It cannot check them on Windows and OpenBSD.

## Checking provisioning profiles

A provisioning profile is a file from Apple in an app. It says which certificates, devices and  
entitlements the app may use. A device refuses an app whose profile does not fit, although its  
signature is valid. `--check-profiles` (extension) checks the profiles as well:

```sh
./codesign -v --check-profiles Example.app
```

It first checks the signature as usual, and then every app, app extension and XPC service in the  
bundle, also a watch app and an App Clip. It prints nothing if all profiles fit. With `-vv`, it  
also shows each profile with its name, type and expiry date. The status is 1 if there is a problem:

```text
Example.app/PlugIns/Share.appex: arm64: the profile "Share" does not include the signing certificate
```

It finds these problems:

- A device app without a profile. A macOS app needs one only for some entitlements.
- A profile that is not signed by Apple, has expired or is for another platform.
- A signing certificate, team, application identifier or entitlement that the profile does not allow.
- Profiles with lists of devices that have no device in common. Watch apps are compared among  
  themselves.
- An App Clip and its app that do not name each other in their entitlements.
- A single program with entitlements that need a profile, because it cannot have one.

A simulator app needs no profile. System extensions are not covered and are reported as an error.  
Apps from the App Store have no profile, so the check fails for them.

A success does not mean that a device will accept the app. Revoked certificates are not found, and  
the second form of the profile (`DER-Encoded-Profile`) is not compared. No particular device is  
checked. The platform names in profiles of tvOS, watchOS and visionOS were never compared with  
profiles from Apple.

`--check-profiles` cannot be used with `--detached` or `--ignore-resources`.

## Checking who signed it

`-v` alone accepts every signer, also an ad hoc signature.  
Use `-R` to require a certain one. The status is 3 if the program does not meet the requirement.

```sh
./codesign -v -R='anchor apple generic and certificate leaf[subject.OU] = "TEAMID1234"' Example.app
```

| Requirement | Meaning |
|---|---|
| `anchor apple` | Signed by Apple itself. |
| `anchor apple generic` | Signed by Apple or with a certificate that Apple issued to a developer. |
| `certificate leaf[subject.OU] = "TEAMID1234"` | Signed by the team with this ID. |
| `certificate root = H"<SHA-1>"` | The chain of certificates ends at this root. |
| `identifier "org.example.App"` | The signature has this identifier. |

`=` in front of the text is needed. Without it, `-R` takes the name of a file with the requirement.

An expired certificate is accepted if it was valid at the time of the timestamp, or if there is no timestamp.  
A signature with the flag `expires` and no timestamp needs a certificate that is valid now.  
The check does not use the network, so it does not notice that a certificate has been revoked.

## Showing a signature

```sh
./codesign -d program
```

| Option | Effect |
|---|---|
| `-dv` | Show the identifier, the format, the flags and the team ID. |
| `-dvv` | Also show the certificates and the time of signing. |
| `-dvvv` | Also show the hashes. |
| `-d --entitlements -` | Show the entitlements. Add `--xml` to get a property list. |
| `-d -r-` | Show the requirements, such as the designated requirement. |
| `-d --extract-certificates` | Write the certificates to `codesign0`, `codesign1` and so on. The first one is the signer's. |
| `-d --deep` | Also list the frameworks, plug-ins and other code in an app as `Nested=<path>`, one level. |
| `-d --file-list -` | List the main program and the file with the hashes of the resources (`CodeResources`). |

`Notarization Ticket=stapled` in the output of `-dvv` only says that the app has a file for the ticket,  
`Contents/CodeResources`. `codesign` does not check the ticket;  
[`stapler validate`](../../stapler/README.md) does.

Use a file name instead of `-` to write the output to a file.  
For a universal binary, `-a arm64` selects an architecture, and `--all-architectures` shows all of them.
