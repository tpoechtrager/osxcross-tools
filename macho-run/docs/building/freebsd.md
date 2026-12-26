# Running on FreeBSD

FreeBSD hosts are not officially supported.  
The loader builds there, but the runtimes have to be built on Linux.

The loader also builds on OpenBSD, but programs do not run there,  
because Unicorn needs memory that is writable and executable.

On FreeBSD, `macho-run` uses Unicorn for every program, even when the binary matches the host CPU.  
Emulation is slower than native execution.

`x86_64` programs have been tested on FreeBSD 15.1.

## Build the loader

You need `gmake`, `cmake` and `git`. The Clang of the base system is sufficient.  
The first build downloads and builds Unicorn.

```sh
gmake loader
```

## Run a program

Run `make rt` on Linux and copy `build/macho-runtime/` to the same location on FreeBSD.  
Then run the program:

```sh
./macho-run ./program
```

## Limits

These features do not work:

- pseudo-terminals, terminal settings and extended attributes
- watching files and directories for changes with `kqueue` (`EVFILT_VNODE`)
- getting the path of an open file with `fcntl` (`F_GETPATH`)
- starting a new session with `posix_spawn` (`POSIX_SPAWN_SETSID`)
