#pragma once
#include <string>

// The directory for Mach IPC between the processes of a run
// (syscalls/mach.cpp).
const std::string &machSessionDir();
// Removes the directory if this process picked it. Called when macho-run ends.
void machSessionCleanup();
// Whether this process has picked the directory: it is the first one of the
// run.
bool ownsMachSession();
