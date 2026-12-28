# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| Colors (`.colorset`) | ⚠️ | Dark mode, high contrast and system colors work. Not supported: the color space `extended-linear-gray`, and entries for the light appearance with high contrast. |
| Images (`.imageset`) | ⚠️ | PNG and JPEG work, with scales, devices, slices and Display P3. Not supported: PDF, SVG and HEIC. |
| Data files (`.dataset`) | ✅ | Stored unchanged. A data set must not have the same name as a color or image set. |
| App icons (`--app-icon`) | ⚠️ | PNG files work. Not supported: CarPlay icons, alternate icons, and entries for a language direction or for Display P3. |
| Symbol sets, stickers, image stacks, Icon Composer files (`.icon`) | ❌ | |
| Localized colors, images and data | ❌ | Entries for a language are refused, or left out with `--skip-unsupported`. |
| Accent color, `Info.plist` keys, dependency file | ✅ | |
| Swift and Objective-C symbols for colors and images | ✅ | Same as from Xcode 27.3, except for [some unusual names](differences.md#asset-symbols). |
| Messages as text and as XML (`--output-format`) | ✅ | Same format as Apple's. The wording of some messages differs. |
| Loading `Assets.car` on macOS | ✅ | Checked on macOS 27 with colors, images, data and an app icon. |
| Loading `Assets.car` on iOS | ❔ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | |
| FreeBSD | ❔ | cross-built, tests not run |
| OpenBSD | ❔ | cross-built, tests not run |
| Windows | ❔ | |
