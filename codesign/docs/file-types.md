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
Writable images (UDRW, `.sparseimage`) and CD masters (`.cdr`) are signed like  
[any other file](#scripts-and-static-libraries): the signature is not in the image, but in its file attributes.

Encrypted images are not supported. `codesign` signs them like any other file too, but Apple's tool  
puts the signature into the image. Sign the image on a Mac instead.

You can replace the signature with `-f`, but not remove it.  
To give a disk image entitlements, add `--force-library-entitlements` to `--entitlements`.

Large images need no memory or disk space for a copy. `codesign` only writes the new signature into  
the file. If signing is interrupted, the data of the image stays as it is: run the command again.  
An image with several hard links, or one that you may not write to, is copied and replaced instead.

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
