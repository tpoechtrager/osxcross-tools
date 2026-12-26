# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| `check` for programs, directories and unpacked bundles (extension) | ✅ | Apple's tool has no such command |
| `check` for disk images, packages and archives (extension) | ❌ | unpack them first |
| `submit`, `wait`, `info`, `log`, `history` | ❌ | end with a message, status 2 |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ❔ | builds, tests not run (they need OpenSSL 3) |
| Windows | ✅ | |
