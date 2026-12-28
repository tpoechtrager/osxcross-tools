# hdiutil

`hdiutil` makes macOS disk images (`.dmg`) without a Mac.  
It takes the options of Apple's `hdiutil create`, `convert` and `verify` and runs on Linux, \*BSD and macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Making an image](#making-an-image)
- [What goes into the volume](#what-goes-into-the-volume)
- [Format and size](#format-and-size)
- [Reproducible images](#reproducible-images)
- [Converting an image](#converting-an-image)
- [Checking an image](#checking-an-image)
- [License](#license)

## Making an image

[Build](../README.md#building) `hdiutil`, then pack a folder:

```sh
./hdiutil create -srcfolder build/Tool -volname "Tool 1.0" Tool.dmg
```

The volume contains what is in `build/Tool`. `-volname` is the name that Finder shows.  
`-ov` replaces an image that exists already.

For an image with an `Applications` link next to the app, prepare the folder:

```sh
mkdir staging
cp -a build/Tool.app staging/
ln -s /Applications staging/Applications
./hdiutil create -srcfolder staging -volname Tool Tool.dmg
```

All options are listed in [Options](docs/options.md).

## What goes into the volume

| Source | Volume name | Contents |
|---|---|---|
| a folder | name of the folder | what is in the folder |
| `Tool.app`, `.bundle`, `.kext`, `.pkg` | name without the extension | the bundle itself |
| a file | name of the file | the file |
| several `-srcfolder` | `untitled` | each source under its name |

Names, permissions, owners, modification times, symbolic links, hard links and extended attributes  
are kept. Hidden files such as `.DS_Store` are copied, `._name` files as ordinary files.  
On Linux these are the attributes of the `user.` namespace, under their names without `user.`:  
`user.com.apple.FinderInfo` becomes the Finder information and `user.com.apple.ResourceFork` the  
resource fork of the file. A signature that `codesign` keeps in attributes stays with its file.  
OpenBSD has no extended attributes.

## Format and size

The image holds one HFS+ volume in a GUID partition table, compressed with zlib (`UDZO`).  
`-fs APFS` and `-fs "Case-sensitive APFS"` write an APFS volume instead.  
`-format ULMO` makes smaller images (xz, macOS 10.15 and later), `ULFO` faster ones (LZFSE,  
macOS 10.11 and later), `UDBZ` uses bzip2, and `UDRO` does not compress.  
`-layout NONE` leaves out the partition table.

`-size` without `-srcfolder` makes an empty volume that can be written to:

```sh
./hdiutil create -size 100m -volname Data Data.dmg
```

An HFS+ volume is as large as its contents, an APFS container has a tenth of free space, at least  
10 MiB. `-size 100m` makes an image of 100 MiB.

## Reproducible images

With `SOURCE_DATE_EPOCH=<seconds>`, the same sources always give the same image.  
Later modification times are lowered to that time.  
The identifiers of the image then come from the names and metadata of the files, not from their  
contents, so two images with different contents can have the same identifiers.

## Converting an image

`convert` writes an image in another format, here with xz instead of zlib:

```sh
./hdiutil convert Tool.dmg -format ULMO -o Tool-xz.dmg
```

The volume stays as it is. A signed image has to be signed again.  
See [convert](docs/options.md#convert).

## Checking an image

`verify` compares the checksums of an image with its contents:

```sh
./hdiutil verify Tool.dmg
```

It exits with 1 if the image is damaged. It works on Windows, too.

## License

GPL-2.0-only with an OpenSSL exception, see [COPYING](COPYING).
