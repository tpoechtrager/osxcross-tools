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

/* The areas and the ranges of text that may be changed, the code of the stubs,
 * the replacement of an instruction and the way out of a stub. See
 * patch-aarch64.h. */
#include "patch-aarch64.h"

#define PROT_RX 5
#define PROT_RWX 7
/* no host page of a system that runs these programs is larger */
#define DARWIN_PAGE 0x4000
/* of a branch, with room for the size of a stub */
#define REACH ((1l << 27) - 0x10000)

/* The memory of the stubs of one image. A record stays until the area is
 * unmapped, also when no text of the image may be changed any more: threads can
 * be in the stubs, and the branches to them are still there. */
static struct area {
  uint64_t start, end;     /* 0, 0: not in use */
  uint64_t next;           /* where the next stub goes */
  uint64_t text, text_end; /* all the text that ever had stubs here */
} areas[1024];

/* text that may be changed: whole pages, readable and executable */
static struct range {
  uint64_t start, end; /* 0, 0: not in use */
  struct area *area;
} ranges[4096];

/* no record from here on was ever in use */
static unsigned used_areas, used_ranges;
static int locked;
static int disabled; /* the kernel refuses to change the protection */
static struct patch_counters own_counters;
struct patch_counters *patch_counters = &own_counters;

static long syscall6(long number, uint64_t a, uint64_t b, uint64_t c,
                     uint64_t d, uint64_t e, uint64_t f) {
  register uint64_t x8 __asm__("x8") = (uint64_t)number;
  register uint64_t x0 __asm__("x0") = a;
  register uint64_t x1 __asm__("x1") = b;
  register uint64_t x2 __asm__("x2") = c;
  register uint64_t x3 __asm__("x3") = d;
  register uint64_t x4 __asm__("x4") = e;
  register uint64_t x5 __asm__("x5") = f;

  __asm__ volatile("svc #0"
                   : "+r"(x0)
                   : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                   : "memory");
  return (long)x0;
}

static long protect(uint64_t start, uint64_t end, int protection) {
  return syscall6(226 /* mprotect */, start, end - start, (uint64_t)protection,
                  0, 0, 0);
}

void patch_lock(void) {
  while (__atomic_exchange_n(&locked, 1, __ATOMIC_ACQUIRE))
    syscall6(124 /* sched_yield */, 0, 0, 0, 0, 0, 0);
}

void patch_unlock(void) { __atomic_store_n(&locked, 0, __ATOMIC_RELEASE); }

void patch_unlock_child(void) { locked = 0; }

static struct area *area_of(uint64_t address) {
  for (unsigned i = 0; i < used_areas; i++)
    if (address >= areas[i].start && address < areas[i].end)
      return &areas[i];
  return 0;
}

static struct range *free_range(void) {
  for (unsigned i = 0; i < used_ranges; i++)
    if (!ranges[i].end)
      return &ranges[i];
  return used_ranges < sizeof ranges / sizeof ranges[0] ? &ranges[used_ranges++]
                                                        : 0;
}

void patch_add_text(uint64_t text, uint64_t size, uint64_t area,
                    uint64_t area_size) {
  struct area *a = area_of(area);

  if (!a) {
    for (unsigned i = 0; i < used_areas && !a; i++)
      if (!areas[i].end)
        a = &areas[i];
    if (!a && used_areas == sizeof areas / sizeof areas[0])
      return;

    /* MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE. Before
     * Linux 4.17 the last one is a hint. */
    long at =
        syscall6(222 /* mmap */, area, area_size, PROT_RWX, 0x104022, ~0ull, 0);

    if (at < 0 && at > -4096)
      return;
    if ((uint64_t)at != area) {
      syscall6(215 /* munmap */, (uint64_t)at, area_size, 0, 0, 0, 0);
      return;
    }

    if (!a)
      a = &areas[used_areas++];
    *a = (struct area){area, area + area_size, area, text, text + size};
  }

  struct range *r = free_range();

  if (!r)
    return;
  a->text = text < a->text ? text : a->text;
  a->text_end = text + size > a->text_end ? text + size : a->text_end;
  *r = (struct range){text, text + size, a};
}

