# Tests

- [Running the tests](#running-the-tests)
- [Fuzzing](#fuzzing)
- [Comparing with OSXCross](#comparing-with-osxcross)

## Running the tests

```sh
make check
tests/run.sh xip:            # only the tests of xip
./check_coding_style.sh
```

The tests create small archives with `python3`.  
The expected data comes from other programs: Python's `tarfile` and `lzma`, `bsdtar`, GNU `cpio` and `xz`.

`make check-cross` builds for Linux and MinGW in the same tree.  
[coverage.sh](../tests/scripts/coverage.sh) shows which code the tests reach.  
[mutate.py](../tests/scripts/mutate.py) adds bugs and checks that the tests find them.

## Fuzzing

The two [fuzz targets](../fuzz/) `sdk` and `tool` need `clang`:

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-sdk -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/sdk
```

[run-all.sh](../fuzz/run-all.sh) runs all targets, and [summary.sh](../fuzz/summary.sh) shows the results.  
The targets of the archive formats are in [common/fuzz](../../common/fuzz/README.md).

## Comparing with OSXCross

This compares the SDKs of a real `.xip` with those of `gen_sdk_package.sh`.  
Use absolute paths and a new directory, because the script deletes its work directory.

```sh
xip=/path/to/Xcode_27.3.xip
script=/path/to/osxcross/tools/gen_sdk_package.sh
work=$(mktemp -d)
tests/scripts/reference.sh "$xip" "$work/ref" "$script"
./xc-sdk-gen --format xz -o "$work/out" "$xip"
for file in "$work/ref/out/"*.tar.xz; do
    tests/scripts/compare-tars.py "$file" "$work/out/$(basename "$file")"
done
```

Other scripts do the same for [AEA](../tests/scripts/reference-aea.sh), [disk images of Xcode](../tests/scripts/reference-dmg.sh)  
and the [Command Line Tools](../tests/scripts/reference-clt.sh).

Xcode 1.0, 1.5 (MacBinary), 2.2.1, 2.3, 2.4, 2.4.1, 2.5 and the legacy tools 7K594 were compared  
with the files that `gzip -dc Archive.pax.gz | bsdtar` extracts from the same packages.

The `.aea` and `.xip` of Xcode 27.3 are different builds. Their SDKs differ in 13 empty directories, 8 Mach-O files,  
the modes of some directories and links, and all times.
