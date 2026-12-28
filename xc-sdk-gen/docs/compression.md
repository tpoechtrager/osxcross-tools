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

Times for extracting all 9 SDKs of Xcode 27.3:

| Computer | Input | Output | Time |
|---|---|---|---:|
| AMD Ryzen 9 9950X3D, CachyOS | `.aea` | gzip | 1.9 s |
| AMD Ryzen 9 9950X3D, CachyOS, with `--no-verify` | `.aea` | gzip | 1.5 s |
| AMD Ryzen 9 9950X3D, WSL 2 | `.xip` | gzip | 4.2 s |
| MacBook Air M1, macOS 27 | `.aea` | gzip | 17.4 s |

The Ryzen has 16 cores and 32 threads, the M1 has 8 cores. All of them were used.

The output of the first run:

```
thomas@cachyos:~/sdks$ ./xc-sdk-gen Xcode_27.3.aea -f
Reading Xcode_27.3.aea (2.17 GB)
Checksums of the segments (SHA-256) that were read: ok
Threads: 32, gzip blocks of 4 MiB, memory: up to 1.66 GB
Found 9 SDKs in Xcode.app, writing all to /home/thomas/sdks:
  SDK                        State           Tar data      Output  Rate
  MacOSX27.3.sdk             done              993 MB ->   126 MB  1.59 GB/s
  iPhoneOS27.3.sdk           done              230 MB ->  30.7 MB  1.81 GB/s
  iPhoneSimulator27.3.sdk    done              262 MB ->  36.5 MB  3.72 GB/s
  AppleTVOS27.3.sdk          done              229 MB ->  32.0 MB  299 MB/s
  AppleTVSimulator27.3.sdk   done              226 MB ->  32.2 MB  310 MB/s
  WatchOS27.3.sdk            done              256 MB ->  37.3 MB  664 MB/s
  WatchSimulator27.3.sdk     done              194 MB ->  27.1 MB  650 MB/s
  XROS27.3.sdk               done              209 MB ->  27.3 MB  782 MB/s
  XRSimulator27.3.sdk        done              252 MB ->  35.3 MB  1.26 GB/s
Wrote to /home/thomas/sdks
Done: 9 tarballs, 384 MB, in 1.9 s (32 threads)
```

With `--no-verify`, which skips the checksums:

```
thomas@cachyos:~/sdks$ ./xc-sdk-gen Xcode_27.3.aea -f --no-verify
Reading Xcode_27.3.aea (2.17 GB)
Checksum of the input: not checked (--no-verify)
Threads: 32, gzip blocks of 4 MiB, memory: up to 1.66 GB
Found 9 SDKs in Xcode.app, writing all to /home/thomas/sdks:
  SDK                        State           Tar data      Output  Rate
  MacOSX27.3.sdk             done              993 MB ->   126 MB  1.66 GB/s
  iPhoneOS27.3.sdk           done              230 MB ->  30.7 MB  1.80 GB/s
  iPhoneSimulator27.3.sdk    done              262 MB ->  36.5 MB  3.65 GB/s
  AppleTVOS27.3.sdk          done              229 MB ->  32.0 MB  313 MB/s
  AppleTVSimulator27.3.sdk   done              226 MB ->  32.2 MB  326 MB/s
  WatchOS27.3.sdk            done              256 MB ->  37.3 MB  688 MB/s
  WatchSimulator27.3.sdk     done              194 MB ->  27.1 MB  679 MB/s
  XROS27.3.sdk               done              209 MB ->  27.3 MB  798 MB/s
  XRSimulator27.3.sdk        done              252 MB ->  35.3 MB  1.30 GB/s
Wrote to /home/thomas/sdks
Done: 9 tarballs, 384 MB, in 1.5 s (32 threads)
```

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
