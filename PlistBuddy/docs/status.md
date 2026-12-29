# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Compared with `PlistBuddy` of macOS 27. A letter in the notes tells why `PlistBuddy` differs on purpose:  
(C) Apple's tool crashes, (L) it loses data or reports success after a failure, (R) its result has no  
fixed order or content.

| Feature | | Notes |
|---|---|---|
| Commands and their short forms | ✅ | |
| `-c`, `-x`, `-h`, interactive mode | ✅ | |
| `-l` | ✅ | A check before the file is opened, not a protection against other processes |
| Binary, XML, OpenStep and strings input | ✅ | Saved as XML, as Apple's tool |
| Negative or huge index in `Add` | ℹ️ | Error (C) |
| Quote without its end in a path | ℹ️ | Error (C) |
| File that cannot be read | ℹ️ | Error, never written (L) |
| File that cannot be written | ℹ️ | Apple's message with exit status 1 (L) |
| Interactive lines above 511 characters | ℹ️ | Read completely (L) |
| `Clear date`, and a binary file with a null object | ℹ️ | The file stays, Apple's tool empties it (L) |
| Order of keys in `Print` | ℹ️ | Order of the file (R) |
| Dates with `UTC` while another time zone is set | ⚠️ | Accepted, Apple's tool refuses them |
| Dates with a zone such as `+0100` | ⚠️ | Refused; Apple's tool stores a date in the year 10 |
| Time zone names in `Print` | ⚠️ | Those of the C library of the host |
| Help and parse errors | ⚠️ | Own texts |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | Cross build, tried on macOS 27 (arm64); test suite not run |
| FreeBSD | ✅ | Cross build, tried on FreeBSD 15.1; test suite not run |
| OpenBSD | ✅ | Cross build, tried on OpenBSD 8.0; test suite not run |
| Windows | ⚠️ | MinGW build, tried on Windows 11; `TZ=Europe/Vienna` gives the time of UTC; test suite not run |
