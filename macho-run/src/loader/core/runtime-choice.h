// What to say about a runtime (a directory of build/macho-runtime/) that is not
// there.
#pragma once
#include <string>

// The platform of the runtime DIR without a platform in its name, or of
// i386-macos.
std::string runtimePlatform(const std::string &dir);
// How to get the runtime DIR: the make command, or in a release package, which
// has no sources, that it is not part of it.
std::string runtimeRemedy(const std::string &dir);
