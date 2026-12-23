# osxcross-tools

Tools for working with Apple SDKs, Xcode projects, Mach-O binaries and installer packages.  
You can build each tool separately or use them together with [OSXCross](https://github.com/tpoechtrager/osxcross).

## Contents

- [Tools](#tools)
- [Building](#building)
- [Development](#development)
- [License](#license)

## Tools

| Tool | Use it to |
|---|---|
| [xc-sdk-gen](xc-sdk-gen/README.md) | Extract SDKs from Xcode and Command Line Tools downloads. |
| [xc-unpack](xc-unpack/README.md) | Browse and extract Apple archives, disk images and APFS containers. |
| [xc-project-build](xc-project-build/README.md) | Build Xcode projects and workspaces with OSXCross. |
| [codesign](codesign/README.md) | Sign and verify binaries, bundles and disk images. |
| [pkgutil](pkgutil/README.md) | Inspect, expand and reassemble installer packages. |
| [productsign](productsign/README.md) | Sign installer packages with an installer identity. |
| [macho-run](macho-run/README.md) | Run Mach-O command-line programs on Linux, natively or with CPU emulation. |

## Building

### Build dependencies

These requirements apply to all projects except [macho-run](macho-run/README.md#building), which is built separately.

- GNU `make` (`gmake` on BSD)
- `clang` or `gcc` with C++11 support
- `wget` or `curl` if any of the optional compression libraries are missing

On Debian and Ubuntu, install the build dependencies with

```sh
sudo apt install build-essential curl liblzma-dev libdeflate-dev libbz2-dev libssl-dev
```

Tools that need compression use compatible system versions of `liblzma`, `libdeflate` and `libbz2`.  
If a library is missing or fails the build checks, the build downloads and compiles it from source.

See [library options](common/docs/building.md#variables-of-the-formats-library) for offline builds.

OpenSSL (`libssl-dev`) is optional.  
If neither OpenSSL nor LibreSSL passes the build tests, the tools use the built-in crypto backend.

### Building and installing

Run these commands from the repository root.

```sh
make
make install PREFIX="$HOME/.local"
```

To build and install just `xc-sdk-gen`, run

```sh
cd xc-sdk-gen
make
make install PREFIX="$HOME/.local"
```

## Development

Run `make check` to test the six tools, their libraries and the test runner.  
Run `make -C macho-run check` separately.

| Guide | Covers |
|---|---|
| [common](common/README.md) | Choosing modules, linking libraries and adding shared code. |
| [test-framework](test-framework/README.md) | Writing and running C++ tests. |
| [Coding style](CODING_STYLE.md) | Language versions, portability and project conventions. |

## License

See [LICENSE](LICENSE) and the license files in each project.  
`macho-run` and its runtime have separate [license terms](macho-run/docs/development/licenses.md).

Apple, Xcode and macOS are trademarks of Apple Inc.  
This project is not affiliated with Apple.
