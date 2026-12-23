#include "syscalls/host-terminal.h"
#include "support/fds.h"
#include "core/machine.h"
#include "core/cpu-features.h"
#include "syscalls/mach-session.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

void Machine::setupArch(ArchKind k) {
  ai = &archInfo(k);
  CpuOptions co;
  co.model = args.cpu;
  co.checkAlign = args.checkAlign;

  if (args.native) {
    std::vector<std::string> argv = {args.argv0};

    argv.insert(argv.end(), args.args.begin(), args.args.end());
    cpu_ = makeNativeCpu(k, argv, this, !args.greenThreads);
    return;
  }
#if HAVE_UNICORN
  cpu_ = makeUnicornCpu(k, co, this);
#else
  (void)co;
  throw Fail(EXIT_BAD_IMAGE, "this build has no Unicorn: use --native");
#endif
}

std::string Machine::where() {
  std::string s;

  if (ai->x86) {
    s = fmt("pc=0x%llx sp=0x%llx", (unsigned long long)reg(R_PC), (unsigned long long)reg(R_SP));
  } else {
    s = fmt("pc=0x%08llx lr=0x%08llx",
            (unsigned long long)(reg(R_PC) & (ai->kind == ARCH_ARM32 ? ~1ull : ~0ull)),
            (unsigned long long)reg(R_LR)); // R_PC of ARM32 carries the Thumb bit
  }

  return s + sched.whereSuffix();
}

ArchKind Machine::selectArchitecture(const Bytes& d, const CpuModel& model) {
  const Options& a = args;
  const bool arm64 = model.kind == ARCH_ARM64;
  const bool want_x86 = model.kind == ARCH_X86_64;
  const bool i386 = imageIsI386(d);

  if (i386 || model.kind == ARCH_I386) {
    if (i386 && model.kind != ARCH_I386) {
      if (a.cpuGiven) {
        throw Fail(EXIT_BAD_IMAGE,
                   a.program + ": i386 image, --cpu " + a.cpu + " is not an i386 processor");
      }

      args.cpu = "penryn";
    }

    if (!i386) {
      throw Fail(EXIT_BAD_IMAGE, a.program + ": --cpu " + a.cpu + " needs an i386 image");
    }

    return ARCH_I386;
  }

  // Universal binaries can select a fallback slice. Only infer a new CPU
  // when the user left the model unspecified.
  const bool x86 = imageIsX86(d);
  const bool a64 = imageIs64(d) || imageIsA32(d);

  // The other models of Unicorn do not know the instructions.
  if (imageIsArm64e(d) && !a.native && a.cpuGiven && arm64 && a.cpu != "max") {
    throw Fail(EXIT_BAD_IMAGE, a.program + ": arm64e image, --cpu " + a.cpu +
                                   " has no pointer authentication: use --cpu max");
  }

  if (x86 && !want_x86) {
    if (a.cpuGiven) {
      throw Fail(EXIT_BAD_IMAGE,
                 a.program + ": x86_64 image, --cpu " + a.cpu + " is not an x86 processor");
    }

    args.cpu = "haswell";
  }

  // Unicorn 2.1 has no AVX: FMA faults, and some VEX instructions run but give wrong results.
  if (x86 && !a.native && (get<uint32_t>(d, 8) & 0xffffff) == CPU_SUBTYPE_X86_64_H) {
    throw Fail(EXIT_BAD_IMAGE,
               a.program + ": x86_64h image (AVX2), Unicorn has no AVX: use --native");
  }

  if (want_x86 && !x86) {
    throw Fail(EXIT_BAD_IMAGE, a.program + ": --cpu " + a.cpu + " needs an x86_64 image");
  }

  if (a64 && !arm64 && !x86) {
    if (a.cpuGiven) {
      throw Fail(EXIT_BAD_IMAGE,
                 a.program + ": arm64 image, --cpu " + a.cpu + " is not an arm64 processor");
    }

    args.cpu = "max";
  }

  if (arm64 && !a64) {
    throw Fail(EXIT_BAD_IMAGE, a.program + ": --cpu " + a.cpu + " needs an arm64 image");
  }

  ArchKind kind = ARCH_ARM32;
  if (x86) {
    kind = ARCH_X86_64;
  } else if (imageIsA32(d)) {
    kind = ARCH_ARM64_32;
  } else if (a64) {
    kind = ARCH_ARM64;
  }

  return kind;
}

