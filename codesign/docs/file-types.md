# Disk images, scripts and other files

- [Disk images](#disk-images)
- [Scripts and static libraries](#scripts-and-static-libraries)
- [Bundles without a program](#bundles-without-a-program)
- [`PowerPC` programs](#powerpc-programs)

## Disk images

Sign the finished image:

```sh
./codesign -s "Developer ID Application" Example.dmg
./codesign -vv Example.dmg
```

This works with compressed images (UDZO, UDBZ, ULFO and ULMO) and with read-only images (UDRO).  
Writable images (UDRW, `.sparseimage`) and CD masters (`.cdr`) that are not encrypted are signed like  
[any other file](#scripts-and-static-libraries): the signature is not in the image, but in its file attributes.

You can replace the signature with `-f`, but not remove it.  
[Encrypted images](#encrypted-images) differ.  
To give a disk image entitlements, add `--force-library-entitlements` to `--entitlements`.

Large images need no memory or disk space for a copy. `codesign` only writes the new signature into  
the file. If signing is interrupted, the data of the image stays as it is: run the command again.  
An image with several hard links, or one that you may not write to, is copied and replaced instead.

### Encrypted images

Images that `hdiutil` encrypted, also writable ones and `.sparseimage` files, are signed with the  
same commands. No password is needed, as the signature covers the encrypted data:

```sh
./codesign -s "Developer ID Application" Secret.dmg
./codesign -vv Secret.dmg
```

The signature goes into the free space of the header of the image, so the size of the file stays.  
An image of `hdiutil` has about 120 KB there. If the signature does not fit, `codesign` says so  
and leaves the file as it is.

`--remove-signature` works for these images, as with Apple's tool.

Not supported:

- images of the old format (version 1), which Apple's tool does not take as encrypted images either
- `.sparsebundle` directories

Images that are encrypted for a public key were not tested.  
Whether Apple's notary service accepts an encrypted image was not checked.

## Scripts and static libraries

You can sign any other file with the same commands, for example a script, an object file or a static library:

```sh
./codesign -s - script.sh
./codesign -v script.sh
```

The file itself does not change. The signature is stored in its file attributes (`xattr`).

| Host | Works | Names of the attributes | Notes |
|---|---|---|---|
| macOS | ✅ | `com.apple.cs.*` | |
| FreeBSD | ✅ | `com.apple.cs.*`, as on macOS | |
| Linux | ⚠️ | `user.com.apple.cs.*` | macOS does not see the signature, because Linux requires `user.` in the name. ext4 only has room for about 4 KB, which can be too little for a certificate. |
| OpenBSD, Windows | ❌ | | |

Many programs do not copy file attributes, and downloads never have them, so the signature can get lost.

If this is a problem, use a [detached signature](detached-signatures.md) instead.

An installer package (`.pkg`) is signed in the same way. The package itself stays  
unsigned, and `pkgutil --check-signature` reports `no signature`. To sign a package for distribution, use  
[productsign](../../productsign/README.md).

## Bundles without a program

A bundle that only contains resources can be signed as well. The signature is stored in `_CodeSignature/`.

Frameworks with a static library work too. The library itself does not change.

## `PowerPC` programs

`codesign` signs and checks `ppc` and `ppc64` programs, also as part of a universal binary.