void patch_forget(uint64_t start, uint64_t size, int remapped) {
  const uint64_t end = start + size;

  for (unsigned i = 0; i < used_areas && remapped; i++) {
    struct area *a = &areas[i];

    if (start >= a->end || end <= a->start)
      continue;
    for (unsigned k = 0; k < used_ranges; k++)
      if (ranges[k].area == a)
        ranges[k] = (struct range){0, 0, 0};
    *a = (struct area){0, 0, 0, 0, 0};
  }

  for (unsigned i = 0; i < used_ranges; i++) {
    struct range *r = &ranges[i], rest = *r;

    if (start >= r->end || end <= r->start)
      continue;
    if (start > r->start) {
      r->end = start;
      if (end < rest.end) {
        struct range *other = free_range();

        rest.start = end;
        if (other) /* without a record, the instructions there are emulated */
          *other = rest;
      }
    } else if (end < r->end) {
      r->start = end;
    } else {
      *r = (struct range){0, 0, 0};
    }
  }
}

/* The code of a stub. */

/* the instructions of a stub that is being built */
struct code {
  uint32_t *words;
  unsigned count;
};

static unsigned emit(struct code *c, uint32_t word) {
  c->words[c->count] = word;
  return c->count++;
}

static uint32_t registers(unsigned rm, unsigned rn, unsigned rd) {
  return rm << 16 | rn << 5 | rd;
}

static uint32_t branch(uint64_t from, uint64_t to) {
  return 0x14000000 | ((uint32_t)((int64_t)(to - from) >> 2) & 0x3ffffff);
}

static uint64_t branch_target(uint32_t insn, uint64_t pc) {
  return pc + (uint64_t)((int64_t)((uint64_t)insn << 38) >> 36);
}

enum {
  DMB_ISH = 0xd5033bbf,
  FRAME = 160 /* 128 bytes below sp belong to the program */
};

/* x9 to x17, without those of the instruction. */
static void choose_scratch(uint32_t insn, uint8_t scratch[4]) {
  unsigned r = 9;

  for (int i = 0; i < 4; r++)
    if (r != RD(insn) && r != RN(insn) && r != RM(insn))
      scratch[i++] = (uint8_t)r;
}

/* Until the commit no register of the program changes besides the scratch
 * registers and sp, so that patch_leave() can restart the instruction. There is
 * one store and one commit. The order of ldaxr, stlxr and dmb ish is at least
 * that of every variant of the instruction. Register 31 is the zero register in
 * all forms here that take an operand of the program.
 *
 *         stp   a, b, [sp, #-160]!
 *         stp   c, d, [sp, #16]
 *         add   d, sp, #160          if the base is sp
 *     1:  ldaxr a, [base]
 *         ...                        b: the new value
 *         stlxr c, b, [base]
 * commit: cbnz  c, 1b
 *         dmb   ish
 *         mov   result, a            unless it is xzr
 *         ldp   c, d, [sp, #16]
 *         ldp   a, b, [sp], #160
 *         b     site + 4 */
static void build_lse(uint32_t insn, struct patch_stub *s, struct code *c) {
  const int is_cas = a64_decode(insn) == A64_CAS;
  const unsigned size = insn >> 30, op = insn >> 12 & 15, operand = RM(insn);
  const uint32_t sf = size == 3 ? 1u << 31 : 0, small = size < 2;
  /* of uxtb and sxtb: makes them uxth and sxth */
  const uint32_t half = size == 1 ? 0x2000 : 0;
  uint32_t base = RN(insn), new_value;

  choose_scratch(insn, s->scratch);
  const uint32_t a = s->scratch[0], b = s->scratch[1], w = s->scratch[2],
                 d = s->scratch[3];
  const unsigned result = is_cas ? RM(insn) : RD(insn);

  emit(c, 0xa9800000 | (-FRAME / 8 & 127) << 15 | b << 10 | 31 << 5 | a);
  emit(c, 0xa9000000 | 2 << 15 | d << 10 | 31 << 5 | w);
  if (base == 31) {
    emit(c, 0x91000000 | FRAME << 10 | 31 << 5 | d);
    base = d;
  }

  /* ldaxr */
  const unsigned retry = emit(c, size << 30 | 0x085ffc00 | base << 5 | a);

  new_value = b;
  /* a value that differs is stored again, as the emulation does */
  if (is_cas) {
    emit(c, sf | 0x2a0003e0 | registers(RD(insn), 0, b)); /* mov b, new */
    /* eor w, a, expected */
    emit(c, sf | 0x4a000000 | registers(operand, a, w));
    if (small)
      emit(c, 0x53001c00 | half | registers(0, w, w)); /* uxtb w, w */
    emit(c, sf | 0x34000000 | 2 << 5 | w);             /* cbz w, stlxr */
    emit(c, sf | 0x2a0003e0 | registers(a, 0, b));     /* mov b, a */
  } else if (op == 8) {                                /* swp */
    new_value = operand;
  } else if (op < 4) { /* ldadd, ldclr, ldeor, ldset: add, bic, eor, orr */
    static const uint32_t operations[] = {0x0b000000, 0x0a200000, 0x4a000000,
                                          0x2a000000};

    emit(c, sf | operations[op] | registers(operand, a, b));
  } else {
    /* ldsmax, ldsmin, ldumax, ldumin */
    static const uint32_t conditions[] = {12, 11, 8, 3}; /* gt, lt, hi, lo */
    const int is_signed = op < 6;

    emit(c, 0xd53b4200 | w); /* mrs w, nzcv */
    if (small && is_signed)
      emit(c, 0x13001c00 | half | registers(0, a, a)); /* sxtb a, a */
    /* cmp a, operand, uxtb or sxtb */
    if (small)
      s->flags_from = (uint8_t)emit(c, 0x6b20001f | (is_signed ? 0x8000 : 0) |
                                           half | registers(operand, a, 0));
    else
      s->flags_from =
          (uint8_t)emit(c, sf | 0x6b00001f | registers(operand, a, 0));
    s->flags_from++;
    /* csel b, a, operand */
    emit(c,
         sf | 0x1a800000 | conditions[op - 4] << 12 | registers(operand, a, b));
    /* msr nzcv, w */
    s->flags_to = (uint8_t)emit(c, 0xd51b4200 | w);
  }

  emit(c, size << 30 | 0x0800fc00 | registers(w, base, new_value)); /* stlxr */
  s->commit =
      (uint8_t)emit(c, 0x35000000 | ((retry - c->count) & 0x7ffff) << 5 | w);
  emit(c, DMB_ISH);
  if (result != 31)
    emit(c, small ? 0x53001c00 | half | registers(0, a, result)
                  : sf | 0x2a0003e0 | registers(a, 0, result));
  emit(c, 0xa9400000 | 2 << 15 | d << 10 | 31 << 5 | w);
  emit(c, 0xa8c00000 | FRAME / 8 << 15 | b << 10 | 31 << 5 | a);
}

