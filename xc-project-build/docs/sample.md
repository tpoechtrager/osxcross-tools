# Getting started

Run these commands from the `xc-project-build/` directory after installing the
[build dependencies](../../README.md#building).

## Inspect a project

Build `xc-project-build` and list the targets, configurations and schemes in the sample project.  
This works without OSXCross or an Apple SDK.

```sh
make
project=tests/projects/tool/tool.xcodeproj
./xc-project-build -project "$project" -list
```

You should see a target named `tool` and two configurations, `Debug` and `Release`.  
To install `xc-project-build` and its link `xcodebuild` in `$HOME/.local/bin/`,  
run `make install PREFIX="$HOME/.local"`.

## Build the sample tool

For a macOS build, you need OSXCross with a macOS SDK.  
Put its `xcrun` and the `clang` it uses on your `PATH`.  
Replace the example path with your installation and check which SDK `xcrun` finds.

```sh
export PATH="/path/to/osxcross/target/bin:$PATH"
xcrun --show-sdk-path
```

By default, macOS builds use ad hoc signing, which needs no certificate.  
If `codesign` is already on your `PATH`, skip this step.  
Otherwise, build [codesign](../../codesign/README.md)
and set the `CODESIGN` environment variable (extension).

```sh
make -C ../codesign
export CODESIGN="$PWD/../codesign/codesign"
```

Build the `tool` target in the `Release` configuration and inspect the resulting executable.

```sh
./xc-project-build -project "$project" -target tool -configuration Release
file tests/projects/tool/build/Release/tool
```

Look for `** BUILD SUCCEEDED **` at the end of the log.  
The `file` command should identify a Mach-O executable.  
To skip signing, append `CODE_SIGNING_ALLOWED=NO` to the build command.
