#pragma once

// The full hash of the commit of this build, "" if unknown, whether tracked
// files had local changes, and the date of the build (YYYY-MM-DD, UTC).
// build-info.sh writes them into build-info.cpp of the build directory.
extern const char *const BuildCommit;
extern const bool BuildModified;
extern const char *const BuildDate;

// The text of --version, on the standard output. It needs neither a program nor
// a runtime.
void printVersion();
