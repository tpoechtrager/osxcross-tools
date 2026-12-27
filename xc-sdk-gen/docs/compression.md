# Compression, memory and speed

- [gzip or xz](#gzip-or-xz)
- [Memory and threads](#memory-and-threads)
- [Speed](#speed)
- [Reproducible tarballs](#reproducible-tarballs)

## gzip or xz

gzip is the default, because it is fast. xz makes smaller tarballs:

```sh
./xc-sdk-gen --format xz -p macos -o sdks Xcode_27.3.xip
```

| Format | macOS SDK of Xcode 27.3 | All 9 SDKs |
|---|---:|---:|
| gzip | 126 MB | 384 MB |
| xz | 68 MB | 205 MB |

OSXCross accepts both.

## Memory and threads

`xc-sdk-gen` uses all processors. If there is not enough memory, it uses fewer threads and prints a message:

```text
Using 11 threads instead of 32: about 2.9 GB of memory is available
```

With `-j`, you choose the number yourself. It is then not reduced. Try `-j 1` if the memory is not sufficient.

This is how much memory it needs for all SDKs of Xcode 27.3:

| Format | `-j 1` | `-j 4` | `-j 8` | `-j 16` |
|---|---:|---:|---:|---:|
| gzip (from `.aea`) | 0.16 GB | 0.23 GB | 0.45 GB | 0.83 GB |
| xz | 0.5 GB | 0.9 GB | 1.4 GB | 3 GB |

## Speed

Extracting all 9 SDKs of `Xcode_27.3.aea` on an AMD Ryzen 9000 with 16 cores and 32 threads takes

- 2.2 seconds with gzip
- 13.7 seconds with xz

From `Xcode_27.3.xip`, it takes 4.2 seconds with gzip.

## Reproducible tarballs

With `--reproducible`, everyone gets the same tarball from the same download:

```sh
./xc-sdk-gen --reproducible -p macos -o sdks Xcode_27.3.xip
```

- **Owner:** the user and group ID are 0.
- **Permissions:** directories and programs get the mode 0755, other files 0644.
- **Times:** all files get the time 2000-01-01 00:00 UTC.  
  With `SOURCE_DATE_EPOCH=<seconds>`, files keep their time, but none is newer than the given one.

The number of threads does not change the tarball.
