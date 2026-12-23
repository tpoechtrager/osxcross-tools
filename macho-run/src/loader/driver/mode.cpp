#include "driver/mode.h"
#include "core/arch.h"
#include "core/cpu-features.h"
#include "cpu/cpu.h"
#include "support/color.h"
#include "macho/macho.h"
#include <cstring>
#include <sys/utsname.h>

#ifdef __linux__
// The slice of the program that the native mode would run; empty if the file has none that the host runs.
static Bytes nativeSlice(const Options& o) {
  Bytes d;

  if (!o.arch.empty()) {
    d = readArchImage(o.program, o.arch);
  } else {
    const CpuModel* model = findCpuModel(defaultCpu(o.program, true));

    if (model) {
      d = readImage(o.program, model->subtype, model->kind == ARCH_ARM64, model->kind == ARCH_X86_64,
                    model->kind == ARCH_I386);
    }
  }

  if (d.size() < 12) {
    return Bytes();
  }

  const uint32_t cpu = get<uint32_t>(d, 4);
#if defined(__x86_64__)
  const bool runs = cpu == CPU_TYPE_X86_64 || cpu == CPU_TYPE_I386;
#elif defined(__aarch64__)
  const bool runs = cpu == CPU_TYPE_ARM64 || cpu == CPU_TYPE_ARM64_32 || cpu == CPU_TYPE_ARM;
#else
  const bool runs = false;
#endif
  return runs ? d : Bytes();
}

// Why D, the native slice of the program, cannot run natively, as far as this is known before the start; "" if it
// can. HINT: what would make it run.
static std::string whyNotNative(const Bytes& d, std::string& hint) {
  const std::string arch = sliceArch(d);

  if (get<uint32_t>(d, 4) == CPU_TYPE_ARM && !hostHasAarch32()) {
    return arch + " program, but this CPU has no AArch32";
  }

  if (imageIsArm64e(d) && !hostHasPauth()) {
    return arch + " program, but this CPU has no pointer authentication";
  }

  const uint64_t lowest = fixedLowest(d);

  if (lowest < hostLowestAddress()) {
    hint = " Set vm.mmap_min_addr=4096 or link with -pagezero_size 0x10000 to run natively.";
    return fmt("segment at 0x%llx is below vm.mmap_min_addr (%llu)", (unsigned long long)lowest,
               (unsigned long long)hostLowestAddress());
  }

  return "";
}
#endif

// The slice that runs under Unicorn, for the message; "" if the file has none.
static std::string unicornArch(const Options& o) {
  const CpuModel* model = findCpuModel(o.cpu.empty() ? defaultCpu(o.program) : o.cpu);

  if (!o.arch.empty()) {
    return sliceArch(readArchImage(o.program, o.arch));
  }

  if (!model) {
    return "";
  }

  const Bytes d = readImage(o.program, model->subtype, model->kind == ARCH_ARM64, model->kind == ARCH_X86_64,
                            model->kind == ARCH_I386);
  return d.size() >= 12 ? sliceArch(d) : "";
}

void selectMode(Options& o, const char* option) {
  std::string reason, hint;

  if (o.nativeForced) {
    o.native = true;
  } else if (!o.unicornForced) {
    // A file that cannot be read or has no slice gets no message: the run reports the error.
    try {
#ifdef __linux__
      const Bytes d = nativeSlice(o);

      if (!d.empty()) {
        reason = whyNotNative(d, hint);

        if (reason.empty() && option) {
          reason = std::string(option) + " needs Unicorn";
        }

        o.native = reason.empty();
      } else {
        const std::string arch = unicornArch(o);

        if (!arch.empty()) {
          utsname u;
          uname(&u);
          const bool an = strchr("aeiox", u.machine[0]) != nullptr;
          reason = arch + " program on " + (an ? "an " : "a ") + u.machine + " host";
        }
      }
#else
      (void)option;

      if (!unicornArch(o).empty()) {
        reason = "macOS hosts have no native mode";
      }
#endif
    } catch (Fail&) {
      reason.clear();
    }
  }

  if (o.cpu.empty()) {
    const char* model = o.arch.empty() ? nullptr : archCpuModel(o.arch);
    o.cpu = model ? model : defaultCpu(o.program, o.native);
  }

  if (!reason.empty() && !o.unicornNoted) {
    const color::Style style;
    fprintf(stderr, "%s %s: running in Unicorn (much slower).%s\n", style.note("macho-run:").c_str(),
            style.strong(reason).c_str(), style.markup(hint).c_str());
  }

  // Children of a program that runs under Unicorn do not repeat the message.
  o.unicornNoted = o.unicornNoted || !o.native;
}
