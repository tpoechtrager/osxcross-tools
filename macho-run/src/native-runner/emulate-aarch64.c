/* See emulate-aarch64.h. */
#include "emulate-aarch64.h"
#include "insn-aarch64.h"

/* The register fields of an instruction. */
#define RD(insn) ((insn)&31)
#define RN(insn) ((insn) >> 5 & 31)
#define RA(insn) ((insn) >> 10 & 31)
#define RM(insn) ((insn) >> 16 & 31)

/* An operand: register 31 is the zero register. */
static uint64_t reg(const struct emu_state* s, unsigned r) {
  return r == 31 ? 0 : s->x[r];
}

static void set_reg(struct emu_state* s, unsigned r, uint64_t value) {
  if (r != 31)
    s->x[r] = value;
}

/* The base of an address: register 31 is sp, which must be aligned. Returns 0 if it is not. */
static int base(const struct emu_state* s, unsigned r, uint64_t* address) {
  *address = s->x[r];
  return r != 31 || *address % 16 == 0;
}

/* SIZE is the size field of the instructions: the binary logarithm of the bytes. */
static uint64_t zero_extend(uint64_t value, unsigned size) {
  unsigned unused = 64 - (8u << size);

  return value << unused >> unused;
}

static int64_t sign_extend(uint64_t value, unsigned size) {
  unsigned unused = 64 - (8u << size);

  return (int64_t)(value << unused) >> unused;
}

static enum access_result load(uint64_t address, unsigned size, uint64_t* value) {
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

static enum access_result store(uint64_t address, unsigned size, uint64_t value) {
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

static enum access_result cas(uint64_t address, unsigned size, uint64_t* expected, uint64_t value) {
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

/* The value that the atomic operation OP (bits 15 to 12 of the instruction) writes. */
static uint64_t combine(unsigned op, unsigned size, uint64_t old, uint64_t operand) {
  switch (op) {
    case 0: /* ldadd */
      return old + operand;
    case 1: /* ldclr */
      return old & ~operand;
    case 2: /* ldeor */
      return old ^ operand;
    case 3: /* ldset */
      return old | operand;
    case 4: /* ldsmax */
      return sign_extend(old, size) > sign_extend(operand, size) ? old : operand;
    case 5: /* ldsmin */
      return sign_extend(old, size) < sign_extend(operand, size) ? old : operand;
    case 6: /* ldumax */
      return old > operand ? old : operand;
    case 7: /* ldumin */
      return old < operand ? old : operand;
    default: /* swp */
      return operand;
  }
}

static enum emu_result atomic(uint32_t insn, struct emu_state* s) {
  unsigned size = insn >> 30, op = insn >> 12 & 15;
  uint64_t operand = zero_extend(reg(s, RM(insn)), size), address, old;
  enum access_result r;

  if (!base(s, RN(insn), &address))
    return EMU_SP_ALIGN;

  r = load(address, size, &old);
  if (r == ACCESS_DONE)
    do
      r = cas(address, size, &old, combine(op, size, old, operand));
    while (r == ACCESS_DIFFERENT);
  if (r == ACCESS_FAULT)
    return EMU_FAULT;

  set_reg(s, RD(insn), old);
  return EMU_DONE;
}

static enum emu_result compare_and_swap(uint32_t insn, struct emu_state* s) {
  uint64_t value = reg(s, RM(insn)), address;

  if (!base(s, RN(insn), &address))
    return EMU_SP_ALIGN;
  if (cas(address, insn >> 30, &value, reg(s, RD(insn))) == ACCESS_FAULT)
    return EMU_FAULT;

  set_reg(s, RM(insn), value);
  return EMU_DONE;
}

static enum emu_result compare_and_swap_pair(uint32_t insn, struct emu_state* s) {
  unsigned rs = RM(insn), rt = RD(insn);
  uint64_t value[2] = {reg(s, rs), reg(s, rs + 1)}, address;

  if (!base(s, RN(insn), &address))
    return EMU_SP_ALIGN;

  if (insn >> 30 & 1) {
    if (access_cas16(address, value, reg(s, rt), reg(s, rt + 1)) == ACCESS_FAULT)
      return EMU_FAULT;
  } else { /* two words: one access of 8 bytes */
    value[0] = (uint32_t)value[0] | value[1] << 32;
    if (access_cas8(address, value, (uint32_t)reg(s, rt) | reg(s, rt + 1) << 32) == ACCESS_FAULT)
      return EMU_FAULT;
    value[1] = value[0] >> 32;
    value[0] = (uint32_t)value[0];
  }

  set_reg(s, rs, value[0]);
  set_reg(s, rs + 1, value[1]);
  return EMU_DONE;
}

static enum emu_result load_acquire(uint32_t insn, struct emu_state* s) {
  uint64_t address, value;

  if (!base(s, RN(insn), &address))
    return EMU_SP_ALIGN;
  if (load(address, insn >> 30, &value) == ACCESS_FAULT)
    return EMU_FAULT;

  set_reg(s, RD(insn), value);
  return EMU_DONE;
}

/* ldapur and stlur: a signed offset of 9 bits, and loads that extend the sign. */
static enum emu_result load_store_offset(uint32_t insn, struct emu_state* s) {
  unsigned size = insn >> 30, opc = insn >> 22 & 3;
  uint64_t address, value;

  if (!base(s, RN(insn), &address))
    return EMU_SP_ALIGN;
  address += (uint64_t)((int64_t)((uint64_t)insn << 43) >> 55);

  if (opc == 0)
    return store(address, size, reg(s, RD(insn))) == ACCESS_FAULT ? EMU_FAULT : EMU_DONE;

  if (load(address, size, &value) == ACCESS_FAULT)
    return EMU_FAULT;
  if (opc == 2)
    value = (uint64_t)sign_extend(value, size);
  if (opc == 3)
    value = (uint32_t)sign_extend(value, size);

  set_reg(s, RD(insn), value);
  return EMU_DONE;
}

static uint64_t rotate_right(uint64_t value, unsigned n) {
  return value >> n | value << (-n & 63);
}

static void sha3(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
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

static uint32_t word(const uint64_t* v, unsigned i) {
  return (uint32_t)(v[i / 2] >> i % 2 * 32);
}

static void dot_product(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)], *d = s->v[RD(insn)];
  unsigned words = insn >> 30 & 1 ? 4 : 2, is_unsigned = insn >> 29 & 1;
  unsigned element = (insn >> 11 & 1) << 1 | (insn >> 21 & 1);
  uint64_t result[2] = {0, 0}; /* the upper half is cleared if there are two words */

  for (unsigned i = 0; i < words; i++) {
    uint32_t a = word(n, i), b = word(m, kind == A64_DOT_ELEMENT ? element : i), sum = word(d, i);

    for (int shift = 0; shift < 32; shift += 8)
      sum += is_unsigned ? (a >> shift & 255) * (b >> shift & 255)
                         : (uint32_t)((int8_t)(a >> shift) * (int8_t)(b >> shift));
    result[i / 2] |= (uint64_t)sum << i % 2 * 32;
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

enum emu_result emulate_insn(uint32_t insn, struct emu_state* s) {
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
        return EMU_UNKNOWN;
      sha3(kind, insn, s);
      return EMU_DONE;
    case A64_DOT:
    case A64_DOT_ELEMENT:
      if (!s->v)
        return EMU_UNKNOWN;
      dot_product(kind, insn, s);
      return EMU_DONE;
    default:
      return EMU_UNKNOWN;
  }
}
