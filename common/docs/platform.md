# Platform

The tools do not call functions of POSIX or Windows for files, the environment, the terminal or the network.  
They use the headers in `base/platform/` instead, which work the same on all systems.

There are two implementations: `posix/` and `win32/`.  
The build selects one by the target of the compiler. `PLATFORM=posix` or `PLATFORM=win32` overrides this.

## Paths

Paths inside the tools always use `/`.  
Convert paths from the command line or the environment with `platform::normalizePath()`.

## Files

- **`FileReader`** reads at any position. Several threads can use one object at the same time.
- **`FileWriter`** writes a file from start to end. Closing it can fail too, so check the result.

Both work with files larger than 4 GiB.

## Files of untrusted archives

Use `Directory` (`directory.h`) to write files whose names come from an archive.  
It opens the target directory once and then works with one name at a time, as `openat()` does.  
It never follows a symbolic link, so no file can end up outside of the directory.

- New files must not exist yet. Their mode and time are set through the open file.
- To replace an entry, call `makeTempFile()` or `makeTempSymlink()`, and then `renameEntry()`.
- `listNames()` returns the sorted names, up to a limit in bytes.
- `getIdentity()` returns the device and inode. `FileReader` has this function too.

`Directory` assumes that no other process changes the directory.

## Threads

Use `Thread`, `Mutex`, `MutexLock` and `Condition` instead of `std::thread`,  
because some older MinGW versions do not have it.  
A program that uses them needs `THREAD_FLAGS` when it is linked.

`getCpuCount()` and `sleepMilliseconds()` are available as well.

## Differences on Windows

| Header | On Windows |
|---|---|
| `directory.h`, `tree.h` | Every call returns an error. |
| `process.h`, `sandbox.h`, `lock.h` | No program is started and nothing is locked. The calls fail. |
