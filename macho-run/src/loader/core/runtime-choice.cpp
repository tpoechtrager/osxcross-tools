#include "core/runtime-choice.h"
#include "macho/macho.h"
#include <sys/stat.h>

std::string runtimePlatform(const std::string& dir) {
  if (dir == "x86_64") {
    return "iOS simulator";
  }

  return dir == "i386-macos" ? "macOS" : "iOS";
}

// The name of the runtime DIR in MACHO_RUN_VARIANTS of src/macho-runtime/build-all.sh.
static std::string variantName(const std::string& dir) {
  const auto dash = dir.find('-');

  if (dash != std::string::npos) {
    return dir.substr(0, dash) + ":" + dir.substr(dash + 1);
  }

  if (dir == "x86_64") {
    return dir + ":ios-sim";
  }

  return dir == "arm64" ? dir + ":ios" : dir;
}

std::string runtimeRemedy(const std::string& dir) {
  struct stat st;

  if (stat((g_mrun_dir + "/src/macho-runtime/build-all.sh").c_str(), &st) != 0) {
    return "this package does not contain it";
  }

  std::string command = "MACHO_RUN_VARIANTS=\"" + variantName(dir) + "\" make rt";
#ifdef __APPLE__
  command += " on Linux, then copy build/macho-runtime/ here";
#endif
  return "build it with: " + command;
}
