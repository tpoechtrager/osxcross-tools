// The signed maximum and minimum of LSE (LDSMAX, LDSMIN) with 8, 16 and 32
// bits, which Unicorn 2.1.4 compares as unsigned values: it extends the value
// in memory and the operand with zeros. A hook at each of these instructions
// writes the right result into memory after Unicorn has run it.
#pragma once
#include "unicorn-api.h"
#include "cpu/memory.h"
#include <set>

class SignedMinMaxFix {
public:
  // MEM reads the memory of UC, an AArch64 engine.
  SignedMinMaxFix(const UcApi &ucf, uc_engine *uc, Memory &mem)
      : ucf(ucf), uc(uc), mem(mem) {}

  SignedMinMaxFix(const SignedMinMaxFix &) = delete;
  SignedMinMaxFix &operator=(const SignedMinMaxFix &) = delete;

  // Hooks the instructions in [ADDR, ADDR + SIZE), which holds code.
  void scan(uint64_t addr, uint64_t size);

  // The run has ended at PC, with a fault unless OK. An instruction that ran
  // last gets its result here.
  void finish(bool ok, uint64_t pc);

private:
  static void onCode(uc_engine *u, uint64_t address, uint32_t size, void *user);
  void begin(uint64_t pc);
  void apply();

  const UcApi &ucf;
  uc_engine *uc;
  Memory &mem;
  std::set<uint64_t> sites; // the hooked instructions

  // The instruction that is running, with the result that memory has to have
  // after it.
  struct {
    bool on;
    uint64_t pc, addr, value;
    unsigned bytes;
  } pending = {};
};
