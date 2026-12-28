# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| Color sets (`.colorset`) | ⚠️ | all color spaces but `extended-linear-gray`; appearances but light with high contrast; system colors |
| Data sets (`.dataset`) | ✅ | stored unchanged; a data set cannot have the name of a color or image set |
| Localized content | ❌ | entries with a locale are refused; a localizable set without them is compiled |
| Image sets (`.imageset`) | ⚠️ | PNG and JPEG with scales, idioms, subtypes, slices and Display P3; no PDF, SVG or HEIC |
| App icons (`--app-icon`) | ⚠️ | PNG files; `Assets.car`, `.icns`, the iOS PNG files and the partial `Info.plist`; no CarPlay icons, no alternate icons, no entries for a language direction or Display P3; loaded by a macOS app, not checked on iOS |
| Symbol sets, stickers, stacks, `.icon` | ❌ | |
| `--accent-color`, partial `Info.plist`, dependency file | ✅ | |
| Messages as `xml1` and as text | ✅ | own texts where Apple's were not measured |
| Asset symbols (`--generate-swift-asset-symbols`, Objective-C, index) | ✅ | files as Apple's actool 27.3 writes them for the measured names; [differences](differences.md#asset-symbols) where its files do not compile |
| Loading the result on Apple's systems | ⚠️ | colors, images, slices and data on macOS 27; iOS not checked |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | |
| FreeBSD | ❔ | cross-built, tests not run |
| OpenBSD | ❔ | cross-built, tests not run |
| Windows | ❔ | |
