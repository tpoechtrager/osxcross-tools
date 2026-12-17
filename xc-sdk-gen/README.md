# xc-sdk-gen

Makes the SDK tarballs for OSXCross's `build.sh` (`MacOSX27.3.sdk.tar.xz` and so on) straight
from an Xcode `.xip`, without extracting it to disk.

**Status:** under construction. The build and liblzma are in place; the program does nothing
yet.

## Build

```sh
make                  # ./xc-sdk-gen
```

The build needs a C++11 compiler, GNU make and a C compiler. It downloads the source of
liblzma once (see [third_party/xz/README.md](third_party/xz/README.md); `XZ_SOURCE=<file>` for
an offline build). Windows binaries are built on Linux with `make CXX=x86_64-w64-mingw32-g++`.

## License

MIT, see [../LICENSE](../LICENSE). liblzma is built in; see
[third_party/xz/README.md](third_party/xz/README.md).
