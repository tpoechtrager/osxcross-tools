# xc-sdk-gen

Makes the SDK tarballs for OSXCross's `build.sh` (`MacOSX27.3.sdk.tar.gz` and so on) straight
from an Xcode `.xip`, `.aea` or `.dmg` (Xcode 1.x to 27 and later) or a Command Line Tools `.dmg`. It reads the file once or
twice and writes the tarballs, without extracting the Xcode to disk (which takes 40 GB and more for
a recent Xcode). It also reads an Xcode or the Command Line Tools that are installed, as a
directory; on a Mac it finds them itself.
It is a replacement for `tools/gen_sdk_package_pbzx.sh` and `gen_sdk_package_p7zip.sh` of
OSXCross, and the tarballs have the same content as those of `tools/gen_sdk_package.sh`. The kind
of the input is told by its bytes, not by the name of the file.

## Build

```sh
make                  # ./xc-sdk-gen
make check            # the tests (needs Python 3)
./check_coding_style.sh
```

The build needs a C++11 compiler, GNU make and a C compiler. It uses liblzma, libdeflate and libbz2,
either the ones of the system or the pinned versions, which it downloads once and builds
(see [../common/formats/third_party/README.md](../common/formats/third_party/README.md)). Windows binaries are built on Linux with
`make CXX=x86_64-w64-mingw32-g++` and always build the pinned versions. There are no other
dependencies: the readers of XAR, pbzx and cpio and the writer of tar are part of the tool.

