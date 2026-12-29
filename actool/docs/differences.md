# Differences from Apple's actool

Compared with the actool of Xcode 27.3. See the [status page](status.md) for the supported content.

## Options and messages

- A run writes all of its files or none. After an error, the files of an earlier run at the output  
  paths are removed, so that they are not taken for new ones. The files next to `Assets.car` are  
  removed only if the run read the catalogs.
- `--platform` and `--minimum-deployment-target` are required, and a missing catalog is an error.
- Content that is not supported is an error. With `--skip-unsupported` (extension) it is left out  
  and named, and the number of left out items is given.
- Target devices none of which the platform has, such as `mac` for `iphoneos`, are an error.
- `--version` gives the version of Apple's actool that is followed (27.3, bundle version 25509),  
  because build scripts read it, and `osxcross-version` with the commit of this build.

## App icons

- An `.iconset` folder in a catalog for macOS is compiled into `Assets.car` only.
- `.iconset` folders in catalogs for iOS are not supported.
- App icon entries for a language direction are not supported. Entries with a locale are ignored,  
  as by Apple's actool.
- Icon files that actool has to scale differ slightly in their pixels, because the filter of  
  Apple's tool is not known.
- The notice that Apple's actool prints about a missing 76x76 icon at 1x is not printed.
- With another `--app-icon`, the `.icns` file of an earlier run stays in the output directory, as  
  with Apple's actool. A notice names it.
- Where two files of the icon of an iMessage app fit one output, such as the two 29 point files that  
  the other sizes are scaled from, the choice is fixed. Apple's actool picks a different one from  
  run to run.
- Alternate icons of iMessage apps are not supported.

## Images

- ICC profiles with lookup tables are refused.
- A wide-gamut or 16-bit image is stored once, as 8-bit Display P3. Apple's actool also writes an  
  sRGB copy and keeps 16 bits. A 16-bit image gives a warning.
- Images are stored as they are or compressed with gzip, one by one. Apple's actool packs small  
  images into atlases and uses its own compressions.
- Gray images, also of icons, are stored with four channels. The pixels are the same.
- A JPEG file is stored unchanged. Apple's actool reorders some of its markers.
- A center of the resizing that does not fit is made smaller, with a warning. Cap insets that  
  overlap are cut without one, as by Apple's actool.
- "Preserve vector data" is not recorded.
- One run decodes at most 536870912 pixels (512 times 1024 times 1024). More is an error that  
  names the file. An image that is decoded twice, such as a Display P3 image for its sRGB copy,  
  counts twice. Apple's actool was not checked for a limit.

## Asset symbols

- Asset symbols are named after the asset for symbol sets too, which are not compiled. In names,  
  letters outside of Latin, Greek and Cyrillic count as letters without case. Assets of one name  
  in several namespaces are listed in the order of their full names; Apple's order varies.
- The symbol index names a constant after the last part of a name, as Apple's does, while the  
  header uses the namespaces, too: `ACColorNameBlue` and `ACColorNameIconsBlue`.
- Where Apple's Swift file does not compile, for an asset named `resourceBundle`, the variable of  
  the bundle gets another name. An asset with the name of a namespace beside it has no Swift symbol,  
  as with Apple's actool, and a notice says so.
- The symbol index leaves out assets whose path has a control character, which XML cannot hold.

## Platforms and output

- Mac Catalyst apps built for the Mac idiom are not supported.
- Files that old systems load from the app and not from `Assets.car` are written next to it, as  
  Apple's actool does: data sets for macOS before 10.11 and JPEG images before 10.10. For sets  
  in a group with a namespace this is not supported yet.
- iOS builds for 12.0 and older lack the copies of each entry that Apple's actool adds.
- Where Apple's result changes from run to run (an entry with and without a language direction or  
  the sRGB gamut), the one without is used, with a warning.
- The same input gives the same bytes. `Assets.car` has no time stamp.
