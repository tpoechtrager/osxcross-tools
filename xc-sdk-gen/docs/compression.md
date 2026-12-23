# Compression and memory use

Choose gzip (the default) for speed and lower memory use, or xz for smaller tarballs.  
Both
formats work with OSXCross.  
For all 9 SDKs from `Xcode_27.3.aea`, gzip (level 6) produced
**384 MB** of tarballs and xz (level 5) produced **205 MB**, about **47% less**.

```sh
./xc-sdk-gen --format xz -p macos -o sdks Xcode_27.3.aea
```

By default, `xc-sdk-gen` starts with the number of processors and reduces the worker count
if estimated memory use exceeds 80% of available memory.  
It always uses at least one worker.  
An explicit `-j` overrides this adjustment.  
Try `-j 1` if memory is tight.

The following measurements give an idea of peak memory use when extracting all platforms
from Xcode 27.3 at the default compression levels.

| Format | `-j 1` | `-j 4` | `-j 8` | `-j 16` |
|---|---:|---:|---:|---:|
| xz | 0.5 GB | 0.9 GB | 1.4 GB | 3 GB |
| gzip (from `.aea`) | 0.16 GB | 0.23 GB | 0.45 GB | 0.83 GB |

## Reproducible tarballs

Use `--reproducible` to give files consistent metadata across builds.  
Changing `-j` does not change the compressed bytes for the same tar data and compression settings.

```sh
./xc-sdk-gen --reproducible -p macos -o release Xcode_27.3.xip
```

The owner and group IDs are zero.  
Directories, executables and symbolic links get mode `0755`, and other files get `0644`.  
All timestamps default to January 1, 2000 at 00:00 UTC.  
If you set `SOURCE_DATE_EPOCH=<seconds>`, it acts as an upper limit on timestamps.  
Entries older than that keep their original time.

## Example timings

On a 16-core AMD Ryzen 9000 series processor with 32 threads, extracting and packaging all 9 SDKs
from `Xcode_27.3.aea` took **2.2 seconds** with gzip (level 6) and **13.7 seconds** with xz (level 5).  
Both used SHA-256 verification.
