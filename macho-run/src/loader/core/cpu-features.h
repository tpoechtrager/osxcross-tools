// What the CPU of the host supports, for the choice of the mode and the messages of the native mode.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The host has the 32-bit ARM instruction set (AArch32), pointer authentication (FEAT_PAuth).
bool hostHasAarch32();
bool hostHasPauth();

struct MissingArm64Features {
  std::vector<std::string> emulated; // the helper of the native mode executes the instructions
  std::vector<std::string> unsupported;
};

// The features that arm64 code for Apple's platforms may use and the host lacks, in a fixed order. Empty unless the
// host is aarch64 Linux.
MissingArm64Features missingArm64Features();
// The same for x86_64h code (Haswell). Empty unless the host is x86_64 Linux.
std::vector<std::string> missingHaswellFeatures();

// "A, B and C".
std::string listFeatures(const std::vector<std::string>& names);

// The feature that the A64 instruction INSN needs, or "" when it is emulated or the loader cannot name it.
std::string unsupportedArm64Feature(uint32_t insn);
// What an x86_64 or i386 instruction that faults with SIGILL needs, from its first bytes: a name from
// missingHaswellFeatures(), "AVX-512" or "" if unknown.
std::string x86Feature(const uint8_t* insn, const std::vector<std::string>& missing);
