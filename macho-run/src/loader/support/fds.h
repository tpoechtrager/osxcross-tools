// The descriptors of the loader and those of the program share the descriptor table of the process. The loader
// keeps its own at fdBase() and above, which the descriptor limit of the program never reaches, so that for the
// program they are closed descriptors.
#pragma once

// Reads the descriptor limit, which is the program's, and caps it at fdBase(). Call it before anything else.
void initFds();
int fdBase();

// While one of these exists, the loader may open descriptors beyond the limit of the program (ulimit -n 6 must
// not break the loader).
struct LoaderFdLimit {
  LoaderFdLimit();
  ~LoaderFdLimit();
  LoaderFdLimit(const LoaderFdLimit&) = delete;
  LoaderFdLimit& operator=(const LoaderFdLimit&) = delete;
};

// FD, which a call without the loader lock has made for the program. Another thread may have had a LoaderFdLimit
// meanwhile: a descriptor beyond the limit of the program is closed, with -1 and EMFILE. Call it with the lock.
int programFd(int fd);

// Moves a descriptor of the loader (close-on-exec) to fdBase() or above and returns it. -1 stays -1 and errno.
int loaderFd(int fd);

// True for a path /dev/fd/N (or /proc/self/fd/N) of a descriptor that the program does not have, one of the
// loader or a closed one. Darwin gives EBADF for it.
bool isClosedFdPath(const char* path);
