/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#include "core/machine.h"
#include "core/dynarmic-hint.h"
#include "core/scheduler.h"
#include "cpu/host-features.h"
#include "debugger/gdb-stub.h"
#include "signals/signals.h"
#include "support/color.h"
#include "support/own-descriptors.h"
#include "support/terminal-settings.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

Machine::Machine(const Options &o)
    : args(o), sched(new Scheduler(*this)), calls(new Syscalls(*this)),
      sigs(new Signals(*this)) {}

Machine::~Machine() = default;

bool Machine::trapFault(const Fault &f) { return sigs->fault(f); }

void Machine::trapPoint(bool afterCall) { sigs->threadPoint(afterCall); }

void Machine::threadGone(uint64_t id) { sigs->threadGone(id); }

uint32_t Machine::signalMask() { return sigs->mask(); }

void Machine::syscallInsn() { calls->dispatch(); }

void Machine::callOfChild(int fd) { calls->callOfChild(fd); }

std::vector<uint64_t> Machine::saveRanges() { return calls->saveRanges(); }

void Machine::loadRanges(const std::vector<uint64_t> &words) {
  calls->loadRanges(words);
}

std::string Machine::where() {
  std::string s;

  if (ai->x86) {
    s = fmt("pc=0x%llx sp=0x%llx", (unsigned long long)reg(Reg::PC),
            (unsigned long long)reg(Reg::SP));
  } else {
    s = fmt("pc=0x%08llx lr=0x%08llx",
            (unsigned long long)(reg(Reg::PC) &
                                 (ai->kind == ARCH_ARM32 ? ~1ull : ~0ull)),
            // Reg::PC of ARM32 carries the Thumb bit
            (unsigned long long)reg(Reg::LR));
  }

  return s + sched->whereSuffix();
}

// A fault that the program does not handle. SIGILL of a native program: the CPU
// may lack the instruction.
std::string Machine::faultMessage(const Fault &f) {
  if (!args.native || f.sig != 4)
    return f.text;

  uint8_t insn[4] = {};

  if (!mem().read(f.addr, insn, 4))
    return f.text;

  uint32_t word;
  memcpy(&word, insn, 4);

  if (ai->x86) {
    const std::string need = x86Feature(insn, missingHaswellFeatures());
    return f.text +
           fmt(": instruction bytes %02x %02x %02x %02x", insn[0], insn[1],
               insn[2], insn[3]) +
           (need.empty() ? "" : " (needs " + need + ")");
  }

  if (ai->kind == ARCH_ARM32) {
    if (!(reg(Reg::PC) & 1))
      return f.text + fmt(": instruction 0x%08x", word);

    // Thumb: one halfword, or two that start with 0xe800 or more.
    const uint32_t first = word & 0xffff;
    return f.text + (first < 0xe800 ? fmt(": instruction 0x%04x", first)
                                    : fmt(": instruction 0x%04x 0x%04x", first,
                                          word >> 16));
  }

  return f.text + fmt(": instruction 0x%08x (--unicorn emulates a compatible "
                      "CPU, much slower)",
                      word);
}

void Machine::openTrace() {
  if (!args.trace)
    return;

  if (args.traceFile.empty()) {
    traceOut = stderr;
    return;
  }

  int fd = open(args.traceFile.c_str(),
                O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);

  if (fd < 0) {
    throw Fail(2, "--trace: cannot open " + args.traceFile + ": " +
                      strerror(errno));
  }

  fd = loaderFd(fd);
  traceOut = fdopen(fd, "w");

  if (!traceOut) {
    throw Fail(2, "--trace: cannot open " + args.traceFile + ": " +
                      strerror(errno));
  }
}

// The Darwin signal of a failure whose exit status says which fault it was:
// SIGILL, SIGSEGV, SIGBUS, SIGTRAP.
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

void Machine::exitWith(const std::function<int()> &program) {
  int code, faultSig = 0;

  try {
    code = program();
  } catch (Fail &e) {
    const color::Style style;
    std::string prefix = "macho-run:", text = e.what();

    if (text.compare(0, 16, "internal error: ") == 0) {
      prefix += " internal error:";
      text.erase(0, 16);
    }

    fprintf(stderr, "%s %s\n", style.error(prefix).c_str(),
            style.markup(text).c_str());
    fputs(style.markup(e.details).c_str(), stderr);
    code = e.code;
    faultSig = e.sig ? e.sig : darwinSignalOf(e.code);
#if HAVE_DYNARMIC
    // SIGILL, SIGBUS or SIGSEGV that the program does not handle: the backend
    // may be the reason.
    if (args.dynarmic && !args.dynarmicForced && !args.quiet &&
        (faultSig == 4 || faultSig == 10 || faultSig == 11)) {
      fprintf(stderr, "%s %s\n", style.note("macho-run:").c_str(),
              dynarmicHint(args, "the program ran in").c_str());
    }
#endif
    shutdown(); // the helper must not outlive the loader
  } catch (std::exception &e) {
    // loader bug: never mistake it for a program result
    fprintf(stderr, "%s %s\n",
            color::Style().error("macho-run: internal error:").c_str(),
            e.what());
    code = EXIT_INTERNAL;
    shutdown();
  }

  fflush(nullptr);
  if (backend) { // null when the program could not be set up
    calls->childProcesses().reportTimes();
    backend->printCounters();
  }
  machSessionCleanup();
  terminal::restore();

  if (faultSig && args.guestChild)
    sigs->endByFault(faultSig);

  // Each run owns a process. Let the OS reclaim the mappings of the program on
  // success. After fork(), running host exit handlers here would run them
  // twice.
  _exit(code);
}