The variables that choose the libraries (`SYSTEM_LZMA`, `SYSTEM_LIBDEFLATE`, `SYSTEM_BZIP2`,
`XZ_SOURCE`, `LIBDEFLATE_SOURCE`, `BZIP2_SOURCE`, `HOST_CXX`, `OWN_SHASUM`) are described in
[../common/README.md](../common/README.md#variables-of-the-formats-library). The build prints
one line for each library that says which one it uses and why.

The checksums (SHA-1 of an archive, SHA-256 of AEA segments) are computed by `common/crypto`: with
OpenSSL 3.0 or later or LibreSSL if the build finds a working one, else with the builtin code.
`ENABLE_OPENSSL=auto|1|0` and the other variables of
[../common/README.md](../common/README.md#variables-of-the-crypto-library) choose; the build prints
`crypto: openssl (...)` or `crypto: builtin (...)`. `OSXCROSS_TOOLS_CRYPTO=openssl|builtin` selects
one at run time if both are built in.

## Usage

```sh
xc-sdk-gen Xcode_27.3.xip                          # the SDKs of all platforms, here in the current directory
xc-sdk-gen -p macos Xcode_27.3.xip                 # only MacOSX27.3.sdk.tar.gz
xc-sdk-gen --format xz -p macos Xcode_27.3.aea     # MacOSX27.3.sdk.tar.xz, smaller, much slower to write
xc-sdk-gen -o sdks Xcode_27.3.xip                  # all platforms into sdks/
xc-sdk-gen --list Xcode_27.3.xip                   # which SDKs are in the .xip
xc-sdk-gen /Applications/Xcode.app                 # an installed Xcode (a directory)
xc-sdk-gen -p macos /Library/Developer/CommandLineTools   # the installed Command Line Tools
xc-sdk-gen -p macos                                # macOS only: the installed Xcode is searched
```

`--list` prints the SDKs one for each line with the `-p` option that selects each:

```
Xcode.app has 9 SDKs:
  MacOSX27.3.sdk             -p macos
  iPhoneOS27.3.sdk           -p ios
  ...
```

For an installed Command Line Tools directory (the first lines go to the standard error):

```
$ xc-sdk-gen --list
Using /Library/Developer/CommandLineTools (Command Line Tools, no Xcode is installed)
Reading /Library/Developer/CommandLineTools (Command Line Tools)
The Command Line Tools has 2 SDKs:
  MacOSX15.4.sdk   -p macos
  MacOSX26.2.sdk   -p macos
```

```
xc-sdk-gen [options] [<input.xip|input.aea|input.dmg|directory>...]

  -o, --output-dir <dir>  where the tarballs go (default: the current directory)
  -p, --platform <list>   comma-separated: macos, ios, ios-simulator, tvos, tvos-simulator,
                          watchos, watchos-simulator, xros, xros-simulator, or all
                          (default: all)
  -l, --list              list the SDKs in the input and write nothing
  -j, --jobs <n>          number of threads, as given (default: the number of processors,
                          fewer if the available memory is not enough)
      --format <gz|xz>    compression of the tarballs: gzip (.tar.gz, default) or xz (.tar.xz,
                          35 to 47% smaller, much slower)
      --level <n>         compression level: 1 to 12 for gz (default: 6), 0 to 9 for xz
                          (default: 5)
      --reproducible      the same output for the same input on every machine
      --full-scan         decode all of the Content, not only the parts with the SDKs
      --full-index        .aea: read all segments in the first pass, not only those with the
                          SDKs (the result is the same)
      --no-verify         do not check the checksum of the input (the SHA-1 of an .xip, the
                          SHA-256 of each segment of an .aea); faster, but a damaged download
                          is not noticed
  -f, --force             overwrite existing tarballs
  -v, --verbose           say more about what is done; -vv says even more
  -q, --quiet             print errors only
  -h, --help              print this help
      --version           print the version
```

- The input may be a directory: an Xcode application (`Xcode.app` or any `Xcode*.app`), its
  `Contents/Developer` directory, or the Command Line Tools (`/Library/Developer/CommandLineTools`
  or a copy, or a directory with `Library/Developer/CommandLineTools` in it). It works on Linux and
  the BSDs for a tree that was copied or mounted. The tarballs have the content that the `.xip` or
  `.dmg` of the same version gives: the same SDK choice and aliases, the libc++ headers of the
  toolchain (`usr/include/c++/v1` of the tools) for an SDK without them, the manual pages of the
  toolchain for the SDK of macOS (not from the Command Line Tools, as with their `.dmg`), and only
  the SDK of macOS from the Command Line Tools. Hard links are copies and symbolic links stay links.
  Owner, mode and time are those of the files, so a tree that was copied as another user has that
  user as owner (`--reproducible` sets them). Files that APFS stores compressed are read through
  the file system. Windows does not read directories: it says so.
- On macOS, `xc-sdk-gen` without an input takes the first of these: `DEVELOPER_DIR` (an Xcode or
  the Command Line Tools), the Xcode that `xcode-select` has chosen (read from
  `/var/db/xcode_select_link`; the Command Line Tools there are skipped), the newest Xcode in
  `/Applications` (by `CFBundleShortVersionString` of `Contents/version.plist`; an application with
  `beta` in its name only if there is no other), or the Command Line Tools. It says which it took
  and why, and lists the other installations that it found (`Also installed: ...`), so that
  their path can be given. `/Volumes` is not searched. On other systems no input is a usage error.
- What the tool says goes to the standard error (the listing of `--list` goes to the standard
  output). By default it is one line for each stage and for each tarball (here with `--format xz`):

  ```
  Reading Xcode_27.3.xip (2.07 GB)
  Threads: 8, xz blocks of 24 MiB, memory: up to 2.27 GB
  Found 9 SDKs in Xcode.app, writing all to /home/me/sdks:
    MacOSX27.3.sdk             write
    iPhoneOS27.3.sdk           write
    iPhoneSimulator27.3.sdk    write
    ...
  Wrote /home/me/sdks/MacOSX27.3.sdk.tar.xz (74.6 MB, 52980 entries, 305 MB/s)
  Wrote /home/me/sdks/iPhoneOS27.3.sdk.tar.xz (20.3 MB, 10465 entries, 11.5 MB/s)
  ...
  Checksum of the input (SHA-1): ok
  Done: 9 tarballs, 252 MB, in 28.7 s (8 threads)
  ```

  On a terminal that understands ANSI escape sequences (on Windows, 10 and later), the list of
  the SDKs is a table that is rewritten in place while the tarballs are written, with the state of
  each SDK (waiting, extracting, compressing with the percent, done), the tar data and the
  compressed size so far and the speed in tar data per second, and under it a progress line with
  the percent and the speed of the whole run and how much of the data is compressed:

  ```
  MacOSX10.6.sdk           extracting          249 MB ->  36.1 MB  22.3 MB/s
  iPhoneSimulator5.1.sdk   compressing 41%    1.28 GB ->   493 MB
  Extracting: 99% (1.95 GB of 1.96 GB), 45.1 MB/s, 1.1 GB of 1.9 GB compressed, 12 blocks running
  ```

  The table is redrawn four times a second at most. A terminal without escape sequences gets the
  progress line only. On a file or a pipe there is neither, and no carriage return or escape
  sequence: the line of each tarball ("Wrote ... (74.6 MB, 52980 entries, 305 MB/s)") has the
  average speed of the tar data from the first to the last block.

  `-v` adds the numbers behind the lines: the size and the order of the entries, the
  passes over the chunks (decoded, skipped, bytes read), the threads and the memory that the
  tool needs at most, what goes into each SDK (a table with the platform, the size, the origin of the libc++ headers and
  the manual pages; `--list -v` prints it too) and the
  size of each tarball before and after compression. `-vv` also prints the runs of chunks that
  are decoded. `-q` prints nothing but errors (and a warning is not an error). The tarballs are
  the same whatever is said.
- The names are those of `gen_sdk_package.sh`: for each SDK of a platform, the alias in the SDKs
  directory with the most version components (`MacOSX27.3.sdk` and not `MacOSX27.sdk`), and the
  top directory of the tarball has the name of the file. `build.sh` takes them as they are. An SDK
  that has no alias with a version in its name is not packed. A platform that the Xcode does not
  have is a warning, except macOS, which is an error.
- The libc++ headers of the toolchain are added to an SDK that has none of its own, and the manual
  pages of the toolchain to the SDK of macOS, as `gen_sdk_package.sh` does; files of the
  toolchain replace files of the SDK with the same path.
  Unlike the script, the tool makes the directory `usr/include/c++` only where it adds libc++
  headers: an SDK without libc++ headers and without a toolchain to take them from gets no empty
  directory (an SDK that has the directory keeps it).
- Hard links become copies, as with `cp -R`.
- A path inside an SDK that has a `..` component or starts with `/` is an error for every kind of
  input, so that a tarball cannot name a file outside the SDK. The targets of symbolic links are
  not checked: SDKs have legitimate links such as `../../..`. An entry with an absolute path is not
  part of an SDK and is ignored.
- The target of a symbolic link of the input may have 4096 bytes at most (the bodies are held in
  memory); a longer one is an error.
- `--reproducible`: owner 0:0 without names, modes 0755 for directories, executables and symbolic
  links and 0644 for the rest, all times set to `SOURCE_DATE_EPOCH` (or at most that time for the
  times in the archive, if it is set) or else to 2000-01-01 00:00:00 UTC. Without the option,
  modes, times and owner ids are those of the archive. The bytes of a tarball do not depend on
  `-j` in either mode.
- `--format gz` writes gzip files (written by libdeflate): the data is cut into blocks of 4 MiB,
  each compressed on its own into one gzip member (no name, time 0, OS 255), and the file is the
  members one after the other, which `gzip`, `tar` and Python read as one stream. The bytes depend
  on the level only, not on `-j`. Level 6 compresses the macOS SDK of Xcode 27.3 at about 300 MB/s
  per thread to 12.6% of the tar data (xz level 5: 8.1%, at about 11 MB/s per thread); level 9
  gives 12.3% at 150 MB/s, and levels 10 to 12 are much slower for 1.5 to 3.5% less. The content of
  the `.tar.gz` files is the same as that of the `.tar.xz` files.
- The xz stream is cut into independent blocks of three times the dictionary of the level (24 MiB
  at level 5, as `xz -T` does; at most 64 MiB), which makes the bytes depend on the level only.
  `xz -t`, `xz --list` and Python's `lzma` read the files. Blocks cost a little compression
  (about 4% at level 5) against one stream, and let all threads work on one tarball.
- `-j` is the number of threads that decode and encode together, and an explicit `-j N` is used
  as given. The decoders of the chunks and the encoders of the xz blocks of all tarballs share
  this many slots, so no thread idles while one tarball (macOS) is still running, and every chunk
  is decoded once in the second pass. The SHA-1 check of the input is started first and runs
  beside the index pass and what is left of it beside the second pass; it is one of the `-j`
  threads, and with `-j1` it runs first, by itself. The main thread, which reads the cpio entries
  and writes the tar headers, is not counted. The bytes of the tarballs do not depend on `-j`.
- Without `-j` the tool uses all processors, and fewer if the memory would not be enough: it
  estimates the peak memory for that many threads (see "Limits": about 300 MB plus 150 MB for each
  thread at level 5), asks the system how much memory is available (what can be used without
  swapping, including the page cache: `MemAvailable` on Linux, free and inactive pages on macOS and
  the BSDs, `ullAvailPhys` on Windows) and takes the largest number of threads whose estimate fits
  into 80% of it, at least one. The memory is the smaller of the available memory and what the
  process can address: 2 GiB with 32-bit pointers (half of the address space), and the
  `RLIMIT_AS` and `RLIMIT_DATA` limits on POSIX systems. When it lowers the number it says so
  ("Using 11 threads instead of 32: about 2.9 GB of memory is available"); `-v` shows the estimate,
  the available memory and the limit of the process if it is the smaller one, and also says if the
  system does not tell. An explicit `-j` is used as given; if its estimate does not fit, the tool
  prints a warning and goes on.
- The checksum of the input: the XAR table of contents of an `.xip` is always checked against its
  SHA-1 (it is tiny), and the SHA-1 of the Content, which is the only protection against a damaged
  download because the xz chunks have no check of their own, unless `--no-verify` is given: then
  the file is not read a second time, and the output says "Checksum of the input: not checked
  (--no-verify)". The tarballs are the same with and without it. If the check takes longer than the
  writing, the tool says "Verifying the checksum of the input" (with the percent on a terminal) and
  "Finishing the tarballs" rather than seem to hang.
- An existing tarball is not overwritten without `-f`. If a run fails, the tarballs that it
  started are deleted. With `-f`, a tarball (and a package copied from a disk image of Xcode 3.2)
  is written over the old file, whose content is lost when the tool starts to write, and a failed
  run deletes it. There is no rollback. The packages of the installer for Lion are different: each
  is written to a temporary file and replaces the old file by a rename, so the old file is never
  missing. If a later package fails, the packages that replaced files stay (complete and
  verified) and only the files that did not exist before are deleted.
- Exit status: 0, 1 for an error while working (the message says which file), 2 for a mistake on the
  command line.

## How it works

The Content of an `.xip` is a cpio archive in chunks of 16 MiB that are compressed on their own
(pbzx). The order of the entries depends on the Xcode (a tree up to Xcode 12, all directories
first and then the files sorted by name in Xcode 16), and the names of the SDKs, whether they
have libc++ headers and where their files are is known only after reading the archive. So the tool
reads it twice:

1. The index pass decodes all chunks with all threads, reads the cpio headers (the data is
   skipped), and checks the SHA-1 of the Content against the checksum in the XAR table of
   contents on another thread: the xz chunks have no check of their own, so this is the only
   protection against a damaged download. A mismatch is an error. It records the SDK directories
   and their aliases, the files of the toolchain that go into the SDKs (a few MB, kept in
   memory), and for each chunk which SDKs have entries in it.
2. The second pass decodes only the chunks that have entries of the SDKs that are made (about half
   in Xcode 27.3 when all platforms are made, less for fewer; `--full-scan` decodes all of them),
   routes the entries to the tarballs, cuts each tar stream into blocks and compresses the blocks
   on a pool of threads that all tarballs share. The thread that finishes the next block of a
   file in order writes it.

Hard links in the archive: only the first link of a file (in the order of the archive) has the
data, the others have the bytes `NULLcanary` and zeros, which `cpio -i` replaces by a link. The
tool writes the data to every tarball and path that has a link.

## Apple Encrypted Archives

An `.aea` (the form of Xcode after 27.3) is a file of segments of 16 MiB that are compressed on
their own (xz, or stored raw), each with its SHA-256 in a table, with an Apple Archive in them:
records with the path, type, mode and data of each entry, sorted by the bytes of the path. Only
profile 0 (signed, not encrypted) is read; the signature and the MACs need keys and are not
checked. The tool checks the SHA-256 of every segment that it decodes, and a mismatch is an error. `--no-verify` leaves it out.

The segments are used like the chunks of an `.xip`, with differences that come from the archive:

- Hard links are files that have their data, so there is nothing to look up for them.
- There are no times. The entries get the time of the run (taken once, the same for all entries,
  as extracting the archive would give); with `--reproducible` the usual rule applies.
- Because the records are sorted by path, everything below a path is one range. The first pass
  does not decode all segments: it reads the first record of every 8th segment, narrows down where
  the SDKs of the platforms and the files of the toolchain that go into them begin and end, and
  decodes only the segments in between (418 of 624 segments in Xcode 27.3 for all platforms: 227
  to find the ranges and 191 in them). It checks the order that it relies on (the sampled records and the records that it
  reads must increase) and reads all segments instead if they do not (also for a file of fewer
  than 16 segments). `--full-index` always reads all segments.
- The `.aea` of Xcode 27.3 is not the same build as its `.xip`: the SDKs differ in 13 empty
  directories, 8 Mach-O files, the modes of some directories and links, and the times.

## Disk images

A `.dmg` is a UDIF container (blocks of a disk that are compressed on their own) with an Apple
partition map or GUID partition table and an HFS+ volume. The tool reads the volume directly:
it walks the catalog twice, first to find the SDKs, the aliases and the files of the toolchain
that go into them, then to write them (the files of an SDK are read by several threads and put
into the tarballs in the order of the catalog). A hard link is read as a copy of its file, a
symbolic link stays a link, and the files that macOS compresses (HFS compression) are decoded.
Xcode 4.3 and later have the SDKs in `Xcode.app/Contents/Developer/Platforms/`, as an `.xip`
does. Older images (Xcode 3.2 and earlier) have the SDK of macOS in an installer package
`Packages/MacOSX10.6.pkg`, which `gen_sdk_package.sh` copies as it is; the tool does the same and
writes the `.pkg` (not a tarball) into the output directory.

The DVDs of Xcode 1 and 2 have bundles there instead of files
(`Packages/MacOSX10.4.Universal.pkg/Contents/Archive.pax.gz`, in `Packages/Packages` for Xcode 2.5).
`gen_sdk_package.sh` gives an error for them; the tool goes beyond it. The archive is a gzip stream
of an odc cpio archive with the SDK in `Developer/SDKs/<name>.sdk` (`SDKs/<name>.sdk` in Xcode 2.5).
The tool reads each archive twice, to find the SDKs and to write them, in one pass each with a
memory that does not depend on the size, and writes a tarball for each SDK named after its
directory (`MacOSX10.1.5.sdk.tar.xz`, `MacOSX10.4u.sdk.tar.xz`), like for any other Xcode. These
Xcodes have no libc++ headers and no manual pages to add, so the tarball has what the package
has. The links of a file are
copies in the tarball, as for any Xcode, whichever link of the file has the data: every link (odc,
as these DVDs have it), the last one (newc), the first one or any other, also a link that is outside
the SDK. The sizes tell which: if exactly one link has data, the others get a copy of it, written
when it is read and skipped where they are, without holding the data. A link without data next to
several links with data is an error, as it is not known which data it should get. At most 524288
hard-linked files and as many links without data are tracked. Tried: Xcode 1.0, 1.5 (a MacBinary file), the legacy tools 7K594, 2.2.1, 2.3, 2.4, 2.4.1 and
2.5, whose tarballs equal `gzip -dc Archive.pax.gz | bsdtar` of the same packages.

The App Store installer of Xcode 4.1 and 4.2 for Lion (`installxcode_41_lion.dmg`) has one file,
`InstallXcodeLion.pkg`, a flat package whose payload is a gzip stream of a cpio archive with
`Applications/Install Xcode.app`. The tool reads the stream once (the memory does not depend on its
size of 3 GB), checks the SHA-1 of the payload against the table of the package and copies the
installer packages of the SDKs from `Contents/Resources/Packages` (`MacOSX10.6.pkg`,
`MacOSX10.7.pkg`) as they are, like those of Xcode 3.2. Each package is written to a file of its
own in the output directory, under a name that starts with a dot, while the payload is read, and
gets its name when the stream has ended and the checksum is right. The file is created new: a file or a link with that name in the directory is never
opened or deleted (the name gets a number instead), and the files that the run made are deleted if
it fails. A package whose table has no SHA-1 of the payload (missing, not 40 digits, or of
another kind) is an error, unless `--no-verify` is given. Xcode 4.1 takes about 25 s and 12 MB on
the machine of the tests.

An old download may be a MacBinary file (`xcode_tools_1.5_cd.dmg.bin`): a header of 128 bytes in
front of the disk image. The tool recognizes MacBinary II and III by the CRC of the header and reads
the data fork as the image; a resource fork is ignored.

## Command Line Tools

A Command Line Tools `.dmg` has an installer package, a XAR archive of flat packages, whose
`Payload` files are cpio archives in pbzx chunks (the tools of Xcode 8.0 and later). The SDK of
macOS is in two packages from the tools of Xcode 11 (the newer and the older SDK), in one before,
and the libc++ headers, for an SDK that has none of its own, are in the package of the executables.
The tool reads the table of the package from the volume, finds the payloads that hold SDKs by their
first entries (the executables and the other packages are not read, except for the libc++
headers), checks the SHA-1 of each package that it reads against the table (not with
`--no-verify`) and writes the SDKs like the script `gen_sdk_package_tools_dmg.sh` with
`gen_sdk_package_tools.sh`: the SDK directory with the name that has the most version components,
the libc++ headers of `usr/include/c++/v1` of the tools in an SDK without them, no manual pages.
The kind of the image is told by its content (a package `Command Line Tools*.pkg` and no Xcode).
Every hard link in these archives has its data, so there is nothing to look up.

The tools of Xcode 9 for macOS 10.13 have no such package. The root of the volume holds a flat
package for each part (`CLTools_SDK_macOS1013.pkg`, `CLTools_Executables.pkg`, ...), each with its
own table and the SHA-1 of its payload. The tool takes the packages `CLTools_*.pkg` of the root for
these tools and reads them the same way. `ChecksumInfo.plist` is not read: the checksum in the table
of each package is the one that is checked.

- The tools have the SDK of macOS only: `-p` with another platform is an error.
- The tools before Xcode 8.2 have no SDK, and the tool says so and stops. Their images (the ones of
  2012 to Xcode 7.3.1 with gzip or bzip2 payloads, and Xcode 8.0 and 8.1 with pbzx payloads) install
  their headers into `/usr` and `/System/Library/Frameworks`. They have no `libSystem` library or
  `.tbd` file and no framework binaries, so nothing can link against them. The tool takes an
  image for one with an SDK if a pbzx payload of its package starts with the directory
  `Library/Developer/CommandLineTools/SDKs`; it does not decode gzip and bzip2 payloads. Use the
  tools of Xcode 8.2 (macOS 10.11 or 10.12) or later, or a full Xcode.
- Xcode 11.3.1 and later have two SDKs, and both are written (`MacOSX10.15.sdk.tar.xz` and
  `MacOSX10.14.sdk.tar.xz`), as `gen_sdk_package.sh` does.

## Installed Xcode and Command Line Tools

A directory is walked twice like the volume of a disk image, with `platform::walkTree()` (the
platform layer has the POSIX `lstat` and `readlink` calls). The entries get the paths that an `.xip`
has (`Xcode.app/Contents/Developer/Platforms/...`), so that the index, the plan and the router of
the other inputs are used; the Command Line Tools are mapped as their `.dmg` is read
(`SDKs/` and `usr/include/c++/v1`). The first walk reads the toolchain files that go into the SDKs
and the targets of links, the second one gives the files of the SDKs that are written to a pool of
threads in the order of the walk. SDKs that are not written are not entered. Memory depends on `-j`
as for a disk image.

## Limits

- With `--format gz` the memory is much smaller: a block is 4 MiB and the state of an encoder
  0.2 to 8.6 MiB (libdeflate, levels 1 and 10 to 12). Xcode 27.3 from an `.aea` with all
  platforms: 0.16 GB at `-j1`, 0.23 GB at `-j4`, 0.45 GB at `-j8`, 0.83 GB at `-j16`. The default of `-j` uses
  this estimate too, so that a run with `--format gz` gets more threads than one with xz when the
  memory is short.
- Memory with xz depends on `-j`, not on the size of the `.xip`: about 150 MB for each slot (an encoder
  holds a block of 24 MiB at level 5 and about 94 MiB of state; at most two more blocks wait for an
  encoder) plus about 300 MB for the tarballs (a block that is being filled for each, 24 MiB) and
  the first pass. Xcode 27.3 with all platforms: 0.5 GB at `-j1`, 0.9 GB at `-j4`, 1.4 GB at
  `-j8`, 3 GB at `-j16`. A file that is a hard link inside one SDK is kept in memory while
  it is written (the largest file of an SDK, 15 MB in Xcode 27.3). The files of the toolchain that
  go into the SDKs are limited to 128 MiB.
  Each tarball also has at most `2 * j + 2` blocks that are sent to the encoders and not written yet
  (finished blocks that wait for an earlier one count); with a slow output, reading stops until a
  block is written, so the memory does not grow with the size of the input.
- At most 64 SDK directories and 1024 aliases (symbolic links in the SDKs directories) in an
  input, and 64 SDK packages in the installer for Lion. The limits are checked while the entries are
  read, so an input that exceeds them is refused without reading it to its end.
- `.xip` of Xcode 8 and later, `.aea` of profile 0 with xz segments, Command Line Tools `.dmg` of Xcode 8.2 and later, `.dmg` of Xcode 1 and later (UDIF images with zlib,
  bzip2 or ADC blocks and an HFS+ volume). HFS compression of types
  other than zlib (LZVN, LZFSE) is not read.
- A directory input is not read on Windows (the MinGW build fails with "reading a directory tree is
  not supported on Windows"). The paths are read with `lstat`, so a file system that hides the
  owner or the link count of a file shows what the system reports.
- The tarballs end with two blocks of zeros and are not padded to a multiple of 10240 bytes, as
  GNU tar pads them.

## Source layout

| Path | Contents |
|---|---|
| `src/sdk/` | what belongs to which SDK: paths of the archive, the names of SDKs, the additions of the toolchain, the platforms |
| `src/extract/` | the passes: index, plan, routing and writing, with the chunk pipeline, the walk of a disk image (`dmg`), the walk of a directory (`installed`, and `find-installed` for the search without input), the writing of a walked input (`pump`), the `.aea` input (`aea`, `aea-index`, `entry-reader`), the Command Line Tools (`clt`), the shared block encoder pool, the thread budget and the SHA-1 check |
| `src/program/` | the command line |
| `tests/` | unit tests per module and tests with made-up `.xip` files; `tests/scripts/` writes the test data with Python and has the reference (`reference.sh`), the comparison of tarballs (`compare-tars.py`), `measure.py` and `mutate.py` (also for the variants of `../common/formats/`) |
| `fuzz/` | libFuzzer targets of the SDK paths and of the whole tool (`make fuzz`, needs Clang) |

The file formats and compression (`compress`, `archive`, `image`) and the libraries they use
(liblzma, libdeflate, libbz2) are in [`../common/formats/`](../common/formats/), with their tests
and fuzz targets. Code that is not tied to the tool goes to [`../common/`](../common/).
[`../AGENTS.md`](../AGENTS.md) has the rules, and the style is that of
[`../CODING_STYLE.md`](../CODING_STYLE.md).

## Tests

```sh
tests/run.sh                   # builds in tests/obj/ and runs everything (the tests of the formats: make -C ../common check)
make check-cross               # builds for Linux, then MinGW, then Linux again (objects per target)
tests/run.sh cpio              # tests with "cpio" in the name
make fuzz                      # fuzz/obj/fuzz-<target>
make -C fuzz corpus
fuzz/obj/fuzz-sdk -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/sdk
```

Coverage and bugs that the tests miss:

```sh
tests/scripts/coverage.sh                # lines and branches per file (Clang, llvm-cov), in obj-coverage/
../common/tests/scripts/coverage.sh      # the same for the formats and the rest of common/
tests/scripts/mutate.py                  # injects one bug at a time and checks that a test fails
fuzz/run-all.sh -t 3700                  # every fuzz target for an hour in the background, corpus kept
fuzz/summary.sh                          # coverage at the start and the end, runs, findings
```

Expected values come from independent tools: Python's `zlib`, `lzma`, `tarfile` and
`xml.etree`, `bsdtar`, GNU `cpio` and `tar`, the `xz` tool, and for the whole tool the rules of
`gen_sdk_package.sh` in Python (see [`tests/scripts/gen-fixtures.py`](tests/scripts/gen-fixtures.py)).
Sanitizers are on in the test build.

To compare with a real Xcode (the scripts for disk images need `../xc-unpack/xc-unpack`; `compare-udif.py` and `compare-hfs.py` compare its reading of a `.dmg` with 7z):

```sh
tests/scripts/reference.sh Xcode_27.3.xip /tmp/ref      # gen_sdk_package.sh on the SDKs of the .xip
tests/scripts/reference-aea.sh Xcode_27.3.aea /tmp/refa   # the same for an .aea (Python reads it)
tests/scripts/reference-clt.sh Command_Line_Tools_for_Xcode_27.3.dmg /tmp/refc   # for the Command Line Tools
tests/scripts/reference-dmg.sh Xcode_7.3.1.dmg /tmp/refd ../xc-unpack/xc-unpack   # for a .dmg (7z)
xc-sdk-gen -p all -o /tmp/out Xcode_27.3.xip
for f in /tmp/ref/out/*.tar.xz; do tests/scripts/compare-tars.py $f /tmp/out/$(basename $f); done
```

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license). liblzma,
libdeflate and libbz2 are linked in; see
[../common/formats/third_party/README.md](../common/formats/third_party/README.md).
