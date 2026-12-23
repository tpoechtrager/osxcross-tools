# Platform

Code in the tools does not call POSIX or Windows functions for files, the environment, the
terminal or network connections.  
It calls `base/platform/platform.h`, which has one implementation for each system.  
`sources.mk` chooses it with `PLATFORM=posix|win32`; the default is `win32` if
`$(CXX) -dumpmachine` names MinGW, else `posix`.  
Paths inside the tools use `/` on every system;
`platform::normalizePath()` converts a path from the command line or the environment.

`FileReader` reads a file at an offset (`pread()`, or `ReadFile()` with an offset on Windows) and may be
used by several threads at once; it works for files above 4 GiB.  
`FileWriter` writes a file from start
to end and reports errors that only show when the file is closed.

`Directory` (`base/platform/directory.h`) is for writing the files of an archive that cannot be trusted.  
It
opens the target directory once (a symbolic link as the last component is refused) and then creates, opens and
changes entries by one name at a time with `openat()` and its relatives, without following a link and without
a path that could lead out of the directory.  
Files are created exclusively and their mode and time are set through the open descriptor.  
To replace an entry, `makeTempFile()` and `makeTempSymlink()` create one under a
random name in the same directory and `renameEntry()` renames it over the old one.  
`listNames()` gives the
sorted names of the directory within a byte budget, and `getIdentity()` its device and inode (`FileReader` has
one as well, for the file that is open).  
The functions assume that no other process changes the tree meanwhile.  
Windows builds it and every call fails.

`Thread`, `Mutex`, `MutexLock`, `Condition`, `getCpuCount()` and `sleepMilliseconds()` use pthreads or the Win32
API (`CreateThread`, `SRWLOCK`, `CONDITION_VARIABLE`), not `std::thread`, which older MinGW versions lack with the
`win32` thread model.  
They are in the library, which is compiled with `THREAD_FLAGS`; a tool that uses them adds
`THREAD_FLAGS` (`-pthread` on POSIX systems) to its linker flags.
