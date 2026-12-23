# Development

Run `make check` to build and run the [test suite](../tests/README.md).

## Source layout

| Directory | Contents |
|---|---|
| `../common/` | Shared with the other tools: Apple's signature format (`codesign/`: the indexed blobs, CodeDirectory, entitlements, launch constraints, embedded and detached signatures, requirements), byte order, hexadecimal and base64 text, files, property lists (reading XML and binary, writing XML), hashes and signatures behind one interface, with DER, certificates, PKCS#12, keychain files and CMS (`crypto/`, with the OpenSSL and builtin backends), reading Mach-O files and making room for a signature (`macho/`), regular expressions of POSIX with the behavior of macOS for the rules of CodeResources (`util/regex`), HTTP POST requests to time-stamp authorities (`http/`), the interface to the operating system (`platform/`). See [../common/README.md](../../common/README.md). |
| `src/dmg/` | The trailer of disk images (UDIF), where their signature goes, and reading it. |
| `src/policy/` | What codesign chooses and how it spells things: the option and display names of flags and hash types, the CodeDirectory that `-d` shows and the order in which it lists them. |
| `src/sign/` | Signing Mach-O files and disk images, including the executable segment flags that entitlements set. |
| `src/verify/` | Checking signatures. |
| `src/display/` | The output of `codesign -d`. |
| `src/identity/` | Finding identities in keychains (the files and the identities are read by `common/crypto/keychain/`; which files, which identity and the passwords are decided here), signing with them, checking CMS signatures. |
| `src/bundle/` | Bundles: their layout, `_CodeSignature/CodeResources` and nested code. |
| `src/program/` | The command line. |
