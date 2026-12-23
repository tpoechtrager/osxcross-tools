// What the CPU of the host supports, for the choice of the mode and the messages of the native mode.
#pragma once
#include "core/arch.h"
#include <cstdint>
#include <string>
#include <vector>

// The native mode of this build of macho-run runs programs of ARCH. A 32-bit build runs 32-bit programs only, also
// on a 64-bit kernel: it cannot hold the addresses of a 64-bit program.
bool nativeHostRuns(ArchKind arch);

// The host has the 32-bit ARM instruction set (AArch32), pointer authentication (FEAT_PAuth).
bool hostHasAarch32();
bool hostHasPauth();

// The features that arm64 code for Apple's platforms may use and the host lacks, in a fixed order. The helper of the
// native mode emulates their instructions. Empty unless the host is aarch64 Linux.
std::vector<std::string> missingArm64Features();
// The same for x86_64h code (Haswell). Empty unless the host is x86 Linux.
std::vector<std::string> missingHaswellFeatures();

// "A, B and C".
std::string listFeatures(const std::vector<std::string>& names);

// What an x86_64 or i386 instruction that faults with SIGILL needs, from its first bytes: a name from
// missingHaswellFeatures(), "AVX-512" or "" if unknown.
std::string x86Feature(const uint8_t* insn, const std::vector<std::string>& missing);
