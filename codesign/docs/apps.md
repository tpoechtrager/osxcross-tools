# Signing and verifying apps

- [If signing fails](#if-signing-fails)
- [Testing a signing command](#testing-a-signing-command)
- [Listing signature files](#listing-signature-files)
- [Checking bundle resources](#checking-bundle-resources)

Pass the app directory or its main executable to sign, verify or display the entire app, including
its resources.  
Signing a helper in the same directory affects only that helper.

`codesign` uses `CFBundleExecutable` in `Info.plist` to identify the main executable.  
If the key is missing or empty, it looks for a file named after the app.  
For example, it recognizes `Example.app/Contents/MacOS/Example` even without an `Info.plist`.  
For a flat app without an `Info.plist`, pass `Example.app` to sign the bundle.  
Passing `Example.app/Example` signs only that file.

For a versioned framework, pass the executable in the version you want to sign, or use
`--bundle-version` with the framework directory.  
A symbolic link selects its target.

An app can contain other signed components, such as frameworks and plug-ins.  
Use `--deep` to sign nested components along with the app and to verify their contents recursively.

```sh
./codesign --deep -s - Example.app
./codesign --deep -vv Example.app
```

Without `--deep`, verification checks each directly nested component's signature, its
`Info.plist` and its entry in the app's `CodeResources` file.  
Add `--deep` to check the component's code, resources and any components it contains.

Use `-vv` to also check the designated requirement, the rule that identifies the signed code.  
Use `-vvv` to see which nested components the verifier checks.  
It lists them in file order, so the order may differ from Apple's concurrent verifier.

To remove the signature from an executable, run `./codesign --remove-signature program`.

The signing identifier comes from `CFBundleIdentifier`, then `CFBundleName`, then the app directory name.  
Use `-i` to override it. In a signing requirement passed with `-r`, `$self.identifier` expands to the chosen identifier.  
Entitlements must be XML property lists with unique keys.  
The parser rejects CDATA, numeric character references, comments inside values and CRLF line endings.

Sign every file in locations reserved for nested code, including `MacOS/`, `Frameworks/` and the root of `Contents/` or of a framework version, before signing the bundle without `--deep`.  
This includes scripts and text files. Move ordinary data to `Resources/`.  
With `--deep`, `codesign` seals non-Mach-O files in those locations by their content hashes.

## If signing fails

`codesign` prepares all signatures for a bundle in memory, including nested code signed with
`--deep`.  
If signing or timestamping fails, the original files stay in place.  
The tool needs
space for temporary files and write access to the directories containing the files it replaces.

`codesign` verifies certificate signatures and stages all replacement files before updating a bundle.  
If a replacement fails, it restores the originals in reverse order.  
If restoration fails, the error message names the backup to recover. Each bundle is handled separately.  
Normal interruption signals wait for the update or rollback to finish.  
After a crash or forced kill, remove any leftover `.codesign-*` directory in the bundle and sign again.
Replacements keep mode, ACLs and extended attributes.  
Ownership is preserved when running as root or as the owner. Otherwise, the new file belongs to the signer and loses its setuid and setgid bits. Other hard links retain the old file contents.

## Testing a signing command

Use `--dryrun` to try a signing command without changing the app or writing a detached signature.  
The tool still uses your signing identity and requests a timestamp if enabled.  
With `--deep`, the outer bundle still needs valid signatures on disk for its nested code.

```sh
./codesign -fs "Apple Development" --dryrun Example.app
```

## Listing signature files

Use `--file-list` when signing or displaying a signature.  
It appends absolute paths to a file, one per line.  
Pass `-` to print the list to standard output.  
For an app, the list includes the main executable and the existing `CodeResources` file.  
Even with `--deep`, it describes only the outer signature.  
A dry run can still write this list.

```sh
./codesign -d --file-list - Example.app
./codesign -fs - --file-list signed-files.txt Example.app
```

## Checking bundle resources

Use `--strict=symlinks` to check where symbolic links point.  
This rejects broken links, loops
and links to files that the resource rules leave out, such as `Info.plist`.  
Relative links must
resolve inside the bundle's content directory, for example to a file of a nested framework.  
With `--deep`, links of nested code may also resolve into the bundles that contain it.  
Absolute links must resolve to an existing path under `/System/` or `/Library/` on the host.

```sh
./codesign -vv --deep --strict=symlinks Example.app
```

Use `--strict=sideband` to check for Finder information and resource forks.  
Signing rejects these attributes by default.  
To remove them while signing, use `--strip-disallowed-xattrs` on a copy of the app.  
A resource fork can contain data you want to keep.

```sh
./codesign -vv --strict=sideband Example.app
./codesign -fs - --strip-disallowed-xattrs Example.app
```

On macOS this checks `com.apple.FinderInfo` and `com.apple.ResourceFork`.  
On Linux and FreeBSD it checks the corresponding extended attributes in the user namespace.  
The check and removal have no effect on Windows or OpenBSD.  
With `--dryrun`, attributes are left intact.

When verifying, `--strict` and `--strict=all` enable both checks.  
Use `--no-strict` or `--strict=none` to disable them.

To check only the main code and its bound `Info.plist`, use `--ignore-resources`.  
This skips `CodeResources`, resource files, symbolic links and nested code, even with `--deep`.  
A successful `-vv` check then reports `valid on disk (not all contents verified)`.

Every architecture of nested code must satisfy its sealed requirement, even when its CDHash has changed after re-signing.  
Strict verification rejects unsealed contents beside `Contents/` or at the framework root, unexpected signature-directory contents, symlink main executables or `Info.plist` files, and bytes outside the slices of a universal binary.  
Nested versioned frameworks must have valid signatures in every version.  
Use `--strict=none` for verification when you need to allow unsealed contents or obsolete resource envelopes.  
For signing, `--no-strict` relaxes the layout checks, while the main executable must still be a regular file. Deep signing never follows a nested layout that leads outside the nested bundle.
