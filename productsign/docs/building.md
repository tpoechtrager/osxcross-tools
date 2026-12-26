# Building

See [Building](../../README.md#building) for the dependencies and for building all tools.  
To build only `productsign`, run `make` in its directory.

You can choose the [crypto library](../../codesign/docs/building.md#openssl), the  
[TLS library](../../codesign/docs/building.md#https) and the  
[compression libraries](../../common/docs/building.md#variables-of-the-formats-library).  
The build downloads the certificates of Apple's issuers once and keeps them.  
For a build without a network connection, see [Apple certificates](../../common/formats/third_party/apple-roots/README.md).

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `productsign.exe`.

## Tests

The tests need Python 3 and the `openssl` tool.

```sh
make check
./check_coding_style.sh
```
