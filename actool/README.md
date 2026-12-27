# actool

`actool` compiles asset catalogs (`.xcassets`) into `Assets.car`, like Apple's tool of that name,  
on Linux, \*BSD and macOS.

So far it compiles color sets, data sets and image sets of PNG and JPEG files. App icons and  
other content are refused, or with `--skip-unsupported` left out with a message.

## Status

See [What works and what does not](docs/status.md).

## Compiling a catalog

[Build](../README.md#building) `actool`, then run it as Apple's:

```sh
mkdir -p out
./actool Assets.xcassets --compile out --platform macosx --minimum-deployment-target 11.0 \
         --accent-color AccentColor --output-partial-info-plist out.plist
```

`--platform` is `macosx`, `iphoneos` or `iphonesimulator`. The directory of `--compile` must exist.  
For Mac Catalyst, use `--platform macosx --ui-framework-family uikit`.

The other options of Apple's actool that are taken are `--target-device`, `--export-dependency-info`,  
`--output-format`, `--warnings` and `--version`. `--product-type`, which Xcode passes in every call,  
`--compress-pngs`, `--development-region`, `--enable-on-demand-resources`, `--bundle-identifier`,  
`--errors` and `--notices` are accepted and have no effect. Any other option is an error.

## Differences from Apple's actool

- A run writes all of its files or none. After an error, the files of an earlier run at the output  
  paths are removed, so that they are not taken for new ones. The files next to `Assets.car` are  
  removed only if the run read the catalogs.
- `--platform` and `--minimum-deployment-target` are required, and a missing catalog is an error.
- Files that old systems load from the app and not from `Assets.car` are written next to it, as  
  Apple's actool does: data sets for macOS before 10.11 and JPEG images before 10.10. For sets  
  in a group with a namespace this is not supported yet.
- Content that is not supported is an error. With `--skip-unsupported` (extension) it is left out  
  and named, and the number of left out items is given.
- Target devices none of which the platform has, such as `mac` for `iphoneos`, are an error.
- One run decodes at most 536870912 pixels (512 times 1024 times 1024). More is an error that  
  names the file. An image that is decoded twice, such as a Display P3 image for its sRGB copy,  
  counts twice. Apple's actool was not checked for a limit.
- The same input gives the same bytes. `Assets.car` has no time stamp.
- Images are stored as they are or compressed with gzip, one by one. Apple's actool packs small  
  images into atlases and uses its own compressions.
- iOS builds for 12.0 and older lack the copies of each entry that Apple's actool adds.
- Gray images are stored with four channels. The pixels are the same.
- A wide-gamut or 16-bit image is stored once, as 8-bit Display P3. Apple's actool also writes an
  sRGB copy and keeps 16 bits. A 16-bit image gives a warning.
- "Preserve vector data" is not recorded.
- A JPEG file is stored unchanged. Apple's actool reorders some of its markers.
- A center of the resizing that does not fit is made smaller, with a warning. Cap insets that  
  overlap are cut without one, as by Apple's actool.
- ICC profiles with lookup tables are refused.
- Where Apple's result changes from run to run (an entry with and without a language direction or  
  the sRGB gamut), the one without is used, with a warning.
- `--version` gives the version of Apple's actool that is followed (27.3, bundle version 25509),  
  because build scripts read it, and `osxcross-version` with the commit of this build.

## License

GPL-2.0 with an exception for OpenSSL, see [COPYING](COPYING).
