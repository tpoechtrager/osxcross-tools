# Processes and files

- [Starting other programs](#starting-other-programs)
- [Terminals](#terminals)
- [Extended attributes](#extended-attributes)
- [Attribute lists](#attribute-lists)
- [Process information](#process-information)
- [copyfile and mounted file systems](#copyfile-and-mounted-file-systems)

## Starting other programs

A guest can start a program with `posix_spawn`, `posix_spawnp`, `execve` or `execvp` in both
Unicorn and native mode.  
`fork` copies the process in all modes, for 64-bit and 32-bit programs.  
How it works and what it costs with `--native` is in [C library notes](libc.md#c-library-notes).

| Program started by the guest | How it runs |
|---|---|
| Thin or universal Mach-O | A new `macho-run` process inherits the guest environment and selects a mode for the new file. Explicit `--native` and `--unicorn` apply to the child. |
| Mach-O on a macOS host | Only the original guest executable runs under emulation again. Other Mach-O programs run natively. |
| ELF executable (such as GNU `ld`) or script with a `#!` line | The host runs it directly. |
| Script whose `#!` line names a Mach-O program | The loader runs that program, with the arguments that macOS passes. |

The host starts the program with the guest's arguments, environment, working directory and
file descriptors.  
As on Darwin, the child inherits every descriptor without `FD_CLOEXEC`, such as
a pipe on descriptor 3 or the descriptors of a jobserver.  
A new `macho-run` takes over the descriptors that it inherits.  
`posix_spawn` supports the file actions `addopen`, `addclose`, `adddup2`,
`addinherit_np`, `addchdir_np` and `addfchdir_np`, and the flags `POSIX_SPAWN_SETPGROUP`,
`SETSIGMASK`, `SETSIGDEF`, `SETSID`, `RESETIDS`, `SETEXEC` and `CLOEXEC_DEFAULT`.  
Other flags, such as `POSIX_SPAWN_START_SUSPENDED`, make `posix_spawn` fail with `ENOTSUP`.  
`posix_spawnp` searches the `PATH` of the caller, as on Darwin, not the one of the new environment.  
As on Darwin, `execve` and `posix_spawn` fail with `ENOEXEC` for a script whose interpreter is a script, and
`posix_spawnp` runs a file that fails with `ENOEXEC` with `/bin/sh`.  
`waitpid`, `wait3` and `wait4` report the status with Darwin's signal numbers and the resource usage of
the child, with `ru_maxrss` in bytes.

A host program gets the signal mask of the guest.  
The loader ignores `SIGPIPE`, so a host program
gets the default action for it unless the guest ignores it too.  
A signal that only the guest ignores
has the default action in a host program, and a new `macho-run` starts with an empty mask.  
A program starts with the signals ignored that `macho-run` found ignored, as with `nohup`.  
`argv[0]` of `execve` and `posix_spawn` reaches the program, also when it is not the path.

The guest inherits the host environment unless `--clean-env` is set.  
If `PATH` is missing, `getenv("PATH")` returns `/usr/local/bin:/usr/bin:/bin`.  
This lets programs such as Clang find host tools by name.  
See [spawn-host.c](../../tests/selftest/spawn-host.c) for the tests.

## Terminals

`isatty` and `ioctl(fd, TIOCGWINSZ)` ask the loader whether the host descriptor is a terminal.  
This
works for standard input, output and error and for files the program opened, in Unicorn and native
mode.  
On a terminal, `TIOCGWINSZ` returns the host window size (24 by 80 if the host reports none); on
anything else both fail with `ENOTTY`.  
A change of the window size sends `SIGWINCH`.  
Programs that use `isatty(2)` and `TERM` can use the inherited `TERM`. Keep it when using `--clean-env`.

On a Linux host a program can also read and change the settings of its terminals, including the one
that `macho-run` was started on (standard input, output, error or `/dev/tty`): `tcgetattr`,
`tcsetattr`, `TIOCGETA`/`TIOCSETA*`, `tcflush`, `tcdrain`, `tcflow`, `tcsendbreak`, `tcgetpgrp`
and `tcsetpgrp`.  
So a shell has line editing and job control, and `readpassphrase` and `getpass` do not echo.  
In the background, `tcsetattr` behaves as on Darwin: `SIGTTOU` stops the program
unless it ignores or blocks the signal.  
On a macOS or BSD host, `tcsetattr` and `tcgetattr` fail.

The outermost `macho-run` puts the settings of its terminal back to what they were before the first
change:

- when it ends: normally, with an [error status](../using/debugging.md#debug-a-failing-test), by a signal of the program
  or one sent to it (`SIGINT`, `SIGTERM`, `SIGHUP`, `SIGQUIT` and so on), or by `--timeout`;
- while it is stopped (Ctrl+Z).  
  After `fg` the program has its own settings again; after `bg` the
  terminal stays with the shell, also when the program ends.

A nested `macho-run` or a forked child leaves the settings as its program left them, as a process does
on macOS: `stty` from a shell keeps its effect while the shell runs.  
A nested run is one that has an
outermost `macho-run` among its parent processes, also with host programs in between.

This also means that a program that is meant to change the terminal for good, such as a Mach-O `stty`
started from a host shell, has no lasting effect.  
A change made by a host program, such as `stty` in an
emulated shell, is undone too when the outermost `macho-run` ends, if an emulated program also changed
the settings.  
They are not restored after `SIGKILL` of the loader (run `stty sane` or `reset`), or
after an `execve` of a host program by the outermost run, which then has the terminal.  
The foreground process group is not restored: that is left to the host shell.

Tests: [tty-settings.c](../../tests/selftest/tty-settings.c) with [tty-host.py](../../tests/tty-host.py).

Pseudo terminals work: `posix_openpt`, `grantpt`, `unlockpt`, `ptsname`, `ptsname_r`, `openpty`, `login_tty`
and `forkpty`.  
The calls above work on them, and so does `TIOCSWINSZ` (only on a pseudo terminal of the
program), with the flag values, `c_cc` indices and disabled characters of Darwin converted to the
host's.  
The slave has the host's name (`/dev/pts/N`).  
A Linux pseudo terminal is always 8 bits
without parity: a `tcsetattr` with `CS7` or `PARENB` reads back as `CS8`.  
`login_tty` and `forkpty`
start a new session in the child and make the slave its controlling terminal (a terminal that the
child opens first, or `TIOCSCTTY`), so `/dev/tty` opens and job control works.  
Tests: [pty.c](../../tests/selftest/pty.c), [pty-fork.c](../../tests/selftest/pty-fork.c).

## Extended attributes

`getxattr`, `setxattr`, `listxattr`, `removexattr` and their `f` variants use the attributes of the host in the
namespace `user.` under the names that the program gives (a Linux `user.com.example.a` is `com.example.a`).  
The names, the `XATTR_CREATE`/`XATTR_REPLACE` rules and the errno values (`ENOATTR` 93, `ENAMETOOLONG` for
names of 128 bytes or more) are those of macOS 26 ([xattr.c](../../tests/selftest/xattr.c)).  
A file system without
user attributes, such as the tmpfs of Linux before 6.6 (`/tmp` of many systems), gives `ENOTSUP`.  
Linux keeps no
`user.` attributes on symbolic links, so `XATTR_NOFOLLOW` on a link finds none and cannot set one.

## Attribute lists

`getattrlist`, `fgetattrlist`, `getattrlistat` and `getattrlistbulk` fill the buffer in the layout of macOS 26 (length,
`ATTR_CMN_RETURNED_ATTRS`, common, directory and file attributes, name data last) from `stat` and `statfs`.  
Supported are the common attributes `NAME`, `DEVID`, `FSID`, `OBJTYPE`, `OBJTAG` (0), `OBJID`, the four times,
`BKUPTIME` (0), `OWNERID`, `GRPID`, `ACCESSMASK`, `FLAGS`, `FILEID`, `FULLPATH` and `ERROR`, the directory
attributes `LINKCOUNT`, `ENTRYCOUNT`, `ALLOCSIZE`, `IOBLOCKSIZE`, `DATALENGTH` and the file attributes
`LINKCOUNT`, `TOTALSIZE`, `ALLOCSIZE`, `IOBLOCKSIZE`, `DATALENGTH`, `DATAALLOCSIZE`.  
The volume attributes `FSTYPE`, `SIGNATURE` (0), `SIZE`, `SPACEFREE` and `SPACEAVAIL` (both the blocks available to users), `MINALLOCATION`, `ALLOCATIONCLUMP`, `IOBLOCKSIZE`, `MOUNTPOINT`, `NAME` (the last component of the mount point), `MOUNTFLAGS`, `MOUNTEDDEVICE`, `CAPABILITIES` (the values that macOS gives for APFS, the host's file system is not examined), `FSTYPENAME` and `SPACEUSED` are there.  
Other volume attributes and the fork attributes are
not (`EINVAL`, or left out with `FSOPT_PACK_INVAL_ATTRS`); `PARENTID`, `UUID` and the like are not returned.  
`setattrlist` and `fsetattrlist` set the modification and access time, owner, group and mode.  
A buffer that is too small gets the part that fits.  
Test: [attrlist.c](../../tests/selftest/attrlist.c) (64-bit only).

`getattrlistbulk` keeps its position and the initial list of names on the open directory.  
Duplicated descriptors and forked children share that position.  
Seek to offset zero to rescan and see files created after the first call.

## Process information

`sysctl` answers `KERN_PROC` with `KERN_PROC_PID`, `KERN_PROC_ALL`, `KERN_PROC_PGRP`, `KERN_PROC_UID` and
`KERN_PROC_RUID`, and `KERN_PROCARGS2`, from `/proc` of the host.  
For the program itself `KERN_PROCARGS2` gives its own
path, arguments and initial environment (not those of `macho-run`); for another process it gives what `/proc` has, which
for a guest started by the emulator is the command line of `macho-run`.  
With the macOS SDK (`<libproc.h>`)
`proc_pidinfo` (`PROC_PIDTASKINFO`, `PROC_PIDTBSDINFO`, `PROC_PIDVNODEPATHINFO`, `PROC_PIDLISTFDS`), `proc_pidpath`,
`proc_name` and `proc_listpids` work the same way.  
The list of descriptors of the program is that of the loader
process, so it includes descriptors that belong to the loader.  
Tests: [proc-sysctl.c](../../tests/selftest/proc-sysctl.c),
[libproc.c](../../tests/selftest/libproc.c) (macOS SDK only).

## copyfile and mounted file systems

`copyfile` and `fcopyfile` copy regular files with `COPYFILE_DATA`, `COPYFILE_STAT` (mode, owner, times) and
`COPYFILE_XATTR` (the extended attributes above); `COPYFILE_ACL` does nothing, and directories
(`COPYFILE_RECURSIVE`) fail with `ENOTSUP`.  
A state of `copyfile_state_alloc` has the descriptors, the names, the number of bytes copied and the callback for the
data.  
`COPYFILE_CLONE` copies, `COPYFILE_CLONE_FORCE` fails with `ENOTSUP`.  
`getfsstat` and `getmntinfo` list the mounts of `/proc/mounts` with `statfs` of each mount point.  
Tests: [copyfile-fsstat.c](../../tests/selftest/copyfile-fsstat.c), [copyfile-state.c](../../tests/selftest/copyfile-state.c).