// Apple's compilers use the features of the Apple CPUs. A program for a device can be built for an A7, which has none
// of them; the other platforms start with the M1 or later.
void Machine::checkHostCpu(const Bytes& image) {
  if (args.cpuWarned || !imageIs64(image) || !forMacOrSimulator(image)) {
    return;
  }

  const MissingArm64Features missing = missingArm64Features();

  if (missing.emulated.empty() && missing.unsupported.empty()) {
    return;
  }

  // FP16, FHM and SHA3 are optional in ARMv8.4.
  bool v84 = false;

  for (const auto* names : {&missing.emulated, &missing.unsupported}) {
    for (const std::string& m : *names) {
      v84 = v84 || (m != "FP16" && m != "FHM" && m != "SHA3");
    }
  }

  std::string text;

  if (!missing.emulated.empty()) {
    text += "macho-run: Your CPU lacks " + listFeatures(missing.emulated) +
            ". macho-run emulates these instructions (slower).\n";
  }

  if (!missing.unsupported.empty()) {
    text += "macho-run: Your CPU lacks " + listFeatures(missing.unsupported) +
            ". Programs that use these instructions will crash.\n";
  }

  fprintf(stderr, "%s%sUse --unicorn to emulate a compatible CPU (much slower).\n", text.c_str(),
          v84 ? "An ARMv8.4+ host CPU is recommended. " : "");
  args.cpuWarned = true;
}

// A fault that the program does not handle. SIGILL of a native program: the CPU may lack the instruction.
std::string Machine::faultMessage(const Fault& f) {
  if (!args.native || f.sig != 4) {
    return f.text;
  }

  uint8_t insn[4] = {};

  if (!mem().read(f.addr, insn, 4)) {
    return f.text;
  }

  uint32_t word;
  memcpy(&word, insn, 4);

  if (ai->x86) {
    const std::string need = x86Feature(insn, missingHaswellFeatures());
    return f.text + fmt(": instruction bytes %02x %02x %02x %02x", insn[0], insn[1], insn[2], insn[3]) +
           (need.empty() ? "" : " (needs " + need + ")");
  }

  if (ai->kind == ARCH_ARM32) {
    if (!(reg(R_PC) & 1)) {
      return f.text + fmt(": instruction 0x%08x", word);
    }

    // Thumb: one halfword, or two that start with 0xe800 or more.
    const uint32_t first = word & 0xffff;
    return f.text + (first < 0xe800 ? fmt(": instruction 0x%04x", first)
                                    : fmt(": instruction 0x%04x 0x%04x", first, word >> 16));
  }

  const std::string feature = unsupportedArm64Feature(word);
  const std::vector<std::string> lacking = missingArm64Features().unsupported;
  const bool missing = std::find(lacking.begin(), lacking.end(), feature) != lacking.end();
  std::string s = f.text + fmt(": instruction 0x%08x", word);

  if (!feature.empty()) {
    s += missing ? " needs " + feature + ", which your CPU lacks" : " (" + feature + ")";
  }

  return s + " (--unicorn emulates a compatible CPU, much slower)";
}

void Machine::openTrace() {
  if (!args.trace) {
    return;
  }

  if (args.traceFile.empty()) {
    traceOut = stderr;
    return;
  }

  int fd = open(args.traceFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);

  if (fd < 0) {
    throw Fail(2, "--trace: cannot open " + args.traceFile + ": " + strerror(errno));
  }

  fd = loaderFd(fd);
  traceOut = fdopen(fd, "w");

  if (!traceOut) {
    throw Fail(2, "--trace: cannot open " + args.traceFile + ": " + strerror(errno));
  }
}

