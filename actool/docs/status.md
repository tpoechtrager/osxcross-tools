# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| Color sets (`.colorset`) | ✅ | all color spaces, appearances, system colors |
| Data sets (`.dataset`) | ✅ | stored unchanged |
| Image sets (`.imageset`) | ❌ | |
| App icons (`--app-icon`) | ❌ | |
| Symbol sets, stickers, stacks, `.icon` | ❌ | |
| `--accent-color`, partial `Info.plist`, dependency file | ✅ | |
| Messages as `xml1` and as text | ✅ | own texts where Apple's were not measured |
| Asset symbols (`--generate-swift-asset-symbols`) | ❌ | |
| Loading the result on Apple's systems | ❔ | |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | |
| FreeBSD | ❔ | |
| OpenBSD | ❔ | |
| Windows | ❔ | |
