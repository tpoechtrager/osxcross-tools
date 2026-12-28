# Signing with a certificate

- [Choosing a certificate](#choosing-a-certificate)
- [File formats](#file-formats)
- [Making a certificate available to all builds](#making-a-certificate-available-to-all-builds)
- [Passwords in automated builds](#passwords-in-automated-builds)
- [Missing certificates of the issuer](#missing-certificates-of-the-issuer)
- [Timestamps](#timestamps)
- [Reproducible signatures](#reproducible-signatures)

You need a certificate and its private key. On a Mac, Keychain Access exports both as a `.p12` file.

```sh
./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

`codesign` asks for the password of the file.

## Choosing a certificate

`--keychain` takes a file or a directory with several files. You can repeat it.  
`-s` selects the certificate by one of these:

- a part of its name, such as `"Apple Development"`. Upper and lower case do not matter.  
  If several names contain it, the certificate with exactly this name is used.
- its SHA-1 fingerprint, with all 40 digits

If the file contains only one certificate with a key, you can pass it directly to `-s` (extension):

```sh
./codesign -s identity.pem Example.app
```

The certificate must be valid now and must be allowed to sign code. A self-signed certificate works too.  
It needs the key usage `digitalSignature` and the extended key usage `codeSigning`. Otherwise  
`codesign` prints `no identity found`.

## File formats

| Format | Extensions | Contents |
|---|---|---|
| PKCS#12 | `.p12`, `.pfx` | A certificate with its private key |
| PEM | `.pem`, `.key`, `.crt` | Private keys or certificates |
| DER | `.cer`, `.der` | A certificate, such as one downloaded from Apple |

The key and the certificate can be in separate files of the same directory.

Private keys in PEM may have a password (extension), in one of these forms:

- `BEGIN ENCRYPTED PRIVATE KEY` (PKCS#8), with PBKDF2 and AES or triple DES
- `Proc-Type: 4,ENCRYPTED`, the old form of OpenSSL, with AES or triple DES

Other algorithms, such as scrypt or Camellia, are an error.

The private key must be an RSA, P-256 or P-384 key.  
Other keys in a directory are skipped.  
If the certificate that you ask for has such a key, the error says so.  
If you create a P-256 key with `openssl`, let it store the name of the curve:

```sh
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 \
  -pkeyopt ec_param_enc:named_curve -out key.pem
```

The `openssl` of macOS stores the parameters of the curve instead by default.  
`codesign` can read such a key, but not a certificate that was made this way.

## Making a certificate available to all builds

Without `--keychain`, `codesign` looks for certificates in `~/.config/osxcross/keychains`.  
Put your file there if a build system runs `codesign` for you:

```sh
mkdir -p ~/.config/osxcross/keychains
cp identity.p12 ~/.config/osxcross/keychains/
```

If `XDG_CONFIG_HOME` is set, `codesign` uses that directory instead of `~/.config`.

## Passwords in automated builds

Set one of these variables, so that `codesign` does not ask for the password:

| Variable | Effect |
|---|---|
| `OSXCROSS_CODESIGN_PASSWORD_FILE=<path>` (extension) | Read the password from this file. A line break at the end is ignored. |
| `OSXCROSS_CODESIGN_PASSWORD=<password>` (extension) | Use this password, for example from a CI secret. |

```sh
export OSXCROSS_CODESIGN_PASSWORD_FILE=/run/secrets/signing-password
./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

A file with a password is only opened if the other files have no certificate of the name.  
`codesign` uses the same password for every file that it opens, and does not ask for another one.  
A wrong password is an error only if no other file has the certificate.

## Missing certificates of the issuer

A signature also contains the certificates of the issuer, up to the root.  
For certificates from Apple, `codesign` already has them (Developer ID and Worldwide Developer Relations).

For other issuers, put their certificates into the same directory or file.  
If one is missing, the error names it.  
Apple publishes its certificates on the [certificate authority page](https://www.apple.com/certificateauthority/).

## Timestamps

A timestamp proves when a program was signed, so its signature stays valid after the certificate expires.  
Notarization requires one.

| Option | Effect |
|---|---|
| none | Request a timestamp only for a *Developer ID Application* certificate. |
| `--timestamp` | Request a timestamp from Apple. |
| `--timestamp=<url>` | Use another service. The URL starts with `http://`, or with `https://` (extension). |
| `--timestamp=none` | Do not request a timestamp, for example without a network connection. |

The service receives a hash of the signature, not the program. A request fails after 15 seconds without an answer.  
An ad hoc signature never has a timestamp.

`http_proxy` for `http`, `https_proxy` for `https` and `no_proxy` for exceptions (extensions) select a proxy.  
Redirects are not followed.

With `https`, the certificate of the server must be valid for its host name.  
The root certificates are those of the system, or in the file that `SSL_CERT_FILE` (extension) names.  
`https` needs a [build with a TLS library](building.md#https).

## Reproducible signatures

A signature contains the time of signing. Set `SOURCE_DATE_EPOCH` (extension) to use a fixed time:

```sh
SOURCE_DATE_EPOCH=1700000000 ./codesign --timestamp=none -s identity.pem program
```

The number is the time in seconds since 1970. The result is the same on every run with an RSA key.  
With an elliptic curve key, it can differ if `codesign` was built with LibreSSL or with an OpenSSL older than 3.2.
