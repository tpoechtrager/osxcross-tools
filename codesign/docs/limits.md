# Known limits

- **Notarization:** `codesign` cannot notarize software or check whether it is notarized (`--check-notarization`).
- **Keychains:** certificates and keys must be in [files](identities.md#file-formats).
- **Running processes:** `codesign` only works with files. It does not accept a process ID, and `-h` does not work.
- **Signature database:** `--detached-database` does not work. Use a [detached signature](detached-signatures.md).
- **Several signatures:** `--signature-slot`, `--use-software-signing-cert` and the options for detached  
  certificates, such as `--input-detached-certificates`, are not known.
- **Requirements:** `notarized`, `legacy`, `trusted`, `anchor trusted`, named anchors and named  
  requirements need macOS. They count as not satisfied, and `-R` says so.
- **Certificates:** `codesign` does not know the trust settings of a Mac  
  and does not check whether a certificate has been revoked.
- **Scripts:** a signature of a script does not cover the program that runs the script.
- **Old programs:** as Apple's tool on macOS 27.3, `codesign` uses only SHA-256 for programs without a  
  minimum OS version, bundles without code and other files. Releases before Mac OS X 10.11.4 need  
  SHA-1 too: add `--digest-algorithm=sha1,sha256`.

An option that does not work or is not known ends with status 2.  
`--generate-entitlement-der` and `--single-threaded-signing` are accepted, but have no effect.

## Differences from Apple's tool

- **Stricter checks:** `codesign` rejects some damaged or unusual signatures that Apple's tool accepts.
- **Removing a signature:** `--remove-signature` keeps files in `_CodeSignature/` that do not belong to the signature.  
  Apple's tool deletes them.

The [comparison with Apple's tool](development.md#comparison-with-apples-codesign) has the details.
