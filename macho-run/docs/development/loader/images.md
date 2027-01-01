# Loading images

An image is a Mach-O file in memory: the program itself, a dylib or a bundle.  
For a dynamically linked program, the loader does the work of dyld.  
It finds the dylibs, maps them, adjusts their pointers and connects the imports before the program starts.

- [Source files](#source-files)
- [Universal binaries](#universal-binaries)
- [The C library image](#the-c-library-image)
- [Finding dylibs](#finding-dylibs)
- [Fixups and binding](#fixups-and-binding)
- [Interposing](#interposing)
- [dlopen and dlclose](#dlopen-and-dlclose)
- [Tables for the runtime](#tables-for-the-runtime)

## Source files

All files are in [src/loader/macho](../../../src/loader/macho).

- **`file.cpp`:** reads thin and universal files and selects the slice.
- **`format.cpp`, `platform.cpp`:** load commands, segments, symbols and the platform.
- **`load.cpp`:** maps a static image.
- **`loader.cpp`:** `DynLoader`, the program as a whole.
- **`search-path.cpp`, `dylibs.cpp`:** find and map dylibs.
- **`symbols.cpp`:** looks up symbols.
- **`image.cpp`:** a single image and its exports.
- **`rebase.cpp`, `binding.cpp`, `chained-fixups.cpp`, `relocations.cpp`:** the pointers in an image.
- **`static-pointers.cpp`:** pointers of arm64e images that no dyld fixes up.
- **`runtime.cpp`:** the tables that the C library reads.
- **`thread-register.cpp`:** patches arm64 code that reads the thread register.
- **`dlfcn.cpp`:** `dlopen`, `dlsym` and `dlclose`.

## Universal binaries

A universal binary contains the same program for several architectures. Each version is called a slice.  
`--arch` selects one, and the loader ends with status 118 if the file does not have it.

Without `--arch`, native mode prefers the slices that the host CPU can run:

- **x86_64 host:** `x86_64h` if the CPU has the required features, then `x86_64`, then `i386`.
- **aarch64 host:** `arm64`, then the others that the CPU can run.

If there is no such slice, Unicorn runs the first one it finds in this order:  
32-bit ARM, `arm64`, `arm64e`, `arm64_32`, `x86_64`, `i386`. It does not support `x86_64h`.

Every dylib has to match the program.  
An arm64e program also accepts an arm64 dylib, and an x86_64 program prefers `x86_64h` in native mode.

## The C library image

Instead of Apple's libSystem, the loader maps the file `libsystem` from the directory of the runtime variant,  
for example `build/macho-runtime/arm64-macos`.  
If this directory does not exist, it uses the one without a platform: `build/macho-runtime/arm64` (iOS)  
or `build/macho-runtime/x86_64` (iOS simulator). A program with a minimum of macOS 10.13 or older has no  
such fallback. For `i386`, there is only the runtime for macOS, also for programs of the simulator.

A program that runs with the runtime of another platform gets a warning, and functions of its own platform  
may be missing:

```text
macho-run: warning: the runtime x86_64-macos is missing, using x86_64 (iOS simulator) instead
macho-run: build it with: MACHO_RUN_VARIANTS="x86_64:macos" make rt
```

The programs that it starts do not repeat the warning. Programs that a program of the host starts, such as  
the compilers of a build with `make`, print it each. `MACHO_RUN_QUIET=1` hides it.  
The message about undefined symbols names the missing runtime even then.  
A [release package](../../building/releases.md) cannot build runtimes and says that it does not contain it.  
It is recognized by the missing `src/macho-runtime/build-all.sh`.

`libsystem` also takes the place of some other libraries:  
`libunwind`, `libiconv.2` (unless the runtime has a real one) and `libgcc_s`.

## Finding dylibs

`DynLoader::candidates` lists the paths to try, in this order:

1. The file name in each directory of `DYLD_LIBRARY_PATH`.
2. The path in the image, with `@rpath`, `@loader_path` and `@executable_path` replaced.  
   `@rpath` stands for the paths of the image itself, then those of the images that loaded it.  
   For an image that is a symbolic link, the directory of the link's target counts, as with dyld.
3. The directories given with `--lib-dir`.
4. The runtime directory, for libraries below `/usr/lib` and `/System/Library`.  
   Only the file name counts.
5. The file name in each directory of `DYLD_FALLBACK_LIBRARY_PATH`.  
   The default is `/usr/local/lib:/usr/lib`.

A missing dylib ends the program with status 118, unless it was linked with `-weak_library`.  
For a library that the runtime could provide, the message names the build option.

## Fixups and binding

Pointers in an image have to be adjusted to its real address, and imports have to be filled in.  
Mach-O has three formats for this, and the loader supports all of them:

- **Chained fixups:** used by programs for current macOS versions.
- **Opcodes in `LC_DYLD_INFO`:** used since macOS 10.6.
- **Relocations:** used by programs for macOS 10.4 and 10.5.

Symbol lookup follows the rules of dyld. An import normally names its dylib.  
Flat and weak imports are searched in all images.

The loader binds all imports before the program starts, including lazy ones.  
A missing function therefore ends the program with status 118, even if the program never calls it.  
Missing weak imports are set to zero.

arm64e pointers are also [signed](pointer-authentication.md#signing-pointers) in this step.

## Interposing

A dylib can replace functions of other images with a `__DATA,__interpose` section.  
The loader fixes up these dylibs first and then uses their replacements for the imports of all other images.  
Only dylibs that are loaded at startup can do this.

Calls inside the C library do not go through imports, so they need extra work.  
For the functions in [interposable.c](../../../src/macho-runtime/dyld/interposable.c), the C library uses  
a pointer named `mrun_interpose_<function>`, which the loader changes.  
This way, AddressSanitizer also sees the memory that `strdup` or `getline` allocate.

## dlopen and dlclose

`dlopen` in the C library asks the loader with a private system call.  
The loader uses the same code as at startup, but the initializers have to run in the program:

1. The loader maps and binds the image and the dylibs that it needs.  
   If something is missing, it removes all of them again.
2. It returns the list of initializers.
3. The C library runs them.

`dlclose` takes two calls. The first returns the terminators, and the C library runs them.  
The second unmaps the images that nobody uses any more. Images that were loaded at startup always stay.  
So do images with thread-local variables, as on macOS.

One recursive lock protects both functions, including the time when initializers run.  
Functions that run no code of an image, such as `dladdr`, do not take it.

The code is in [dlfcn.c](../../../src/macho-runtime/dyld/dlfcn.c) in the runtime and [dlfcn.cpp](../../../src/loader/macho/dlfcn.cpp) in the loader.

## Tables for the runtime

The C library needs to know the images, for example for `_dyld_get_image_header`, thread-local variables  
and C++ exceptions. The loader writes this information into tables in the C library:

- `mrun_images`: address, slide and path of each image
- `mrun_dep_init`: initializers of the dylibs
- `mrun_tls_info`: thread-local variables

Each table has 256 entries, and the loader prints a warning if one is full.  

On x86_64, `%gs:-24` of a thread leads to its own table with the blocks of its thread-local variables, one for each image.  
The first access through a descriptor writes the place of the image in this table into its `key`.  
Later accesses in `__tlv_bootstrap` read the block from the table without a call of the C library.
