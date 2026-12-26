# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

| Feature | | Notes |
|---|---|---|
| Requirement as `=<text>`, file or standard input (`-r`) | ✅ | text and binary form |
| Requirement language | ✅ | same bytes and text as Apple's tool for 456 test texts |
| Requirement sets (`designated => ...`) | ✅ | |
| Text output (`-t`) and binary output (`-b`) | ✅ | with both, only the text, as Apple's tool |
| Verbose output (`-v`) | ✅ | |
| Messages for syntax errors | ⚠️ | other words, no line and column |
| Damaged binary requirements | ⚠️ | refused; Apple's tool accepts an unknown operation or kind |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ❔ | never run |
| Windows | ✅ | |
