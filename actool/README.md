# actool

`actool` compiles asset catalogs (`.xcassets`) into `Assets.car`, like Apple's tool of that name,  
on Linux, \*BSD and macOS.

So far it compiles color sets, data sets, image sets of PNG and JPEG files and app icons of PNG  
files. Other content is refused, or with `--skip-unsupported` left out with a message.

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

With `--app-icon <name>`, the icon set of that name goes into `Assets.car`. For macOS and Mac  
Catalyst, `<name>.icns` is written next to it, and for iOS the two PNG files that the home screen  
loads. `--output-partial-info-plist` gets the keys that name them. Other app icon sets are not  
compiled. An `.iconset` folder in a catalog for macOS is compiled into `Assets.car` only.

With `--generate-swift-asset-symbols <file>`, `--generate-objc-asset-symbols <file>` or  
`--generate-asset-symbol-index <file>` and `--bundle-identifier <id>`, actool writes these files  
for the colors and images that are in the app, and no `Assets.car`, as Apple's actool does.  
`--generate-swift-asset-symbol-extensions NO` leaves out the accessors of AppKit, UIKit and  
SwiftUI, and `--generate-asset-symbol-framework-support <name>` names the frameworks that get them.  
The names and the files were compared with those of Apple's actool 27.3.

The other options of Apple's actool that are taken are `--target-device`, `--export-dependency-info`,  
`--output-format`, `--warnings` and `--version`. `--product-type`, which Xcode passes in every call,  
`--compress-pngs`, `--development-region`, `--enable-on-demand-resources`,  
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
- Icon files that actool has to scale differ slightly in their pixels, because the filter of  
  Apple's tool is not known.
- Icons for CarPlay, `.iconset` folders in catalogs for iOS and the options  
  `--alternate-app-icon` and `--include-all-app-icons` are not supported.
- App icon entries for a language direction or for Display P3 are not supported. Entries with a  
  locale are ignored, as by Apple's actool.
- The notice that Apple's actool prints about a missing 76x76 icon at 1x is not printed.
- Mac Catalyst apps built for the Mac idiom are not supported.
- Asset symbols are named after the asset for symbol sets too, which are not compiled. In names,  
  letters outside of Latin, Greek and Cyrillic count as letters without case. Assets of one name  
  in several namespaces are listed in the order of their full names; Apple's order varies.
- The symbol index names a constant after the last part of a name, as Apple's does, while the  
  header uses the namespaces, too: `ACColorNameBlue` and `ACColorNameIconsBlue`.
- Where Apple's Swift file does not compile, for an asset named `resourceBundle`, the variable of  
  the bundle gets another name. An asset with the name of a namespace beside it has no Swift symbol,  
  as with Apple's actool, and a notice says so.
- The symbol index leaves out assets whose path has a control character, which XML cannot hold.
- With another `--app-icon`, the `.icns` file of an earlier run stays in the output directory, as  
  with Apple's actool. A notice names it.
- Target devices none of which the platform has, such as `mac` for `iphoneos`, are an error.
- One run decodes at most 536870912 pixels (512 times 1024 times 1024). More is an error that  
  names the file. An image that is decoded twice, such as a Display P3 image for its sRGB copy,  
  counts twice. Apple's actool was not checked for a limit.
- The same input gives the same bytes. `Assets.car` has no time stamp.
- Images are stored as they are or compressed with gzip, one by one. Apple's actool packs small  
  images into atlases and uses its own compressions.
- iOS builds for 12.0 and older lack the copies of each entry that Apple's actool adds.
- Gray images, also of icons, are stored with four channels. The pixels are the same.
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
