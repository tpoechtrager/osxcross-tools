# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| `check` for programs, directories and unpacked bundles (extension) | ✅ | Apple's tool has no such command |
| `check` for disk images, packages and archives (extension) | ❌ | Unpack them first |
| `submit`, `wait`, `info`, `log`, `history` | ❔ | Written from Apple's documentation and tested with a server of our own, **never with Apple's service** |
| `submit` for files above 5 GiB | ❌ | Ends with a message |
| Checks of `submit` before the upload | ⚠️ | Only the format of the file. Run [`check`](check.md) on the software in it |
| `submit --wait`, `--no-wait`, `--timeout`, `--webhook`, `--s3-acceleration`, `--no-s3-acceleration`, `--force` | ❔ | As `submit` |
| `submit --no-check` (extension) | ✅ | The same as `--force` |
| Login with a key of App Store Connect: `--key`, `--key-id`, `--issuer` | ❔ | As `info` |
| Login with variables (extension) | ✅ | |
| Login with `--apple-id`, `--password`, `--team-id` | ❌ | Ends with a message. Apple does not document it |
| `--keychain-profile`, `--keychain`, `store-credentials` | ❌ | End with a message, there is no keychain |
| `--output-format json`, `plist` | ⚠️ | Apple does not document the keys, so scripts may need changes |
| `--verbose`, `--progress`, `--no-progress` | ✅ | The text differs from Apple's |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ⚠️ | Tests pass, but most of those for `check` were not run (they need OpenSSL 3) |
| Windows | ⚠️ | Builds. The commands that contact Apple were not tested |
