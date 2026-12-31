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

#ifndef OSXCROSS_MACHO_RUN_DEBUGGER_GDB_STUB_H
#define OSXCROSS_MACHO_RUN_DEBUGGER_GDB_STUB_H

// A stub of the GDB remote serial protocol (macho-run --gdb PORT) for LLDB and
// GDB. It serves the registers and the memory of the guest, breakpoints, single
// steps, the threads of the scheduler, stop signals and the list of the loaded
// Mach-O images. The program stops before its first instruction until a
// debugger connects and continues it. Unicorn only: the stub runs in the
// execution loop of Machine::execute, between two runs of the CPU.

#include <cstdint>
#include <string>
#include <tuple>
#include <vector>
#include "cpu/cpu.h"
#include "debugger/gdb-connection.h"

class Machine;

class GdbStub {
public:
  GdbStub(Machine &m, int port);
  GdbStub(const GdbStub &) = delete;
  GdbStub &operator=(const GdbStub &) = delete;

  // Wait for the debugger on the port of --gdb. The program stops before its
  // first instruction.
  void waitForDebugger();

  // Before a run of the CPU: serve the debugger while the program is stopped.
  // START is where the run begins (the debugger may change it), COUNT and
  // TIMEOUT_US its limits (a single step runs one instruction; a run is cut
  // short so that an interrupt from the debugger is seen).
  void beforeRun(uint64_t &start, uint64_t &count, uint64_t &timeoutUs);

  // After a run without a fault. True when the program stops for the debugger
  // now (a breakpoint, a single step or an interrupt): the loop then skips the
  // scheduler and signal points and serves the debugger before the next run.
  bool afterRun();

  // A fault of the CPU (a signal for the program). True when the debugger
  // discards it: the loop runs on from the registers it left. False: the
  // program takes the signal as without a debugger.
  bool fault(const Fault &f);

  // A fault noticed in a hook of the CPU (breakpoint instruction, division by
  // zero): the stub keeps it and stops the run. False when no debugger is
  // connected (Signals::faultLater takes it).
  bool faultLater(const Fault &f);

  // The program has ended: tell the debugger and close the connection. SIG: the
  // Darwin signal that ended it.
  void exited(int status, int sig = 0);

  // dlopen or dlclose changed the image list: GDB gets a stop with "library:",
  // after which it reads the list again and continues by itself (LLDB reads the
  // list at its next stop).
  void imagesChanged();

  // In the child of a fork: the connection belongs to the parent.
  void forked();

  bool active() const { return connection.isOpen(); }

private:
  struct RegDef {
    std::string name;
    int bits;
    const char *type;
    const char *generic; // pc, sp, fp, ra, flags or null
    int dwarf, eh;       // -1: none
    int feature;         // index in features
  };

  Machine &m;
  int port;
  GdbConnection connection;
  // the client sent qHostInfo: library sections are mach headers (see
  // librariesXml)
  bool lldb = false;
  bool swbreak = false;    // the client understands the swbreak stop reason
  bool threadList = false; // QListThreadsInStopReply
  std::vector<std::string> features;
  std::vector<RegDef> regs;
  std::vector<uint64_t> breakpoints;
  // address, length, type (1 write, 2 read, 3 both)
  std::vector<std::tuple<uint64_t, uint64_t, int>> watchpoints;
  // the access of the last watchpoint stop
  uint64_t watchAddr = 0;
  int watchType = 0;
  bool imagesStop = false; // a stop for GDB after dlopen or dlclose

  // The current stop. SIG 0: none (the program runs).
  int stopSig = 0;
  // breakpoint, trace, signal (LLDB), null: a signal of the program
  const char *stopReason = nullptr;
  uint64_t stopThread = 1;
  bool stopPending = false; // report SIG and serve before the next run
  // the stop at the start, which the debugger asks for with "?"
  bool firstStop = true;
  bool stepping = false;    // the next run executes one instruction
  bool interrupted = false; // 0x03 from the debugger
  // a fault of faultLater is waiting for the debugger's decision
  bool hasLaterFault = false;
  Fault laterFault;
  // the signal the debugger continued with (C, S, vCont;C)
  int resumeSig = 0;
  uint64_t regThread = 0; // Hg: the thread of g, G, p, P (0: the stopped one)
  // signature of the image list that the debugger knows
  uint64_t imagesSeen = 0;

  void addReg(const std::string &name, int bits, const char *type,
              const char *generic, int dwarf, int eh, int feature);
  void setupRegs();
  void setupRegsArm64();
  void setupRegsArm();
  void setupRegsX64();
  void setupRegsI386();
  std::string targetXml();
  std::string librariesXml();
  std::string imagesJson(const std::vector<uint64_t> &only);
  // path and mach header of every loaded image
  std::vector<std::pair<std::string, uint64_t>> imageList();
  uint64_t imagesSignature();
  uint64_t firstSection(uint64_t header);

  void serve();
  std::string stopReply(uint64_t thread);
  bool handle(const std::string &p, bool &resume);
  void setThread(const std::string &p);
  void threadAlive(const std::string &arg);
  void readRegister(const std::string &arg);
  void writeRegister(const std::string &arg);
  void readMemory(const std::string &arg);
  void writeMemory(const std::string &arg);
  bool changeBreakpoint(const std::string &p);
  bool continuePacket(char action, const std::string &arg);
  [[noreturn]] void killProgram();
  void detach();
  bool resumeThreads(const std::string &p);
  void sendHostInfo(bool proc);
  void sendLibraryInfos(const std::string &a);
  bool query(const std::string &p);
  bool resumeAction(char action, int sig, uint64_t thread, uint64_t addr,
                    bool hasAddr);
  std::string readRegs(uint64_t thread);
  bool writeRegs(uint64_t thread, const std::string &hex);
  bool regIO(uint64_t thread, size_t n, std::vector<uint8_t> &v, bool write);
  std::string xfer(const std::string &data, const std::string &range);
  bool setBreakpoint(uint64_t addr, bool on);
  void pollInterrupt();
  void dropWatchpoints();
};

#endif // OSXCROSS_MACHO_RUN_DEBUGGER_GDB_STUB_H
