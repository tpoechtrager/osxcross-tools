// /System/Library/CoreServices/SystemVersion.plist, which the loader provides
// to macOS programs: a read-only file in memory with the version that
// kern.osproductversion reports. The host's file at that path, on a macOS host,
// is not seen. Only the absolute path names it, as on a case-sensitive file
// system.
#pragma once
#include <cstdint>

// The file is there from now on, for macOS VERSION (major * 10000 + minor * 100
// + patch).
void provideSystemVersion(unsigned version);
// PATH names the file. SLASH is set when a slash follows the name (ENOTDIR).
bool isSystemVersionPath(const char *path, bool *slash = nullptr);
extern const char *const SYSTEM_VERSION_PATH;
// A new descriptor of the file for the host open flags HOSTFLAGS, or -errno:
// EPERM for writing.
int openSystemVersion(int hostFlags);
// access(2) on the file with MODE: 0 or an errno.
int accessSystemVersion(int mode);
// A descriptor of the loader for stat.
int systemVersionDescriptor();
// Gives the 20 words of hostStat the owner and mode of a system file when they
// are those of the file.
void ownSystemVersion(int64_t *v);
