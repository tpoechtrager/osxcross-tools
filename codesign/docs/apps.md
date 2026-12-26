# Signing apps

- [Signing everything at once](#signing-everything-at-once)
- [Signing the parts one by one](#signing-the-parts-one-by-one)
- [Frameworks with several versions](#frameworks-with-several-versions)
- [Entitlements](#entitlements)
- [Hardened runtime](#hardened-runtime)
- [The identifier](#the-identifier)
- [Signing again](#signing-again)
- [Trying a command first](#trying-a-command-first)
- [If signing fails](#if-signing-fails)

The examples use an ad hoc signature (`-s -`).  
To sign with a certificate, replace the dash as described in [Signing with a certificate](identities.md).

## Signing everything at once

An app can contain other code, such as frameworks, plug-ins and helper programs.  
`--deep` signs this code first and then the app:

```sh
./codesign --deep -s - Example.app
```

Apple has deprecated `--deep` for signing since macOS 13, and its tool still takes it.  
It signs all code with the same options, and it only finds code in the usual places.  
For anything else, [sign the parts one by one](#signing-the-parts-one-by-one).

You can pass the app directory or its main program. Both sign the whole app.  
Any other program in the app is signed alone.

## Signing the parts one by one

Sign the parts separately if they need different options, for example their own entitlements.  
Start with the innermost part and sign the app last:

```sh
./codesign -s - Example.app/Contents/Frameworks/Example.framework
./codesign -s - --entitlements helper.plist Example.app/Contents/MacOS/helper
./codesign -s - --entitlements app.plist Example.app
```

Without `--deep`, every file in these places needs a signature before you sign the app:

- `Contents/MacOS/` and `Contents/Frameworks/`
- directly in `Contents/`
- at the top of a framework version, such as `Example.framework/Versions/A/`

This includes scripts and text files. Move ordinary data to `Contents/Resources/`.  
If a signature is missing, the error names the file:

```text
Example.app: code object is not signed at all
In subcomponent: Example.app/Contents/Frameworks/libexample.dylib
```

## Frameworks with several versions

`codesign` signs the current version of a framework.  
Use `--bundle-version` to sign another one:

```sh
./codesign -s - --bundle-version B Example.framework
```

## Entitlements

Write the entitlements into an XML property list and pass it with `--entitlements`:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>com.apple.security.cs.allow-jit</key>
    <true/>
</dict>
</plist>
```

```sh
./codesign -s - --entitlements app.plist program
./codesign -d --entitlements - program
```

The second command shows the entitlements of the signed program.

The file must not contain the same key twice, CDATA, numeric references such as `&#65;`,  
comments inside of values or Windows line endings.

## Hardened runtime

Notarized software needs the hardened runtime. Turn it on with `-o runtime`:

```sh
./codesign -s "Developer ID Application" -o runtime Example.app
```

See [`-o`](options.md#signing) for the other flags.

## The identifier

Every signature contains an identifier. For an app, it is `CFBundleIdentifier` from `Info.plist`.  
Use `-i` to choose another one:

```sh
./codesign -s - -i org.example.program program
```

If an app has no `CFBundleIdentifier`, `codesign` uses `CFBundleName` or the name of the directory.

## Signing again

Use `-f` to replace a signature. The new signature does not keep the entitlements of the old one.  
`--preserve-metadata` keeps them:

```sh
./codesign -f -s - --preserve-metadata=entitlements,flags Example.app
```

It accepts `identifier`, `entitlements`, `requirements`, `resource-rules`, `flags`, `runtime`,  
`launch-constraints` and `library-constraints`. Without a list, it keeps all of them.  
`resource-rules` has no effect.

A name may be shortened. The first name in the order above that starts with it is meant,  
so `r` is `requirements` and `l` is `launch-constraints`. An empty list keeps the identifier.

To remove the signature instead, run

```sh
./codesign --remove-signature Example.app
```

This does not remove the signatures of the frameworks and plug-ins in the app.

## Trying a command first

`--dryrun` does everything except changing the files:

```sh
./codesign -f -s "Apple Development" --dryrun -v Example.app
```

It uses your certificate and requests a timestamp, so it also finds problems with those.  
With `--deep`, the code in the app must already be signed.

## If signing fails

**`resource fork, Finder information, or similar detritus not allowed`**

A file of the app has extended attributes that macOS does not allow in a signed app.  
`--strip-disallowed-xattrs` removes them while signing. Use it on a copy, because a resource fork can contain data.

**`unsealed contents present in the bundle root`**

There is a file next to `Contents/`. Remove it, or use `--no-strict` to sign the app anyway.

**`is already signed`**

Use `-f` to replace the signature.

If one part of an app cannot be signed, `codesign` leaves the whole app unchanged.  
It needs write access to the directories of the files it replaces, and space for temporary files.

After a crash, a directory `.codesign-*` can remain in the app. Delete it and sign the app again.  
If an error message names a backup, copy the original files from there first.
