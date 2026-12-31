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

#ifndef OSXCROSS_MACHO_RUN_CPU_DYNARMIC_PTRAUTH_H
#define OSXCROSS_MACHO_RUN_CPU_DYNARMIC_PTRAUTH_H

// Pointer authentication for arm64e programs in dynarmic, which has the
// instructions only for a CPU whose keys are switched off. It gives the others
// to the backend one by one (DynarmicCpu::authenticate). The signatures behave
// as on a CPU without FEAT_FPAC: a pointer that fails gets an error code, and
// its use faults. Their values are those of a hash and not of QARMA5; a program
// cannot tell.

#include <cstdint>

namespace ptrauth {

// As on Darwin, a user address has 47 bits, the top byte of a data address is
// ignored, and that of a code address belongs to the signature. Bit 55 tells
// the kernel's half of the address space.
const int AddressBits = 47;
const uint64_t Address = (1ull << AddressBits) - 1, Kernel = 1ull << 55,
               Tag = 0xffull << 56;
const uint64_t DataSignature = Kernel - 1 - Address,
               CodeSignature = DataSignature | Tag;

enum Key { IA, IB, DA, DB }; // as AuthPointer::key

// The keys are constants: a signature stays valid in the child of a fork, and
// every run gives the same values.
inline uint64_t hash(uint64_t pointer, uint64_t modifier, Key key) {
  static const uint64_t Keys[4][2] = {
      {0x243f6a8885a308d3ull, 0x13198a2e03707344ull},
      {0x9216d5d98979fb1bull, 0xd1310ba698dfb5acull},
      {0x2ffd72dbd01adfb7ull, 0xb8e1afed6a267e96ull},
      {0xba7c9045f12c7f99ull, 0x24a19947b3916cf7ull}};
  const unsigned __int128 a = (unsigned __int128)(pointer ^ Keys[key][0]) *
                              ((modifier ^ Keys[key][1]) | 1);
  const uint64_t m = (uint64_t)a ^ (uint64_t)(a >> 64);
  const unsigned __int128 b =
      (unsigned __int128)(m ^ modifier ^ Keys[key][1]) * 0x9e3779b97f4a7c15ull;
  return (uint64_t)b ^ (uint64_t)(b >> 64);
}

// The error code of a failed pointer: 1 for the A keys and 2 for the B keys.
inline uint64_t errorCode(Key key) { return key == IA || key == DA ? 1 : 2; }

const int CodeError = 61, DataError = 53; // the lowest bit of the error code

inline uint64_t signatureBits(Key key) {
  return key <= IB ? CodeSignature : DataSignature;
}

inline uint64_t strip(uint64_t pointer, Key key) {
  const uint64_t bits = signatureBits(key);
  return pointer & Kernel ? pointer | bits : pointer & ~bits;
}

inline uint64_t sign(uint64_t pointer, uint64_t modifier, Key key) {
  const uint64_t bits = signatureBits(key),
                 upper = key <= IB ? 1ull << 63 : Kernel,
                 extended = pointer & bits;
  const uint64_t address =
      pointer & upper ? pointer | bits | Kernel : pointer & ~(bits | Kernel);
  uint64_t signature = hash(address, modifier, key);

  // Signing a signed or failed pointer must not give a valid one.
  if (extended && extended != bits)
    signature ^= key <= IB ? 1ull << 62 : 1ull << 54;

  // dynarmic drops the top byte of a jump target. The other bits have to say
  // that it is no address, and that it is not a pointer that failed.
  if (key <= IB && !(signature & DataSignature & ~(3ull << DataError)))
    signature |= 1ull << AddressBits;

  return (address & ~bits) | (signature & bits);
}

// A pointer with a wrong signature gets the error code. In a code address it is
// also at the place of the data addresses, so that it stays when dynarmic drops
// the top byte.
inline uint64_t authenticate(uint64_t pointer, uint64_t modifier, Key key) {
  const uint64_t address = strip(pointer, key);

  if (sign(address, modifier, key) == pointer)
    return address;

  const uint64_t error =
      key <= IB ? errorCode(key) << CodeError | errorCode(key) << DataError
                : errorCode(key) << DataError;
  const uint64_t mask =
      key <= IB ? 3ull << CodeError | 3ull << DataError : 3ull << DataError;
  return (address & ~mask) | error;
}

// The address that the CPU reports for a jump to PC, which may lack the top
// byte.
inline uint64_t faultAddress(uint64_t pc) {
  const uint64_t error = pc >> DataError & 3;
  return (error == 1 || error == 2) &&
                 !(pc & DataSignature & ~(3ull << DataError))
             ? (pc & Address) | error << CodeError
             : pc;
}

// PACIASP and the other instructions for lr or x17 are hints, which dynarmic
// ignores. The same operation as an instruction that is not a hint; INSN if it
// is another one.
inline uint32_t withoutHint(uint32_t insn) {
  if ((insn & 0xfffffd1f) != 0xd503211f)
    return insn;

  // authenticate, key B
  const uint32_t operation = (insn >> 7 & 1) << 2 | (insn >> 6 & 1);
  const bool x17 = !(insn >> 9 & 1), sp = insn >> 5 & 1;

  if (x17 && sp)
    return insn;

  // The modifier is x16, sp or zero (bit 13).
  return 0xdac10000 | (x17 || sp ? 0 : 1 << 13) | operation << 10 |
         (x17 ? 16u : 31u) << 5 | (x17 ? 17u : 30u);
}

} // namespace ptrauth

#endif // OSXCROSS_MACHO_RUN_CPU_DYNARMIC_PTRAUTH_H