// The Darwin signal of a failure whose exit status says which fault it was: SIGILL, SIGSEGV, SIGBUS, SIGTRAP.
static int darwinSignalOf(int code) {
  switch (code) {
    case EXIT_UNDEFINED:
      return 4;
    case EXIT_READ_FAULT:
    case EXIT_WRITE_FAULT:
    case EXIT_FETCH_FAULT:
      return 11;
    case EXIT_PROT_FAULT:
    case EXIT_ALIGN_FAULT:
      return 10;
    case EXIT_OTHER_EXCEPTION:
      return 5;
  }

  return 0;
}

void Machine::exitWith(const std::function<int()>& program) {
  int code, faultSig = 0;

  try {
    code = program();
  } catch (Fail& e) {
    fprintf(stderr, "macho-run: %s\n", e.what());
    code = e.code;
    faultSig = e.sig ? e.sig : darwinSignalOf(e.code);
    shutdown(); // the helper must not outlive the loader
  } catch (std::exception& e) { // loader bug: never mistake it for a program result
    fprintf(stderr, "macho-run: internal error: %s\n", e.what());
    code = EXIT_INTERNAL;
    shutdown();
  }

  fflush(nullptr);
  if (cpu_) { // null when the program could not be set up
    calls.reportTimes();
  }
  machSessionCleanup();
  hostTerminal::restore();

  if (faultSig && args.guestChild) {
    sigs.endByFault(faultSig);
  }

  // Each run owns a process. Let the OS reclaim guest mappings on success.
  // After fork(), running host exit handlers here would run them twice.
  _exit(code);
}

int Machine::run() {
  std::unique_ptr<LoaderFdLimit> loading(new LoaderFdLimit);
  openTrace();
  const auto* model = findCpuModel(args.cpu);

  if (!model) {
    throw Fail(EXIT_BAD_IMAGE, "unknown CPU model: " + args.cpu);
  }

  const Bytes image =
      !args.arch.empty()
          ? readArchImage(args.program, args.arch)
          : readImage(args.program, model->subtype, model->kind == ARCH_ARM64,
                      model->kind == ARCH_X86_64, model->kind == ARCH_I386);

  if (image.empty()) {
    const std::string what = args.cpuGiven ? "for --cpu " + args.cpu
                             : args.native ? "for this host"
                                           : "that the emulator runs";
    throw Fail(EXIT_BAD_IMAGE,
               args.program + ": no slice " + what + " (has " + imageArchs(args.program) + ")");
  }

  // The kernel's descriptor of a binfmt_misc start has served its purpose.
  if (args.execFd >= 0) {
    useOpenedProgram(args.program, -1);
    close(args.execFd);
  }

  // Before selectArchitecture(), which names --native: neither mode runs such a program on this CPU.
  if (imageIsX86(image) && (get<uint32_t>(image, 8) & 0xffffff) == CPU_SUBTYPE_X86_64_H) {
    const std::vector<std::string> missing = missingHaswellFeatures();

    if (!missing.empty()) {
      throw Fail(EXIT_BAD_IMAGE, "x86_64h program: your CPU lacks " + listFeatures(missing) +
                                     " (Haswell or later required). Unicorn does not support AVX.");
    }
  }

  const ArchKind kind = selectArchitecture(image, *model);

  if (args.native) {
    checkHostCpu(image);
  }

  setupArch(kind);
  const uint64_t entry = prepareProgram(image, *model);

  if (args.gdbPort < 0) {
    loading.reset();
    return execute(entry);
  }

  gdb.reset(new GdbStub(*this, args.gdbPort));
  gdb->waitForDebugger();
  loading.reset();

  try {
    int rc = execute(entry);
    gdb->exited(rc);
    return rc;
  } catch (Fail& e) {
    gdb->exited(e.code);
    throw;
  }
}
