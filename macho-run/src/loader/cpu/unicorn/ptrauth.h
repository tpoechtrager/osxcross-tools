// Pointer authentication for arm64e programs under Unicorn: the registers that
// switch it on, and the signatures of the pointers that the loader writes.
#pragma once
#include "unicorn-api.h"
#include "cpu/memory.h"
#include <memory>

// A user address of Darwin has 47 bits.
const int PTRAUTH_ADDRESS_BITS = 47;

// Makes the engine UC (AArch64, CPU model "max") check signatures. False when
// it does not take the registers.
bool setUpPtrauth(const UcApi &ucf, uc_engine *uc);

// Signs pointers with the instructions of an engine of its own, which has the
// same keys as the engine of the program. It works at any time, also while that
// one is in a system call.
class PointerSigner {
public:
  explicit PointerSigner(const UcApi &ucf) : ucf(ucf) {}

  ~PointerSigner();
  PointerSigner(const PointerSigner &) = delete;
  PointerSigner &operator=(const PointerSigner &) = delete;

  // False when this Unicorn does not sign.
  bool start();

  // The signed values of POINTERS, in their order.
  std::vector<uint64_t> sign(const std::vector<AuthPointer> &pointers);

private:
  const UcApi &ucf;
  uc_engine *uc = nullptr;
};
