# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Compared with `stapler` of Xcode 27.3. Only the usage text, the exit statuses of the documentation and  
the message for a missing file could be compared, because Apple's tool asks Apple's service.

| Feature | | Notes |
|---|---|---|
| `validate` of bundles, disk images and packages | ✅ | Offline, without revocation |
| `staple --ticket` | ✅ | |
| `staple` without `--ticket` | ✅ | Asks Apple's ticket service, which Apple does not document. Tried with an app, a signed disk image and a package with a SHA-1 table of contents |
| Apps, plug-ins and kernel extensions with `Contents/` | ✅ | |
| Frameworks and iOS bundles | ❌ | |
| Signed UDIF disk images | ✅ | |
| Disk images that are not signed | ℹ️ | No way is known to check that the ticket belongs to the image |
| Encrypted disk images | ❌ | |
| Signed flat packages | ✅ | Tested with SHA-1 tables of contents |
| Packages with data behind them that is not one ticket | ℹ️ | Refused, so that nothing is dropped |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS, FreeBSD, OpenBSD | ⚠️ | Not tested |
| Windows | ⚠️ | Builds with MinGW; not run |
