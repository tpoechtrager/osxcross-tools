# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| Colors (`.colorset`) | ✅ | |
| Images (`.imageset`) | ⚠️ | PNG and JPEG work, with scales, devices, slices and Display P3. Not supported: PDF, SVG and HEIC. |
| Data files (`.dataset`) | ✅ | Stored unchanged. A data set must not have the same name as a color or image set. |
| App icons (`--app-icon`) | ⚠️ | PNG files work. Alternate icons, CarPlay icons and Display P3 work. Not supported: entries for a language direction. |
| Icons of iMessage apps (`.stickersiconset`) | ⚠️ | PNG files work. Not supported: alternate icons and entries for a language direction. |
| Symbol sets, stickers, image stacks, Icon Composer files (`.icon`) | ❌ | |
| Localized colors, images and data | ✅ | For data sets a locale is ignored, as by Apple's `actool`. |
| Accent color, `Info.plist` keys, dependency file | ✅ | |
| Swift and Objective-C symbols for colors and images | ✅ | Same as from Xcode 27.3, except for [some unusual names](differences.md#asset-symbols). |
| Messages as text and as XML (`--output-format`) | ✅ | Same format as Apple's. The wording of some messages differs. |
| Loading `Assets.car` on macOS | ✅ | Checked on macOS 27 with colors, images, data and an app icon. |
| Loading `Assets.car` on iOS | ❔ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | |
| Windows | ✅ | |
