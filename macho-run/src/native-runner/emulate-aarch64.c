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

/* The instructions of LSE, RCpc, RCpc2, SHA3, DotProd, RDM and LOR, the atomic
 * accesses that are not aligned, and emulate_insn(), which hands the others to
 * the other emulate-*.c files. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

/* An operand: register 31 is the zero register. */
static uint64_t reg(const struct mrun_state *s, unsigned r) {
  return r == 31 ? 0 : s->x[r];
}

static void set_reg(struct mrun_state *s, unsigned r, uint64_t value) {
  if (r != 31)
    s->x[r] = value;
}

/* The base of an address: register 31 is sp, which must be aligned. Returns 0
 * if it is not. */
static int base(const struct mrun_state *s, unsigned r, uint64_t *address) {
  *address = s->x[r];
  return r != 31 || *address % 16 == 0;
}

/* SIZE is the size field of the instructions: the binary logarithm of the
 * bytes. */
static uint64_t zero_extend(uint64_t value, unsigned size) {
  unsigned unused = 64 - (8u << size);

  return value << unused >> unused;
}

static int64_t sign_extend(uint64_t value, unsigned size) {
  unsigned unused = 64 - (8u << size);

  return (int64_t)(value << unused) >> unused;
}

/* These three take the access_* function for 1 << SIZE bytes. */
static enum access_result load(uint64_t address, unsigned size,
                               uint64_t *value) {
  switch (size) {
  case 0:
    return access_load1(address, value);
  case 1:
    return access_load2(address, value);
  case 2:
    return access_load4(address, value);
  default:
    return access_load8(address, value);
  }
}

static enum access_result store(uint64_t address, unsigned size,
                                uint64_t value) {
  switch (size) {
  case 0:
    return access_store1(address, value);
  case 1:
    return access_store2(address, value);
  case 2:
    return access_store4(address, value);
  default:
    return access_store8(address, value);
  }
}

static enum access_result cas(uint64_t address, unsigned size,
                              uint64_t *expected, uint64_t value) {
  switch (size) {
  case 0:
    return access_cas1(address, expected, value);
  case 1:
    return access_cas2(address, expected, value);
  case 2:
    return access_cas4(address, expected, value);
  default:
    return access_cas8(address, expected, value);
  }
}

static enum mrun_result atomic(uint32_t insn, struct mrun_state *s) {
#define SIZES(operation)                                                       \
  {access_##operation##1, access_##operation##2, access_##operation##4,        \
   access_##operation##8}
  /* by bits 15 to 12 of the instruction */
  static access_atomic *const operations[][4] = {
      SIZES(ldadd),  SIZES(ldclr),  SIZES(ldeor),  SIZES(ldset), SIZES(ldsmax),
      SIZES(ldsmin), SIZES(ldumax), SIZES(ldumin), SIZES(swp)};
#undef SIZES
  unsigned size = insn >> 30, op = insn >> 12 & 15,
           is_signed = op == 4 || op == 5;
  uint64_t operand = reg(s, RM(insn)), address, old;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;

  operand = is_signed ? (uint64_t)sign_extend(operand, size)
                      : zero_extend(operand, size);
  if (operations[op][size](address, operand, &old) == ACCESS_FAULT)
    return MRUN_FAULT;

  set_reg(s, RD(insn), old);
  return MRUN_DONE;
}

static enum mrun_result compare_and_swap(uint32_t insn, struct mrun_state *s) {
  uint64_t value = reg(s, RM(insn)), address;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;
  if (cas(address, insn >> 30, &value, reg(s, RD(insn))) == ACCESS_FAULT)
    return MRUN_FAULT;

  set_reg(s, RM(insn), value);
  return MRUN_DONE;
}

static enum mrun_result compare_and_swap_pair(uint32_t insn,
                                              struct mrun_state *s) {
  unsigned rs = RM(insn), rt = RD(insn);
  uint64_t value[2] = {reg(s, rs), reg(s, rs + 1)}, address;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;

  if (insn >> 30 & 1) {
    if (access_cas16(address, value, reg(s, rt), reg(s, rt + 1)) ==
        ACCESS_FAULT)
      return MRUN_FAULT;
  } else { /* two words: one access of 8 bytes */
    value[0] = (uint32_t)value[0] | value[1] << 32;
    if (access_cas8(address, value,
                    (uint32_t)reg(s, rt) | reg(s, rt + 1) << 32) ==
        ACCESS_FAULT)
      return MRUN_FAULT;
    value[1] = value[0] >> 32;
    value[0] = (uint32_t)value[0];
  }

