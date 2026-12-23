# Build

```sh
make                  # ./productsign
make check            # the tests (needs Python 3 and the openssl tool)
./check_coding_style.sh
```

See [build requirements](../../README.md#building) and
[compression library settings](../../common/docs/building.md#variables-of-the-formats-library).

The MinGW build has been compiled but has not been tested on Windows.

## Apple issuer certificates

The build downloads the Apple intermediates and caches them for subsequent builds.  
With `OFFLINE=1`, provide the certificate files in the download cache or in the directory set by `APPLE_ROOTS_SOURCE`.  
See the [certificate manifests and build options](../../common/formats/third_party/apple-roots/README.md).