/* ldapur and stlur: ldur and stur, which have the same fields, with barriers.
 * No other register and no stack. */
static void build_rcpc2(uint32_t insn, struct patch_stub *s, struct code *c) {
  if (!(insn >> 22 & 3))
    emit(c, DMB_ISH);
  s->commit = (uint8_t)(emit(c, (insn & 0xc0ffffff) | 0x38000000) + 1);
  emit(c, DMB_ISH);
}

static void clean_cache(uint64_t start, uint64_t end) {
  /* Any line has at least 16 bytes. */
  for (uint64_t p = start & ~15ull; p < end; p += 16)
    __asm__ volatile("dc cvau, %0" : : "r"(p));
  __asm__ volatile("dsb ish");
  for (uint64_t p = start & ~15ull; p < end; p += 16)
    __asm__ volatile("ic ivau, %0" : : "r"(p));
  __asm__ volatile("dsb ish\n\tisb");
}

/* Returns the address of the code, or 0. */
static uint64_t build_stub(uint32_t insn, uint64_t site, struct area *a) {
  const uint64_t at = a->next;
  const int64_t distance = (int64_t)(at - site);
  struct patch_stub *s = (struct patch_stub *)at;
  struct code c = {s->code, 0};

  if (a->end - at < sizeof *s || distance > REACH || distance < -REACH)
    return 0;

  a->next += sizeof *s;
  s->insn = insn;
  s->next = branch(at + 4, site + 4);
  if (a64_decode(insn) == A64_LDAPUR)
    build_rcpc2(insn, s, &c);
  else
    build_lse(insn, s, &c);
  s->branch = (uint8_t)c.count;
  emit(&c, branch((uint64_t)&s->code[c.count], site + 4));
  clean_cache(at, at + sizeof *s);
  return (uint64_t)s->code;
}

int patch_has_stub(uint32_t insn) {
  const enum a64_kind kind = a64_decode(insn);

  return kind == A64_ATOMIC || kind == A64_CAS || kind == A64_LDAPUR;
}