  set_reg(s, rs, value[0]);
  set_reg(s, rs + 1, value[1]);
  return MRUN_DONE;
}

static enum mrun_result load_acquire(uint32_t insn, struct mrun_state *s) {
  uint64_t address, value;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;
  if (load(address, insn >> 30, &value) == ACCESS_FAULT)
    return MRUN_FAULT;

  set_reg(s, RD(insn), value);
  return MRUN_DONE;
}

/* ldapur and stlur: a signed offset of 9 bits, and loads that extend the sign.
 */
static enum mrun_result load_store_offset(uint32_t insn, struct mrun_state *s) {
  unsigned size = insn >> 30, opc = insn >> 22 & 3;
  uint64_t address, value;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;
  address += (uint64_t)((int64_t)((uint64_t)insn << 43) >> 55);

  if (opc == 0)
    return store(address, size, reg(s, RD(insn))) == ACCESS_FAULT ? MRUN_FAULT
                                                                  : MRUN_DONE;

  if (load(address, size, &value) == ACCESS_FAULT)
    return MRUN_FAULT;
  if (opc == 2)
    value = (uint64_t)sign_extend(value, size);
  if (opc == 3)
    value = (uint32_t)sign_extend(value, size);

  set_reg(s, RD(insn), value);
  return MRUN_DONE;
}

/* ldlar and stllr of LOR. */
static enum mrun_result load_store_ordered(uint32_t insn,
                                           struct mrun_state *s) {
  unsigned size = insn >> 30;
  uint64_t address, value;

  if (!base(s, RN(insn), &address))
    return MRUN_SP_ALIGN;

  if (!(insn >> 22 & 1))
    return store(address, size, reg(s, RD(insn))) == ACCESS_FAULT ? MRUN_FAULT
                                                                  : MRUN_DONE;

  if (load(address, size, &value) == ACCESS_FAULT)
    return MRUN_FAULT;

  set_reg(s, RD(insn), value);
  return MRUN_DONE;
}

static uint64_t rotate_right(uint64_t value, unsigned n) {
  return value >> n | value << (-n & 63);
}

static void sha3(enum a64_kind kind, uint32_t insn, struct mrun_state *s) {
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)], *a = s->v[RA(insn)];
  uint64_t result[2];

  for (int i = 0; i < 2; i++)
    switch (kind) {
    case A64_EOR3:
      result[i] = n[i] ^ m[i] ^ a[i];
      break;
    case A64_BCAX:
      result[i] = n[i] ^ (m[i] & ~a[i]);
      break;
    case A64_RAX1:
      result[i] = n[i] ^ rotate_right(m[i], 63);
      break;
    default: /* xar */
      result[i] = rotate_right(n[i] ^ m[i], insn >> 10 & 63);
      break;
    }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

static uint32_t word(const uint64_t *v, unsigned i) {
  return (uint32_t)(v[i / 2] >> i % 2 * 32);
}

