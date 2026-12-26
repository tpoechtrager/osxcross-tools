# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| `check` for programs, directories and unpacked bundles (extension) | ✅ | Apple's tool has no such command |
| `check` for disk images, packages and archives (extension) | ❌ | unpack them first |
| `wait`, `info`, `history` | ❔ | written from Apple's documentation and tested with a server of our own, **never with Apple's service** |
| `submit`, `log` | ❌ | unknown commands |
| Login with a key of App Store Connect: `--key`, `--key-id`, `--issuer` | ❔ | as `info` |
| Login with variables (extension) | ✅ | |
| Login with `--apple-id`, `--password`, `--team-id` | ❌ | ends with a message. Apple does not document it |
| `--keychain-profile`, `--keychain`, `store-credentials` | ❌ | end with a message, there is no keychain |
| `--output-format json`, `plist` | ⚠️ | Apple does not document the keys, so scripts may need changes |
| `--verbose`, `--no-progress` | ✅ | the text differs from Apple's |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ❔ | builds, tests not run (they need OpenSSL 3) |
| Windows | ⚠️ | builds. The commands that contact Apple were not tested |
