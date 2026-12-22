#include "core/machine.h"
#include "syscalls/system-version.h"
#include "../../macho-runtime/include/emu-sysinfo.h"
#include <climits>
#include <cstdlib>

static bool contains(const Bytes& d, const char* s, size_t n) {
  return memmem(d.data(), d.size(), s, n) != nullptr;
}

static std::string runtimeVariant(const Bytes& image, const ArchInfo& arch) {
  if (arch.wide) {
    return systemDir64(image, arch.name);
  }

  if (arch.kind == ARCH_ARM64_32) {
    return arch.name;
  }

  if (arch.kind == ARCH_I386) { // macOS is the only platform of i386
    return "i386-macos";
  }

  // ARM32 encodes the ABI in the low 24 bits of cpusubtype.
  switch (get<uint32_t>(image, 8) & 0xffffff) {
    case ARM_V6:
      return "armv6";
    case ARM_V7S:
      return "armv7s";
    case ARM_V7K:
      return "armv7k";
    default:
      return "armv7";
  }
}

// The address of the mach header of an image loaded at its linked address: that of its __TEXT segment.
static uint64_t textAddress(const Bytes& d) {
  for (const SegInfo& seg : machoSegments(d)) {
    if (seg.name == "__TEXT") {
      return seg.vmaddr;
    }
  }

  return 0;
}

// The comm page that xnu maps into every x86_64 process (osfmk/i386/cpu_capabilities.h). Apple's tools read the CPU
// capabilities from it (the ld of the Command Line Tools tests the translation bit before it replaces the output).
// Only the signature, the version and the capabilities are filled in; bit 62 (running under Rosetta) stays clear.
static void mapCommPage(Memory& m) {
  const uint64_t base = 0x7fffffe00000ull;
  const uint64_t caps = 0x1 | 0x2 | 0x4 | 0x8 | 0x20 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800 | (1ull << 16);
  uint8_t page[0x40] = {};

  memcpy(page, "commpage 64-bit", 15);
  memcpy(page + 0x10, &caps, sizeof(caps));
  page[0x1e] = 14;
  memcpy(page + 0x20, &caps, 4);
  m.mmapOrDie(base, 0x2000, MEM_R);
  m.mustWrite(base, page, sizeof(page));
}

// The arm64e program runs without pointer authentication: say so once, not again for the programs that it starts.
void Machine::notePtrauth(const std::string& reason) {
  if (!args.ptrauthNoted) {
    fprintf(stderr, "emu-run: pointer authentication is not performed for this arm64e program (%s)\n", reason.c_str());
    args.ptrauthNoted = true;
  }
}

uint64_t Machine::prepareProgram(const Bytes& d, const CpuModel& model) {
  const Options& a = args;
  Memory& m = mem();
  bool dyn = isDynamic(d);
  SymMap syms;
  Bytes ld;
  uint64_t entry, main_addr = 0;

  calls.deviceLayout = ai->wide && !ai->x86 && forEmbeddedDevice(d);
  progCpu = get<uint32_t>(d, 4);
  progSub = get<uint32_t>(d, 8);

  if (imageIsArm64e(d)) {
    cpu_->disablePtrauth();
    notePtrauth(a.native ? "native mode" : "no support in Unicorn mode");
  }

  if (forMacOS(d)) {
    provideSystemVersion(a.osVersion ? a.osVersion : EMU_MACOS_VERSION);
  }

  char resolved[PATH_MAX];
  executablePath = realpath(a.program.c_str(), resolved) ? resolved : "";

  if (dyn) {
    // No dyld and no libSystem: the C library of macho-runtime is loaded as a static image and the
    // imports of the program (and of its dylibs) are bound to its symbols.
    const std::string variant = runtimeVariant(d, *ai);
    const std::string lib = g_rt_dir + "/" + variant + "/libsystem";

    try {
      ld = readImage(lib, ARM_V7, false);
    } catch (Fail&) {
      const auto split = variant.find('-');
      std::string vars = "EMU_ARCH=" + variant.substr(0, split);

      if (split != std::string::npos) {
        vars += " EMU_PLATFORM=" + variant.substr(split + 1);
      }

      throw Fail(EXIT_BAD_IMAGE, "cannot read " + lib + " (run " + vars +
                                     " src/macho-runtime/build.sh, or make rt)");
    }

    entry = loadMacho(m, ld, lib, ai->wide ? 64 : 32);
    libPath = lib;
    libHeader = textAddress(ld);
    syms = ai->reg64 || ai->x86 ? machoSymbols(ld) : machoSymbols32(ld);

    dyld.reset(new DynLoader(m, syms, *ai, model, a.libDir, g_rt_dir + "/" + variant));
    dyld->setEnvironment(a.env);
    main_addr = dyld->load(d, a.program);

    if (!arm64e() && ai->kind == ARCH_ARM64) {
      // An arm64 program with arm64e dylibs, which work with unsigned pointers. The helper of --native can switch the
      // keys off now but not later, when the threads of the program run.
      const bool arm64eDylib = dyld->hasArm64eDylib(), known = a.cpu == "max";

      if (arm64eDylib && !a.native && !known) {
        throw Fail(EXIT_BAD_IMAGE, a.program + ": has an arm64e dylib, --cpu " + a.cpu +
                                       " has no pointer authentication: use --cpu max");
      }

      if (arm64eDylib) {
        cpu_->disablePtrauth();
      }

      dyld->allowArm64e(a.native ? arm64eDylib : known);
    }

    dyld->publish(ld, syms);
  } else {
    entry = loadImage(m, d, a.program);
    libPath = a.program;
    libHeader = textAddress(d);
    fixStaticPointers(m, d, a.program);

    if (ai->reg64) {
      syms = machoSymbols(d);
      setTls(m, d, syms);
      setUnwind(m, d, syms, 0, a.program);

      if (!ai->x86) {
        installProcessStubs(syms);
      }
    } else if (contains(d, "_fork", 6) || contains(d, "_emu_tls_info", 14)) {
      // 32-bit static images: the stubs of the ARM32 port; the thread-local variables
      syms = ai->x86 ? machoSymbols(d) : machoSymbols32(d);

      if (contains(d, "_emu_tls_info", 14)) {
        setTls(m, d, syms);
      }

      if (!ai->x86 && contains(d, "_fork", 6)) {
        installProcessStubs(syms);
      }
    }
  }

  std::vector<std::string> envp = a.env;
  std::vector<std::string> argv = {a.argv0};
  argv.insert(argv.end(), a.args.begin(), a.args.end());

  if (ai->x86 && ai->wide) {
    mapCommPage(m);
  }

  uint64_t sp = buildStack(argv, envp);
  cpu_->setReg(R_SP, sp);

  if (dyn) {
    cpu_->setReg(R_A0, sp);
    cpu_->setReg(R_A1, main_addr);
  }

  cpu_->initState();

  sched.setup(dyn ? ld : d);

  return entry;
}
