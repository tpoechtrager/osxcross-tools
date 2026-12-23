# Tests

The tests use `python3` to generate sample archives.  
Reference data comes from independent
implementations, including Python's `tarfile` and `lzma` modules, `bsdtar`, GNU `cpio` and `xz`.

```sh
make check
tests/run.sh xip:
./check_coding_style.sh
```

Use `make check-cross` to check Linux and MinGW builds in the same tree.  
For coverage and mutation
testing, run [coverage.sh](../tests/scripts/coverage.sh) and [mutate.py](../tests/scripts/mutate.py).  
The [fuzz targets](../fuzz/) require `clang`.

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-sdk -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/sdk
```

The two targets are `sdk` and `tool`.  
The cpio fuzzer is in [common/fuzz](../../common/fuzz/).

Use [run-all.sh](../fuzz/run-all.sh) to run all targets and [summary.sh](../fuzz/summary.sh) to review the results.

To compare a real XIP with the output of `gen_sdk_package.sh`, use absolute paths to both files.  
Use xz to match the reference tarballs.  
Give the reference script a fresh location because it recreates its work directory.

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

Other inputs have separate reference scripts for [AEA](../tests/scripts/reference-aea.sh), [Xcode disk images](../tests/scripts/reference-dmg.sh) and
[Command Line Tools](../tests/scripts/reference-clt.sh).  
[xc-unpack](../../xc-unpack/README.md) shows and extracts the contents of a disk image.