uint32_t patch_direct(uint32_t insn) {
  const uint32_t rn = insn & 31 << 5, rt = insn & 31, size = insn & 3u << 30;

  switch (a64_decode(insn)) {
  case A64_LDAPR: /* ldar. Bits 20 to 16 may have any value in ldapr. */
    return size | 0x08dffc00 | rn | rt;
  case A64_LOR: /* ldar, stlr */
    return insn | 0x8000;
  case A64_DPB: /* dc cvac */
  case A64_DPB2:
    return 0xd50b7a20 | rt;
  case A64_PAUTH_BRANCH: {
    const uint32_t opc = insn >> 21 & 7;

    /* br, blr */
    return opc == 2 ? 0xd65f03c0 /* ret */ : 0xd61f0000 | (insn & 1 << 21) | rn;
  }
  case A64_PAUTH_LOAD: {
    /* times 8 */
    const int32_t offset =
        (int32_t)((insn >> 22 & 1) << 31 | (insn >> 12 & 511) << 22) >> 22;

    if (insn >> 11 & 1) /* ldr with writeback */
      return offset >= -32 && offset < 32 && rn >> 5 != rt
                 ? 0xf8400c00 | (offset * 8 & 511) << 12 | rn | rt
                 : 0;
    if (offset >= 0) /* ldr */
      return 0xf9400000 | (uint32_t)offset << 10 | rn | rt;
    /* ldur */
    return offset >= -32 ? 0xf8400000 | (offset * 8 & 511) << 12 | rn | rt : 0;
  }
  case A64_PAUTH_DATA:
    return 0xd503201f; /* nop */
  case A64_PACGA:
    return 0xd2800000 | rt; /* mov rd, #0 */
  default:
    return 0;
  }
}

/* The architecture allows another thread to execute an instruction while it
 * changes only if both the old and the new one are in a short list, and an
 * instruction that the CPU lacks is not. The CPUs without these instructions
 * read a word that is stored at once either as the old one, which raises SIGILL
 * (see patch_replaced), or as the new one. The breakpoints of uprobes in Linux
 * rely on the same. The page stays executable for the other threads. */
static int store_word(const struct range *r, uint64_t pc, uint32_t word) {
  uint64_t start = pc & ~(uint64_t)(DARWIN_PAGE - 1), end = start + DARWIN_PAGE;

  start = start < r->start ? r->start : start;
  end = end > r->end ? r->end : end;
  if (protect(start, end, PROT_RWX)) {
    disabled = 1;
    return 0;
  }

  const int stored = access_write4(pc, word) == ACCESS_DONE;

  if (stored)
    clean_cache(pc, pc + 4);
  if (protect(start, end, PROT_RX))
    disabled = 1;
  return stored;
}

int patch_seen(uint64_t pc) {
  /* two instructions with the same byte: the second one is replaced at once */
  static uint8_t seen[16384];

  return __atomic_exchange_n(&seen[(pc >> 2 ^ pc >> 16) % sizeof seen], 1,
                             __ATOMIC_RELAXED);
}

void patch_insn(uint32_t insn, uint64_t pc) {
  uint32_t word = patch_direct(insn);
  uint64_t now;

  if (disabled || (!word && !patch_has_stub(insn)))
    return;

  patch_lock();
  for (unsigned i = 0; i < used_ranges && !disabled; i++) {
    const struct range *r = &ranges[i];

    if (pc < r->start || pc >= r->end)
      continue;
    /* Another thread may have replaced it, or the text is that of another image
     * now. */
    if (access_load4(pc, &now) != ACCESS_DONE || (uint32_t)now != insn)
      break;

    if (!word) {
      const uint64_t stub = build_stub(insn, pc, r->area);

      word = stub ? branch(pc, stub) : 0;
    }
    if (!word)
      patch_count(&patch_counters->events[PATCH_NO_STUB]);
    else if (store_word(r, pc, word))
      patch_count(&patch_counters->patched[a64_decode(insn)]);
    break;
  }
  patch_unlock();
}

/* Whether a stub begins at ADDRESS. The caller holds the lock. */
static struct patch_stub *stub_at(uint64_t address) {
  const struct area *a = area_of(address);

  if (!a || address >= a->next ||
      (address - a->start) % sizeof(struct patch_stub))
    return 0;
  return (struct patch_stub *)address;
}

/* The address of the instruction that S stands for. */
static uint64_t site_of(const struct patch_stub *s) {
  return branch_target(s->next, (uint64_t)&s->next) - 4;
}

/* The words that patch_direct() returns, which every CPU has. */
static int is_direct(uint32_t word) {
  /* ldar, stlr */
  return (word & 0x3ffffc00) == 0x08dffc00 ||
         (word & 0x3ffffc00) == 0x089ffc00 ||
         /* dc cvac */
         (word & 0xffffffe0) == 0xd50b7a20 ||
         /* br, blr, ret */
         (word & 0xffdffc1f) == 0xd61f0000 || word == 0xd65f03c0 ||
         /* ldr, ldur */
         (word & 0xffe00c00) == 0xf8400c00 ||
         (word & 0xffe00c00) == 0xf8400000 ||
         (word & 0xffc00000) == 0xf9400000 || word == 0xd503201f ||
         (word & 0xffffffe0) == 0xd2800000;
}

