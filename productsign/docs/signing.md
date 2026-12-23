# Command line

The built-in Apple Developer ID (G1 and G2) and Worldwide Developer Relations (G2 through G6) intermediates and their two roots can complete an exported identity (extension).  
Certificates from your files take precedence. For other issuers, supply the chain through the self-signed root.  
If an issuer is missing, the error names it and lists any password-protected files that were skipped.

```
productsign [options] --sign <identity> <input-product-path> <output-product-path>
```

| Option | Meaning |
|---|---|
| `--sign <identity>` | The installer identity: the SHA-1 of its certificate (40 hexadecimal digits) or a part of its common name, ignoring case, or a file with one identity. Only certificates with the extended key usage of installer signing (1.2.840.113635.100.4.13 or 100.4.9) are considered, so "Developer ID Application" never matches. |
| `--keychain <path>` | A keychain: a file or a directory of files (PEM, PKCS#12, DER certificates; see [codesign](../../codesign/docs/identities.md#signing-with-a-certificate)). May be given more than once. Default: `~/.config/osxcross/keychains`. |
| `--timestamp[=none]` | `--timestamp` is the default: the CMS signature gets a time-stamp token from Apple's authority, which needs the network. `--timestamp=none` leaves it out. Other values fail, as in Apple's tool. |
| `--cert <name>` | Accepted and refused with an error: it is not implemented. |
| `--signature-size <bytes>` | Refused with an error: it is not implemented. |
| `--tool-version` | Refused with an error: it is not implemented. |

Options may be abbreviated as `getopt_long()` does.  
The options are those of Apple's productsign,
so abbreviations are ambiguous as with Apple's: `--s`, `--si` and `--sig` (`--sign`,
`--signature-size`) and `--t` (`--timestamp`, `--tool-version`).  
The messages and the exit status
(0, or 1 for every error) follow Apple's productsign on macOS 26, with the typographic
quotes of its identity message.

## Passwords and timestamps

| Variable | Meaning |
|---|---|
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE=<path>` (extension) | The password of a PKCS#12 file, from a file. |
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD=<password>` (extension) | The same, from the environment. |
| `OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL=<url>` (extension) | Another time-stamp authority (plain HTTP). |
| `SOURCE_DATE_EPOCH=<seconds>` | The signing time in decimal integer seconds, with an optional leading minus. An empty value is unset. Values outside years 0000 through 9999 and malformed values cause an error. Use with `--timestamp=none` for reproducible output. |
