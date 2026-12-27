# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| `check` for programs, directories and unpacked bundles (extension) | ✅ | Apple's tool has no such command |
| `check` for disk images, packages and archives (extension) | ❌ | unpack them first |
| `submit`, `wait`, `info`, `log`, `history` | ❔ | written from Apple's documentation and tested with a server of our own, **never with Apple's service** |
| `submit` for files above 5 GiB | ❌ | ends with a message |
| Checks of `submit` before the upload | ⚠️ | only the format of the file. Run [`check`](check.md) on the software in it |
| `submit --wait`, `--no-wait`, `--timeout`, `--webhook`, `--s3-acceleration`, `--no-s3-acceleration`, `--force` | ❔ | as `submit` |
| `submit --no-check` (extension) | ✅ | the same as `--force` |
| Login with a key of App Store Connect: `--key`, `--key-id`, `--issuer` | ❔ | as `info` |
| Login with variables (extension) | ✅ | |
| Login with `--apple-id`, `--password`, `--team-id` | ❌ | ends with a message. Apple does not document it |
| `--keychain-profile`, `--keychain`, `store-credentials` | ❌ | end with a message, there is no keychain |
| `--output-format json`, `plist` | ⚠️ | Apple does not document the keys, so scripts may need changes |
| `--verbose`, `--progress`, `--no-progress` | ✅ | the text differs from Apple's |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ⚠️ | tests pass, but most of those for `check` were not run (they need OpenSSL 3) |
| Windows | ⚠️ | builds. The commands that contact Apple were not tested |
