# Supported downloads

| Download | Formats | SDKs |
|---|---|---|
| Xcode | `.xip`, `.aea`, `.dmg`, `.dmg.bin` | All platforms of this version |
| Command Line Tools for Xcode 8.2 or later | `.dmg` | macOS |
| Installed Xcode or Command Line Tools | the directory | All platforms, or macOS |

The name of the file does not matter, because `xc-sdk-gen` looks at its contents.

Apple offers Xcode 27.3 as `.xip` and as `.aea`. Both work, and reading the `.aea` is faster.  
They are different builds, so the SDKs differ slightly.

## Old versions of Xcode

| Version | What you get |
|---|---|
| Xcode 4.3 and later | A tarball for each SDK |
| Xcode 4.1 and 4.2 for Lion | Apple's packages, such as `MacOSX10.7.pkg` |
| Xcode 3 | Apple's packages, such as `MacOSX10.6.pkg` |
| Xcode 1 and 2 | A tarball for each SDK, such as `MacOSX10.4u.sdk.tar.gz` |

You can unpack a package with [pkgutil](../../pkgutil/README.md#unpacking-a-package):

```sh
../pkgutil/pkgutil --expand-full sdks/MacOSX10.6.pkg contents
```

The SDK is then in `contents/Payload/SDKs/`.

## Old Command Line Tools

Before Xcode 8.2, the Command Line Tools installed their headers directly into `/usr` and `/System`.  
They contain no libraries to link against. `xc-sdk-gen` prints an error in this case. Use the download of Xcode instead.

## Installed Xcode

Pass the directory of an installed Xcode, or a copy of it:

```sh
./xc-sdk-gen -p macos -o sdks /Applications/Xcode.app
```

On macOS, you can leave out the path. `xc-sdk-gen` then uses the first one of these:

1. the directory in `DEVELOPER_DIR`
2. the version selected with `xcode-select`
3. the newest Xcode in `/Applications`
4. the Command Line Tools

The tarball keeps the owner of the files.  
If you copied Xcode, this can be your own user. Use [`--reproducible`](compression.md#reproducible-tarballs) to avoid this.

Directories do not work on Windows.

## Disk images with LZFSE

If an error message says that LZFSE is not supported, build `xc-sdk-gen` with `make LZFSE=1`.
