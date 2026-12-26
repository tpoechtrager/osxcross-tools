# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

The Distributions that it writes are compared with those of `productbuild` of macOS 27.

| Feature | | Notes |
|---|---|---|
| `--package` | ✅ | |
| `--synthesize` | ✅ | |
| `--product` | ⚠️ | predicates: comparisons, `AND`, `OR`, `NOT` and lists only |
| `--identifier`, `--version`, `--ui` | ✅ | |
| `--sign`, `--keychain`, `--cert`, `--timestamp` | ✅ | not yet compared with Apple's `productbuild` |
| `--distribution`, `--package-path`, `--resources`, `--scripts` | ❌ | |
| `--component`, `--root`, `--component-compression` | ❌ | |
| `--content`, `--plugins`, `--large-payload` | ❌ | |
| Windows | ❔ | builds with MinGW |

## Differences from Apple's `productbuild`

| Case | Apple | Here |
|---|---|---|
| Two packages with one file name | not measured | error |
| Two output paths | the last one | usage error |
| Package with a damaged member | not measured | error |
