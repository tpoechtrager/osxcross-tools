#pragma once
#include <functional>

// Runs CALL in a thread that has a descriptor table of its own and waits for
// it. For functions of the host library that open descriptors: those would get
// the lowest free numbers, which other threads of the program can use for dup2
// at the same time. Where the host has no such threads, CALL runs in the
// calling thread.
void runWithOwnFiles(const std::function<void()> &call);
