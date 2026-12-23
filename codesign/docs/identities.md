# Signing with a certificate

- [Make an identity available to build tools](#make-an-identity-available-to-build-tools)
- [Passwords for automated builds](#passwords-for-automated-builds)
- [Timestamps and trust](#timestamps-and-trust)

A keychain can be a file or a directory.  
If you have an exported PKCS#12 file, select the identity by name.

```sh
./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

Use a case-insensitive substring of the certificate's common name or its full SHA-1 fingerprint
(40 hexadecimal digits).  
Signing requires a certificate that is valid now and permits code signing.  
Self-signed signing certificates are accepted.  
If the file contains just one identity, you can pass its path directly to `-s` (extension).

```sh
./codesign -s identity.pem Example.app
```

An export containing only the signing identity is enough for Apple's Developer ID (G1 and G2) and Worldwide Developer Relations (G2 through G6) issuers.  
The corresponding intermediates and two Apple roots are built in (extension).  
`codesign` checks certificates from your files first. For other issuers, supply the certificates through the self-signed root.

If an issuer is missing, `codesign` names it and lists any password-protected keychain files it skipped.  
Apple publishes its certificates on the [certificate authority page](https://www.apple.com/certificateauthority/).

## Make an identity available to build tools

If your build runs `codesign -s "Apple Development"` without `--keychain`, put the identity in
the default search directory.  
Make sure the build can find the installed `codesign` in `PATH`.

```sh
keychains="${XDG_CONFIG_HOME:-$HOME/.config}/osxcross/keychains"
mkdir -p "$keychains"
cp identity.p12 "$keychains/"
```

The search combines keys and certificates from all recognized files in the directory.  
You can keep intermediate certificates in separate files.

| Format | File extensions | Contents |
|---|---|---|
| PKCS#12 | `.p12`, `.pfx` | An exported identity |
| PEM | `.pem`, `.key`, `.crt` | Private keys or certificates |
| DER | `.cer`, `.der` | A certificate, such as one downloaded from Apple |

A private key must be an RSA or P-256 key.  
The `openssl` tool of macOS writes P-256 keys with the parameters of the curve instead of its name.  
`codesign` reads such a key, which macOS cannot import.  
A certificate must name the curve: macOS does not trust one with the parameters, and `codesign`
finds no identity for it.  
`openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -pkeyopt
ec_param_enc:named_curve` makes a key that names it, so that requests made with it do too.

## Passwords for automated builds

If the only matching identity is in a password-protected PKCS#12 file, `codesign` prompts
for the password at the terminal.  
For unattended builds, set one of these variables.

| Variable | Effect |
|---|---|
| `OSXCROSS_CODESIGN_PASSWORD_FILE=<path>` (extension) | Read the password from a file, removing one trailing LF or CRLF. |
| `OSXCROSS_CODESIGN_PASSWORD=<password>` (extension) | Read the password from the environment, for example from a CI secret. |

Prefer a secret file readable only by the build account.  
The same password is tried once per locked file.  
A wrong password stops the build without prompting.

```sh
OSXCROSS_CODESIGN_PASSWORD_FILE=/run/secrets/signing-password \
  ./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

## Timestamps and trust

For a Developer ID Application identity, `codesign` automatically requests a signed timestamp
from Apple's RFC 3161 service at `http://timestamp.apple.com/ts01`.  
The service receives a SHA-256 hash of the signature.  
The request times out after 15 seconds.

- `--timestamp` requests a timestamp for other certificate types.
- `--timestamp=<URL>` selects another service.  
  Only plain HTTP is supported.
- `--timestamp=none` disables the request.  
  Ad hoc signatures never include a timestamp.

`SOURCE_DATE_EPOCH=<seconds>` (extension) sets the signing time in seconds since the Unix epoch.  
An empty value is treated as unset. When signing with a certificate, `codesign` rejects values outside years 0000 through 9999 and anything other than decimal integer seconds, with an optional leading minus.  
It does not set the time returned by the timestamp service.

Verification checks the CMS signature and a complete chain that is valid for code signing.  
A self-signed root can satisfy the chain check without being trusted by macOS.  
Use a requirement such as `anchor apple` for Apple's own software, `anchor apple generic` for Apple-rooted identities including developers, or `certificate root = H"..."` for a specific root.

With a timestamp, certificates must have been valid at the timestamp time.  
Without one, expired certificates are accepted unless the signature requires expiration checks through `-o expires`.  
An Apple-rooted signing chain requires a timestamp from an Apple-rooted authority.  
For other chains the tool checks the timestamp signature and chain, but does not apply macOS trust settings.  
Apple's verification can reject a timestamp accepted here.

The timestamp request uses SHA-256 and has a 15-second timeout apart from name resolution.
