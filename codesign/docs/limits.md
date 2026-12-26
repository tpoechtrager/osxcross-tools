# Known limits

- **Notarization:** `codesign` cannot notarize software or check whether it is notarized (`--check-notarization`).
- **Keychains:** certificates and keys must be in [files](identities.md#file-formats).
- **Running processes:** `codesign` only works with files. It does not accept a process ID, and `-h` does not work.
- **Signature database:** `--detached-database` does not work. Use a [detached signature](detached-signatures.md).
- **Certificates:** `codesign` does not know the trust settings of a Mac  
  and does not check whether a certificate has been revoked.
- **Scripts:** a signature of a script does not cover the program that runs the script.

An option that does not work ends with status 2.  
`--generate-entitlement-der` and `--single-threaded-signing` are accepted, but have no effect.

## Differences from Apple's tool

- **Old programs:** programs without a minimum macOS version get SHA-1 and SHA-256 hashes, as on macOS 26.  
  Apple's tool on macOS 27.3 only uses SHA-256.
- **Stricter checks:** `codesign` rejects some damaged or unusual signatures that Apple's tool accepts.
- **Removing a signature:** `--remove-signature` keeps files in `_CodeSignature/` that do not belong to the signature.  
  Apple's tool deletes them.

The [comparison with Apple's tool](development.md#comparison-with-apples-codesign) has the details.
