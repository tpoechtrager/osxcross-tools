# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Compared with `plutil` of macOS 27. A letter in the notes tells why `plutil` differs on purpose:  
(C) Apple's tool crashes, (L) it loses data or reports success after a failure, (R) its result has no  
fixed order or content.

| Feature | | Notes |
|---|---|---|
| Binary, XML, OpenStep and strings input | ✅ | |
| JSON input | ✅ | Not for `-lint`, as Apple's tool |
| XML, binary and JSON output | ✅ | |
| Order of keys in compact JSON and binary | ℹ️ | Order of the input, new keys last (R) |
| Bytes of binary files | ⚠️ | Equal real numbers are stored once |
| `-lint`, `-create` | ✅ | |
| `-insert`, `-replace`, `-remove`, `-extract`, `-type` | ✅ | |
| Invalid `-date` | ℹ️ | Error (C) |
| `-insert` into an empty array under a name | ℹ️ | Error, Apple's tool exits with 0 and changes nothing (L) |
| `-p` | ✅ | A set is printed as an array |
| `-p` of a UID | ℹ️ | Without the memory address (R) |
| Order of keys with `-p`, `-r`, raw, Swift and Objective-C | ⚠️ | Other scripts than Latin are sorted by code point |
| `-convert swift` and `objc` | ⚠️ | Which symbols are dropped from variable names is approximated |
| Swift and Objective-C output in a compiler | ⚠️ | Tried with Swift 6.4 and Apple clang 21. Swift rejects an empty root collection, written as Apple's tool does; dates and data need `import Foundation` |
| Escapes in Swift and Objective-C strings | ℹ️ | Line breaks and backslashes are escaped, in Swift also tabs and the other ASCII control characters (L) |
| Real numbers in Swift and Objective-C | ℹ️ | Written exactly where six decimals would change the value (L) |
| `-convert objc -header` | ℹ️ | Error if the header would replace the source (L) |
| Text of parse errors | ⚠️ | Own text |
| Nesting | ⚠️ | Up to 64 levels |
| File that holds only `bplist00` | ℹ️ | Error |
| Writing a file | ℹ️ | In place, links and permissions stay. A power failure during the write can leave a damaged file |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | Cross build, tried on macOS 27 (arm64); test suite not run |
| FreeBSD | ✅ | Cross build, tried on FreeBSD 15.1; test suite not run |
| OpenBSD | ✅ | Cross build, tried on OpenBSD 8.0; test suite not run |
| Windows | ⚠️ | MinGW build, tried on Windows 11; `TZ=Europe/Vienna` gives the time of UTC; test suite not run |
