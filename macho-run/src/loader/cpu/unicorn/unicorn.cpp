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

// UnicornCpu: setup, the processor model and pointer authentication.
#include "unicorn.h"
#include <memory>

const UcApi *ucf;

UnicornCpu::UnicornCpu(ArchKind a, const CpuOptions &o, CpuHandler *h)
    : arch(a), opts(o), handler(h) {
  uc_err e;

  switch (a) {
  case ARCH_ARM64:
  case ARCH_ARM64_32:
    e = ucf->open(UC_ARCH_ARM64, UC_MODE_ARM, &uc);
    break;

  case ARCH_ARM32:
    e = ucf->open(UC_ARCH_ARM, UC_MODE_ARM, &uc);
    break;

  case ARCH_I386:
    e = ucf->open(UC_ARCH_X86, UC_MODE_32, &uc);
    break;

  default:
    e = ucf->open(UC_ARCH_X86, UC_MODE_64, &uc);
    break;
  }

  if (e != UC_ERR_OK) {
    throw Fail(EXIT_INTERNAL,
               std::string("internal error: ") + ucf->strerror(e));
  }

  setModel(o.model);
  addHooks();

  if (a == ARCH_ARM64 || a == ARCH_ARM64_32)
    minMax.reset(new SignedMinMaxFix(*ucf, uc, *this));
}

UnicornCpu::~UnicornCpu() {
  if (timerState && timerState->pid == getpid()) {
    std::lock_guard<std::mutex> lk(timerState->mu);
    timerState->quit = true;
    timerState->cv.notify_one();
  }

  if (watchRegs)
    ucf->context_free(watchRegs);

  ucf->close(uc);
}

bool UnicornCpu::enablePtrauth() {
  std::unique_ptr<PointerSigner> s(new PointerSigner(*ucf));

  if (!s->start() || !setUpPtrauth(*ucf, uc))
    return false;

  signer = std::move(s);
  return true;
}

bool UnicornCpu::checksPointers() const { return signer != nullptr; }

uint64_t UnicornCpu::stripPointer(uint64_t p) const {
  return signer ? p & ((1ull << PtrauthAddressBits) - 1) : p;
}

void UnicornCpu::setModel(const std::string &m) {
  int model = -1;

  if (arch == ARCH_ARM32) {
    if (m == "a7")
      model = UC_CPU_ARM_CORTEX_A7;
    else if (m == "a8")
      model = UC_CPU_ARM_CORTEX_A8;
    else if (m == "a9")
      model = UC_CPU_ARM_CORTEX_A9;
    else if (m == "1176")
      model = UC_CPU_ARM_1176;
    else if (m == "a15")
      model = UC_CPU_ARM_CORTEX_A15;
  } else if (arch == ARCH_I386) {
    if (m == "coreduo")
      model = UC_CPU_X86_COREDUO;
    else if (m == "core2duo")
      model = UC_CPU_X86_CORE2DUO;
    else if (m == "penryn")
      model = UC_CPU_X86_PENRYN;
  } else if (arch == ARCH_X86_64) {
    if (m == "haswell")
      model = UC_CPU_X86_HASWELL;
    else if (m == "skylake")
      model = UC_CPU_X86_SKYLAKE_CLIENT;
    else if (m == "nehalem")
      model = UC_CPU_X86_NEHALEM;
    else if (m == "qemu64")
      model = UC_CPU_X86_QEMU64;
  } else {
    if (m == "max")
      model = UC_CPU_ARM64_MAX;
    else if (m == "a72")
      model = UC_CPU_ARM64_A72;
    else if (m == "a57")
      model = UC_CPU_ARM64_A57;
    else if (m == "a53")
      model = UC_CPU_ARM64_A53;
  }

  if (model < 0) {
    throw Fail(EXIT_BAD_IMAGE,
               "--cpu " + m + " is not a processor of this architecture");
  }

  ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_CPU_MODEL, 1), model);
}

std::unique_ptr<Cpu> makeUnicornCpu(ArchKind arch, const CpuOptions &o,
                                    CpuHandler *h) {
  ucf = loadUnicorn();
  return std::unique_ptr<Cpu>(new UnicornCpu(arch, o, h));
}