int patch_replaced(uint32_t insn, uint64_t pc) {
  int ours = 0;

  /* The thread that has replaced the word cleans the caches before it gives the
   * lock back. After that no CPU has the old word, so this cannot repeat, and a
   * word that cannot raise SIGILL hides no undefined instruction. */
  patch_lock();
  if ((insn & 0xfc000000) == 0x14000000) {
    const struct patch_stub *s = stub_at(
        branch_target(insn, pc) - __builtin_offsetof(struct patch_stub, code));

    ours = s && site_of(s) == pc;
  } else if (is_direct(insn)) {
    for (unsigned i = 0; i < used_areas && !ours; i++)
      ours = pc >= areas[i].text && pc < areas[i].text_end;
  }
  if (ours)
    patch_count(&patch_counters->events[PATCH_RETRIED]);
  patch_unlock();
  return ours;
}

int patch_original(uint64_t pc, uint32_t *insn, uint64_t *site) {
  patch_lock();
  const struct patch_stub *s = stub_at(pc);

  if (s) {
    *insn = s->insn;
    *site = site_of(s);
  }
  patch_unlock();
  return s != 0;
}

static uint64_t zero_extend(uint64_t value, unsigned size) {
  const unsigned unused = 64 - (8u << size);

  return value << unused >> unused;
}

/* patch_leave() for the stub of an LSE instruction. INDEX is that of the next
 * instruction in the code. */
static enum patch_left leave_lse(const struct patch_stub *s, unsigned index,
                                 uint64_t *x, uint64_t *pstate, int fault) {
  const uint8_t *r = s->scratch;
  const int done =
      index > s->commit || (index == s->commit && !(uint32_t)x[r[2]]);

  /* the frame is gone, and all registers are those of the program */
  if (index == s->branch)
    return PATCH_BEHIND;
  if (index == 0)
    return PATCH_BEFORE;

  if (done) {
    const unsigned result =
        a64_decode(s->insn) == A64_CAS ? RM(s->insn) : RD(s->insn);

    if (result != 31)
      x[result] = zero_extend(x[r[0]], s->insn >> 30);
  } else if (s->flags_from && index >= s->flags_from && index <= s->flags_to) {
    *pstate = (*pstate & ~0xf0000000ull) | (x[r[2]] & 0xf0000000ull);
  }

  /* The second stp has not changed a register yet. A fault behind the commit is
   * that of a ldp: another thread has unmapped the stack, so the scratch
   * registers are lost, and the caller reports the fault. In every other case
   * that happens between the interruption and these loads: then they fail in
   * the same way. In the handler of a fault the signal is blocked, and such a
   * failure ends the program. */
  if (index > 1 && !(fault && done))
    for (unsigned i = 0; i < 4; i++) {
      uint64_t value;

      if (access_read8(x[31] + i * 8, &value) == ACCESS_DONE)
        x[r[i]] = value;
    }
  x[31] += FRAME;
  return done ? PATCH_BEHIND : PATCH_BEFORE;
}

enum patch_left patch_leave(uint64_t *x, uint64_t *pc, uint64_t *pstate,
                            int fault) {
  enum patch_left left = PATCH_OUTSIDE;

  patch_lock();
  const struct area *a = area_of(*pc);

  if (a && *pc < a->next) {
    const uint64_t offset = (*pc - a->start) % sizeof(struct patch_stub);
    const struct patch_stub *s = (const struct patch_stub *)(*pc - offset);
    const uint64_t code = __builtin_offsetof(struct patch_stub, code);

    /* offset 4: a CPU that has the instruction has executed it */
    if (offset < code)
      left = offset ? PATCH_BEHIND : PATCH_BEFORE;
    else if (a64_decode(s->insn) == A64_LDAPUR)
      left = (offset - code) / 4 >= s->commit ? PATCH_BEHIND : PATCH_BEFORE;
    else
      left = leave_lse(s, (unsigned)(offset - code) / 4, x, pstate, fault);

    /* The barrier of the stub that may have been skipped. */
    if (left == PATCH_BEHIND)
      __asm__ volatile("dmb ish" ::: "memory");
    *pc = left == PATCH_BEHIND ? site_of(s) + 4
          : fault              ? (uint64_t)s
                               : site_of(s);
    patch_count(
        &patch_counters->events[fault                  ? PATCH_FAULTED
                                : left == PATCH_BEHIND ? PATCH_FINISHED
                                                       : PATCH_REWOUND]);
  }
  patch_unlock();
  return left;
}
