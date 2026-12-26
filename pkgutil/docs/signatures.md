# Signatures

```sh
./pkgutil --check-signature Example.pkg
```

The output shows the result after `Status:`, then the time of the timestamp and the certificates.

- [Results](#results)
- [Trusting your own certificates](#trusting-your-own-certificates)
- [Expired certificates](#expired-certificates)

## Results

| Result | Meaning | Exit status |
|---|---|---|
| `signed Apple Software` | Apple signed the package itself. | 0 |
| `signed by a developer certificate issued by Apple for distribution` | A developer signed it with a certificate from Apple, such as *Developer ID Installer*. | 0 |
| `signed by a certificate trusted on this system` | The certificate comes from an issuer that [you trust](#trusting-your-own-certificates). | 0 |
| `signed by a certificate that has since expired` | The signature is valid, but a [certificate has expired](#expired-certificates). | 1 |
| `signed by untrusted certificate` | The signature is valid, but the certificate comes from an unknown issuer. | 1 |
| `invalid signature` | The signature does not match the package or is damaged. | 1 |
| `package is invalid (checksum did not verify)` | A file in the package is damaged. | 1 |
| `no signature` | The package is not signed. | 1 |

The check does not use the network, so it does not notice that a certificate has been revoked.  
It also does not know the trust settings of a Mac.

## Trusting your own certificates

If you sign packages with your own certificates, put the root certificate into a file (PEM or DER).  
Then set `OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS` (extension) to the path of this file:

```sh
OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS=root.pem ./pkgutil --check-signature Signed.pkg
```

The file can contain several certificates.  
The signer's certificate must still be one for installer packages.

## Expired certificates

With a timestamp, the certificates only have to be valid at the time of the timestamp.  
Without one, they must be valid at the time of signing that the package claims.

Some old packages from Apple have no timestamp and an expired certificate.  
An example is the Command Line Tools for OS X 10.9.  
[`xc-unpack --verify-signature`](../../xc-unpack/docs/checks.md#signatures) accepts them and names the expired certificate.
