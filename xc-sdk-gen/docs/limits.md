# Errors and limits

## Common errors

**`... exists (use -f to overwrite it)`**

There is already a tarball with this name. Use `-f` to replace it, or choose another directory with `-o`.

**`this Xcode has no SDK of ...`**

The download does not contain an SDK for this platform. Use `--list` to see what it contains.

**Files with the ending `.part`**

`xc-sdk-gen` writes a tarball under a temporary name, such as `.MacOSX27.3.sdk.tar.gz.part`.  
It gets its final name when it is complete and all checks have passed.  
After an error, `xc-sdk-gen` deletes the temporary files.  
If you stop it with Ctrl-C, they remain, and you can delete them.

## Limits

- **LZFSE:** disk images with this compression need a build with `make LZFSE=1`.
- **APFS:** disk images must contain an HFS+ volume. `xc-sdk-gen` cannot read an image that only has APFS volumes.
- **Hard links** in an SDK become separate files.
- **Windows:** you cannot extract an SDK from a directory, only from a download.
- **Size of an SDK:** the [limits](implementation.md#limits) are far above those of all known versions of Xcode.
