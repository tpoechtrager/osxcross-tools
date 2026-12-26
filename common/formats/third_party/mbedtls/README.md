# Mbed TLS

The module `tls` uses Mbed TLS for `https` if no OpenSSL or LibreSSL works. An installed one is preferred.  
This directory is for the one that the build compiles itself. The variables are in  
[Building the libraries](../../../docs/building.md#variables-of-the-tls-library).

| File | Contents |
|---|---|
| `mbedtls.version` | Version, SHA-256 and URL of the release archive |
| `mbedtls.mk` | Compiles the C files into `libmbedtls.a` |
| `mbedtls-config.h`, `crypto-config.h` | Configuration of TLS and of its cryptographic code |

Mbed TLS is licensed under Apache-2.0 or GPL-2.0-or-later. The tools use it under the GPL.

## How it is built

`tls/tls-check.sh` runs `tls/fetch-mbedtls.sh` (which uses `../fetch.sh`) and `mbedtls.mk`.  
Then it tests the library with a connection in memory.

- The archive is kept in `third_party/mbedtls/download/`. Unpacking it needs `bzip2`.
- After a failed download, `common/obj/mbedtls-download-failed` has its time.  
  An automatic download is not tried again for 15 minutes.
- The library is in `common/obj/<target>/mbedtls-<key>/`. Later builds use it again.
- If a step fails, the build continues without `https`. An archive with a wrong checksum is not used.
- The configuration has only what a client needs: TLS 1.2 and 1.3 with ECDHE, and checking certificates.  
  It leaves out the code from other projects (Everest and p256-m), which has other licenses.
- `mbedtls.mk` lists the files that are not empty with this configuration on x86, ARM or Windows.

## Updating

1. Change `mbedtls.version`. Compare the checksum with the one on the release page.
2. Check the list of files in `mbedtls.mk`. A missing file is an undefined symbol when the test program is linked.
3. Run `make -C common check` with `ENABLE_OPENSSL=0 SYSTEM_MBEDTLS=0`, and a build for Windows.