static void dot_product(enum a64_kind kind, uint32_t insn,
                        struct mrun_state *s) {
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)], *d = s->v[RD(insn)];
  unsigned words = insn >> 30 & 1 ? 4 : 2, is_unsigned = insn >> 29 & 1;
  unsigned element = (insn >> 11 & 1) << 1 | (insn >> 21 & 1);
  /* the upper half is cleared if there are two words */
  uint64_t result[2] = {0, 0};

  for (unsigned i = 0; i < words; i++) {
    uint32_t a = word(n, i), b = word(m, kind == A64_DOT_ELEMENT ? element : i),
             sum = word(d, i);

    for (int shift = 0; shift < 32; shift += 8)
      sum += is_unsigned
                 ? (a >> shift & 255) * (b >> shift & 255)
                 : (uint32_t)((int8_t)(a >> shift) * (int8_t)(b >> shift));
    result[i / 2] |= (uint64_t)sum << i % 2 * 32;
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

/* Element I of 8 << SIZE bits, with its sign. */
static int64_t element(const uint64_t *v, unsigned i, unsigned size) {
  unsigned bit = i * (8u << size);

  return sign_extend(v[bit / 64] >> bit % 64, size);
}

/* sqrdmlah and sqrdmlsh of halfwords and words: D plus or minus twice the
 * product, rounded, the upper half of that with saturation. QC of FPSR records
 * a saturation. */
static void rounding_multiply_add(uint32_t insn, struct mrun_state *s) {
  unsigned size = insn >> 22 & 3, bits = 8u << size, rm = RM(insn), index = 0;
  int scalar = insn >> 28 & 1, by_element = insn >> 24 & 1;
  unsigned lanes = scalar ? 1 : (insn >> 30 & 1 ? 128 : 64) / bits;
  int64_t factor = (insn >> (by_element ? 13 : 11) & 1) ? -2 : 2,
          max = (int64_t)((1ull << (bits - 1)) - 1);
  uint64_t result[2] = {0, 0};

  if (by_element) {
    index = (insn >> 11 & 1) << 1 | (insn >> 21 & 1);
    if (size == 1) {
      index = index << 1 | (insn >> 20 & 1);
      rm &= 15;
    }
  }

  for (unsigned i = 0; i < lanes; i++) {
    int64_t n = element(s->v[RN(insn)], i, size),
            m = element(s->v[rm], by_element ? index : i, size);
    __int128 sum = ((__int128)element(s->v[RD(insn)], i, size) << bits) +
                   (__int128)factor * n * m + ((__int128)1 << (bits - 1));
    __int128 high = sum >> bits;

    if (high > max || high < -max - 1) {
      high = high > max ? max : -max - 1;
      *s->fpsr |= 1u << 27; /* QC */
    }
    result[i * bits / 64] |= zero_extend((uint64_t)high, size) << i * bits % 64;
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

/* An operation on the BYTES at ADDRESS, which are inside 16 bytes but not
 * aligned, as a compare and swap of these 16 bytes. Bits 15 to 12 of the
 * instructions of LSE number the operations; a load stores the old value again.
 */
enum { OP_SWAP = 8, OP_LOAD, OP_CAS };

static uint64_t compute(unsigned op, unsigned size, uint64_t old,
                        uint64_t operand, uint64_t expected) {
  int64_t a = sign_extend(old, size), b = sign_extend(operand, size);

  operand = zero_extend(operand, size);

  switch (op) {
  case 0:
    return old + operand;
  case 1:
    return old & ~operand;
  case 2:
    return old ^ operand;
  case 3:
    return old | operand;
  case 4:
    return a > b ? old : operand;
  case 5:
    return a < b ? old : operand;
  case 6:
    return old > operand ? old : operand;
  case 7:
    return old < operand ? old : operand;
  case OP_SWAP:
    return operand;
  case OP_LOAD:
    return old;
  default:
    return old == zero_extend(expected, size) ? operand : old;
  }
}

/* The value of 1 << SIZE bytes from byte AT of the 16 bytes in PAIR. */
static uint64_t extract(const uint64_t *pair, unsigned at, unsigned size) {
  unsigned __int128 all = (unsigned __int128)pair[1] << 64 | pair[0];

  return zero_extend((uint64_t)(all >> at * 8), size);
}

static enum mrun_result update(uint64_t address, unsigned size, unsigned op,
                               uint64_t operand, uint64_t expected,
                               uint64_t *old) {
  uint64_t start = address & ~15ull, now[2] = {0, 0};
  unsigned at = address & 15;
  unsigned __int128 mask = (unsigned __int128)zero_extend(~0ull, size)
                           << at * 8;

  for (;;) {
    *old = extract(now, at, size);

    unsigned __int128 next = ((unsigned __int128)now[1] << 64 | now[0]) & ~mask;
    next |= (unsigned __int128)zero_extend(
                compute(op, size, *old, operand, expected), size)
            << at * 8;

    switch (access_cas16(start, now, (uint64_t)next, (uint64_t)(next >> 64))) {
    case ACCESS_DONE:
      return MRUN_DONE;
    case ACCESS_DIFFERENT:
      break;
    default: /* memory that is only readable: each half is one access */
      if (op != OP_LOAD || access_load8(start, now) == ACCESS_FAULT ||
          access_load8(start + 8, now + 1) == ACCESS_FAULT)
        return MRUN_FAULT;
      *old = extract(now, at, size);
      return MRUN_DONE;
    }
  }
}

enum mrun_result emulate_unaligned(uint32_t insn, struct mrun_state *s,
                                   struct mrun_exclusive *x, uint64_t *where) {
  unsigned size = insn >> 30, rt = RD(insn), rs = RM(insn),
           is_load = insn >> 22 & 1;
  uint64_t address = s->x[RN(insn)], old;
  enum a64_kind kind = a64_decode(insn);
  enum mrun_result result;

  if (RN(insn) == 31 && address % 16)
    return MRUN_UNKNOWN;
  if (kind == A64_LDAPUR)
    address += (uint64_t)((int64_t)((uint64_t)insn << 43) >> 55);
  if (address % 16 + (1u << size) > 16)
    return MRUN_UNKNOWN;
  *where = address;

  if (kind == A64_ATOMIC || kind == A64_CAS) {
    int is_cas = kind == A64_CAS;

    result = update(address, size, is_cas ? OP_CAS : insn >> 12 & 15,
                    reg(s, is_cas ? rt : rs), reg(s, rs), &old);
    if (result == MRUN_DONE)
      set_reg(s, is_cas ? rs : rt, old);
    return result;
  }

  if ((insn & 0x3fa00000) == 0x08000000 && !is_load) { /* stxr, stlxr */
    if (x->size != size + 1 || x->address != address) {
      x->size = 0; /* a store exclusive ends the reservation, stored or not */
      set_reg(s, rs, 1);
      return MRUN_DONE;
    }
    result = update(address, size, OP_CAS, reg(s, rt), x->value, &old);
    if (result == MRUN_DONE) {
      set_reg(s, rs, old != x->value);
      x->size = 0;
    }
    return result;
  }

  if (kind == A64_LDAPUR) {
    unsigned opc = insn >> 22 & 3;

    if (opc == 0)
      return update(address, size, OP_SWAP, reg(s, rt), 0, &old);
    result = update(address, size, OP_LOAD, 0, 0, &old);
    if (opc == 2)
      old = (uint64_t)sign_extend(old, size);
    if (opc == 3)
      old = (uint32_t)sign_extend(old, size);
  } else if (kind == A64_LDAPR ||
             ((insn & 0x3f200000) == 0x08000000 && is_load)) {
    /* ldxr, ldaxr, ldar, ldlar */
    result = update(address, size, OP_LOAD, 0, 0, &old);
  } else if ((insn & 0x3fa00000) == 0x08800000) { /* stlr, stllr */
    return update(address, size, OP_SWAP, reg(s, rt), 0, &old);
  } else {
    return MRUN_UNKNOWN;
  }

  if (result == MRUN_DONE) {
    set_reg(s, rt, old);
    if ((insn & 0x3fa00000) == 0x08000000) {
      x->address = address;
      x->value = old;
      x->size = size + 1;
    }
  }
  return result;
}

enum mrun_result emulate_insn(uint32_t insn, struct mrun_state *s) {
  enum a64_kind kind = a64_decode(insn);

  switch (kind) {
  case A64_ATOMIC:
    return atomic(insn, s);
  case A64_CAS:
    return compare_and_swap(insn, s);
  case A64_CASP:
    return compare_and_swap_pair(insn, s);
  case A64_LDAPR:
    return load_acquire(insn, s);
  case A64_LDAPUR:
    return load_store_offset(insn, s);
  case A64_EOR3:
  case A64_BCAX:
  case A64_RAX1:
  case A64_XAR:
    if (!s->v)
      return MRUN_UNKNOWN;
    sha3(kind, insn, s);
    return MRUN_DONE;
  case A64_DOT:
  case A64_DOT_ELEMENT:
    if (!s->v)
      return MRUN_UNKNOWN;
    dot_product(kind, insn, s);
    return MRUN_DONE;
  case A64_RDM:
    if (!s->v)
      return MRUN_UNKNOWN;
    rounding_multiply_add(insn, s);
    return MRUN_DONE;
  case A64_FCMA:
    if (!s->v)
      return MRUN_UNKNOWN;
    if ((insn >> 22 & 3) == 1)
      return emulate_half(kind, insn, s);
    return emulate_float(kind, insn, s);
  case A64_JSCVT:
  case A64_FRINTTS:
    return s->v ? emulate_float(kind, insn, s) : MRUN_UNKNOWN;
  case A64_AES:
  case A64_PMULL:
  case A64_SHA1:
  case A64_SHA256:
  case A64_SHA512:
  case A64_CRC32:
    return emulate_crypto(kind, insn, s);
  case A64_FLAGM:
  case A64_FLAGM2:
  case A64_SB:
  case A64_DIT:
  case A64_SSBS:
  case A64_DPB:
  case A64_DPB2:
  case A64_SPECRES:
  case A64_PAUTH_BRANCH:
  case A64_PAUTH_LOAD:
  case A64_PAUTH_DATA:
  case A64_PACGA:
    return emulate_system(kind, insn, s);
  case A64_LOR: /* ldlar as ldar, stllr as stlr, which order more */
    return load_store_ordered(insn, s);
  case A64_FP16:
  case A64_FHM:
    return s->v ? emulate_half(kind, insn, s) : MRUN_UNKNOWN;
  default:
    return MRUN_UNKNOWN;
  }
}
