#pragma once
#include <string>

// Throws unless NUMBER is MACHO_RUN_INTERFACE
// (macho-runtime/include/mrun-interface.h). PATH is the native helper or the
// runtime, NUMBER its interface number, -1 if it has none. PART names it in the
// message, REBUILD is the make target that builds it.
void checkInterface(const std::string &path, long long number, const char *part,
                    const char *rebuild);
