# actool

`actool` compiles asset catalogs (`.xcassets`) into `Assets.car` on Linux, \*BSD and macOS. It is used  
like Apple's tool of that name.

It compiles:

- app icons for macOS, iOS and Mac Catalyst, with the `.icns` file and the `Info.plist` keys
- PNG and JPEG images with scales, devices, dark mode, slices and Display P3
- colors, with dark mode and the accent color, and data files
- Swift and Objective-C symbols for the colors and images

macOS loads the compiled catalogs. Loading them on iOS has not been checked yet.

## Status

PDF, SVG and HEIC images, symbol sets and Icon Composer files (`.icon`) are not supported yet.

See the [status page](docs/status.md) for what is supported.  
[Differences from Apple's actool](docs/differences.md) describes where the results differ.

## Compiling a catalog

[Build](../README.md#building) `actool`, then run it as Apple's:

```sh
mkdir -p out
./actool Assets.xcassets --compile out --platform macosx --minimum-deployment-target 11.0 \
         --app-icon AppIcon --accent-color AccentColor --output-partial-info-plist out.plist
```

This writes `Assets.car` and `AppIcon.icns` into `out`, and the keys for the app's `Info.plist` into  
`out.plist`. For iOS, the PNG files of the home screen are written instead of the `.icns` file.

## Options

| Option | Meaning |
|---|---|
| `--compile <dir>` | Output directory. It must exist. |
| `--platform <name>` | `macosx`, `iphoneos` or `iphonesimulator` |
| `--minimum-deployment-target <version>` | Oldest system that the app runs on |
| `--ui-framework-family uikit` | With `--platform macosx`: compile for Mac Catalyst |
| `--target-device <device>` | Device to compile for, such as `iphone` or `ipad` |
| `--app-icon <name>` | App icon set to compile. Other app icon sets are left out. |
| `--accent-color <name>` | Color set of the accent color |
| `--stickers-icon-role <role>`, `--product-type <type>` | Whether the icon of an iMessage app is written for the app (`host-app`) or its extension (`extension`) |
| `--standalone-icon-behavior none` | Write no PNG files of the icon of an iOS app; `default` and `all` write them |
| `--output-partial-info-plist <file>` | Write the `Info.plist` keys for the icon and the accent color |
| `--export-dependency-info <file>` | Write the files that were read and written, for build systems |
| `--output-format <format>`, `--warnings` | Format of the messages, and show warnings |
| `--skip-unsupported` (extension) | Leave out content that is not supported, with a message, instead of failing |
| `--version` | Version of Apple's actool that is followed, and of this build |

`--compress-pngs`, `--development-region`, `--enable-on-demand-resources`,  
`--include-sticker-content`, `--errors` and `--notices` are accepted and have no effect. Any other option is an error.

### Asset symbols

These options write source files for the colors and images of the app. As with Apple's actool, such a  
run writes no `Assets.car`.

| Option | Meaning |
|---|---|
| `--generate-swift-asset-symbols <file>` | Write the Swift file |
| `--generate-objc-asset-symbols <file>` | Write the Objective-C header |
| `--generate-asset-symbol-index <file>` | Write the index of the symbols |
| `--bundle-identifier <id>` | Bundle identifier of the app |
| `--generate-swift-asset-symbol-extensions NO` | Leave out the accessors of AppKit, UIKit and SwiftUI |
| `--generate-asset-symbol-framework-support <name>` | Framework that gets accessors |

## License

GPL-2.0 with an exception for OpenSSL, see [COPYING](COPYING).
