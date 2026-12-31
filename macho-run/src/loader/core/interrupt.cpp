#include "machine.h"

// Unicorn reports x86 vector numbers and ARM exception indices separately.
enum ArmException {
  UndefinedInstruction = 1,
  SupervisorCall = 2,
  DataAbort = 4,
  Breakpoint = 7
};

enum X86Vector {
  DivideError = 0,
  DebugBreak = 3,
  ValueTooLarge = 4,
  Bounds = 5,
  InvalidOpcode = 6,
  ProtectionFault = 13,
  PageFault = 14
};

void Machine::interrupt(int intno) {
  // int $0x80 of macho-runtime/syscalls/sys-i386.S
  if (ai->kind == ARCH_I386 && intno == 0x80) {
    calls.dispatch();
    return;
  }

  if (ai->x86) { // the vector number is INTNO

    static const struct {
      int n;
      const char *t;
    } names[] = {{DivideError, "divide error"},
                 {DebugBreak, "breakpoint instruction"},
                 {ValueTooLarge, "overflow"},
                 {Bounds, "bound range exceeded"},
                 {InvalidOpcode, "undefined instruction"},
                 {ProtectionFault, "general protection fault"},
                 {PageFault, "page fault"}};

    std::string what = fmt("exception %d", intno);

    for (auto &x : names)
      if (x.n == intno)
        what = x.t;

    // The signal that Darwin sends: SIGFPE (FPE_INTDIV), SIGTRAP (TRAP_BRKPT),
    // SIGILL (ILL_ILLOPC), SIGSEGV.
    Fault f = {intno == InvalidOpcode ? EXIT_UNDEFINED : EXIT_OTHER_EXCEPTION,
               what};
    f.addr = reg(Reg::PC);

    if (intno == DivideError) {
      f.sig = 8;
      f.sigCode = 7;
    } else if (intno == DebugBreak) {
      f.sig = 5;
      f.sigCode = 1;
    } else if (intno == InvalidOpcode) {
      f.sig = 4;
      f.sigCode = 1;
    } else if (intno == ProtectionFault) {
      f.sig = 11;
      f.addr = 0;
    }

    if (!f.sig)
      throw Fail(f.code, what + ", " + where());

    if (!gdb || !gdb->faultLater(f)) {
      // the hook cannot change the registers: the run stops and the loop
      // delivers it
      sigs.faultLater(f);
    }

    return;
  }

  if (intno == Breakpoint || (intno == UndefinedInstruction && ai->a64)) {
    Fault f = {intno == Breakpoint ? EXIT_OTHER_EXCEPTION : EXIT_UNDEFINED,
               intno == Breakpoint ? "breakpoint instruction"
                                   : "undefined instruction"};
    uint32_t insn = 0;

    // Clang's check after an authentication (-fptrauth-auth-traps): brk #0xc470
    // + key.
    if (intno == Breakpoint && arm64e() && mem().read(reg(Reg::PC), &insn, 4) &&
        (insn & ~(3u << 5)) == 0xd4388e00) {
      static const char *const keys[] = {"IA", "IB", "DA", "DB"};
      f.text =
          std::string("pointer authentication failed: wrong signature (key ") +
          keys[insn >> 5 & 3] + "), breakpoint instruction";
    }

    f.sig = intno == Breakpoint ? 5 : 4;
    f.sigCode = 1;
    f.addr = reg(Reg::PC) & ~1ull;

    if (!gdb || !gdb->faultLater(f))
      sigs.faultLater(f);

    return;
  }

  if (intno == DataAbort) {
    throw Fail(
        EXIT_ALIGN_FAULT,
        std::string("data abort (alignment fault of ") +
            (ai->a64 ? "an exclusive or ordered access" : "ldrexd or strexd") +
            "), " + where());
  }

  if (intno != SupervisorCall) {
    throw Fail(EXIT_OTHER_EXCEPTION,
               fmt("unexpected exception %d, %s", intno, where().c_str()));
  }

  calls.dispatch();
}
