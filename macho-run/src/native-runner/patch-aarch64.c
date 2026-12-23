/* See patch-aarch64.h. */
#include "patch-aarch64.h"

#define PROT_RX 5
#define PROT_RWX 7
#define DARWIN_PAGE 0x4000 /* no host page of a system that runs these programs is larger */
#define REACH ((1l << 27) - 0x10000) /* of a branch, with room for the size of a stub */

/* The memory of the stubs of one image. A record stays until the area is unmapped, also when no text of the image may
 * be changed any more: threads can be in the stubs, and the branches to them are still there. */
static struct area {
  uint64_t start, end;     /* 0, 0: not in use */
  uint64_t next;           /* where the next stub goes */
  uint64_t text, text_end; /* all the text that ever had stubs here */
} areas[1024];

static struct range { /* text that may be changed: whole pages, readable and executable */
  uint64_t start, end; /* 0, 0: not in use */
  struct area* area;
} ranges[4096];

static unsigned used_areas, used_ranges; /* no record from here on was ever in use */
static int locked;
static int disabled; /* the kernel refuses to change the protection */
static struct patch_counters own_counters;
struct patch_counters* patch_counters = &own_counters;

static long syscall6(long number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  register uint64_t x8 __asm__("x8") = (uint64_t)number;
  register uint64_t x0 __asm__("x0") = a;
  register uint64_t x1 __asm__("x1") = b;
  register uint64_t x2 __asm__("x2") = c;
  register uint64_t x3 __asm__("x3") = d;
  register uint64_t x4 __asm__("x4") = e;
  register uint64_t x5 __asm__("x5") = f;

  __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
  return (long)x0;
}

static long protect(uint64_t start, uint64_t end, int protection) {
  return syscall6(226 /* mprotect */, start, end - start, (uint64_t)protection, 0, 0, 0);
}

void patch_lock(void) {
  while (__atomic_exchange_n(&locked, 1, __ATOMIC_ACQUIRE))
    syscall6(124 /* sched_yield */, 0, 0, 0, 0, 0, 0);
}

void patch_unlock(void) {
  __atomic_store_n(&locked, 0, __ATOMIC_RELEASE);
}

void patch_unlock_child(void) {
  locked = 0;
}

static struct area* area_of(uint64_t address) {
  for (unsigned i = 0; i < used_areas; i++)
    if (address >= areas[i].start && address < areas[i].end)
      return &areas[i];
  return 0;
}

static struct range* free_range(void) {
  for (unsigned i = 0; i < used_ranges; i++)
    if (!ranges[i].end)
      return &ranges[i];
  return used_ranges < sizeof ranges / sizeof ranges[0] ? &ranges[used_ranges++] : 0;
}

void patch_add_text(uint64_t text, uint64_t size, uint64_t area, uint64_t area_size) {
  struct area* a = area_of(area);

  if (!a) {
    for (unsigned i = 0; i < used_areas && !a; i++)
      if (!areas[i].end)
        a = &areas[i];
    if (!a && used_areas == sizeof areas / sizeof areas[0])
      return;

    /* MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE. Before Linux 4.17 the last one is a hint. */
    long at = syscall6(222 /* mmap */, area, area_size, PROT_RWX, 0x104022, ~0ull, 0);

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

  struct range* r = free_range();

  if (!r)
    return;
  a->text = text < a->text ? text : a->text;
  a->text_end = text + size > a->text_end ? text + size : a->text_end;
  *r = (struct range){text, text + size, a};
}

void patch_forget(uint64_t start, uint64_t size, int remapped) {
  const uint64_t end = start + size;

  for (unsigned i = 0; i < used_areas && remapped; i++) {
    struct area* a = &areas[i];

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
        struct range* other = free_range();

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

struct code {
  uint32_t* words;
  unsigned count;
};

static unsigned emit(struct code* c, uint32_t word) {
  c->words[c->count] = word;
  return c->count++;
}

static uint32_t branch(uint64_t from, uint64_t to) {
  return 0x14000000 | ((uint32_t)((int64_t)(to - from) >> 2) & 0x3ffffff);
}

static uint64_t branch_target(uint32_t insn, uint64_t pc) {
  return pc + (uint64_t)((int64_t)((uint64_t)insn << 38) >> 36);
}

enum { DMB_ISH = 0xd5033bbf };

/* ldapur and stlur: ldur and stur, which have the same fields, with barriers. No other register and no stack. */
static void build_rcpc2(uint32_t insn, struct patch_stub* s, struct code* c) {
  if (!(insn >> 22 & 3))
    emit(c, DMB_ISH);
  s->commit = emit(c, (insn & 0xc0ffffff) | 0x38000000) + 1;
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
static uint64_t build_stub(uint32_t insn, uint64_t site, struct area* a) {
  const uint64_t at = a->next;
  const int64_t distance = (int64_t)(at - site);
  struct patch_stub* s = (struct patch_stub*)at;
  struct code c = {s->code, 0};

  if (a->end - at < sizeof *s || distance > REACH || distance < -REACH)
    return 0;

  a->next += sizeof *s;
  s->insn = insn;
  s->next = branch(at + 4, site + 4);
  build_rcpc2(insn, s, &c);
  emit(&c, branch((uint64_t)&s->code[c.count], site + 4));
  clean_cache(at, at + sizeof *s);
  return (uint64_t)s->code;
}

int patch_has_stub(uint32_t insn) {
  return a64_decode(insn) == A64_LDAPUR;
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

      return opc == 2 ? 0xd65f03c0 /* ret */ : 0xd61f0000 | (insn & 1 << 21) | rn; /* br, blr */
    }
    case A64_PAUTH_LOAD: {
      const int32_t offset = (int32_t)((insn >> 22 & 1) << 31 | (insn >> 12 & 511) << 22) >> 22; /* times 8 */

      if (insn >> 11 & 1) /* ldr with writeback */
        return offset >= -32 && offset < 32 && rn >> 5 != rt ? 0xf8400c00 | (offset * 8 & 511) << 12 | rn | rt : 0;
      if (offset >= 0) /* ldr */
        return 0xf9400000 | (uint32_t)offset << 10 | rn | rt;
      return offset >= -32 ? 0xf8400000 | (offset * 8 & 511) << 12 | rn | rt : 0; /* ldur */
    }
    case A64_PAUTH_DATA:
      return 0xd503201f; /* nop */
    case A64_PACGA:
      return 0xd2800000 | rt; /* mov rd, #0 */
    default:
      return 0;
  }
}

/* The architecture allows another thread to execute an instruction while it changes only if both the old and the new
 * one are in a short list, and an instruction that the CPU lacks is not. The CPUs without these instructions read a
 * word that is stored at once either as the old one, which raises SIGILL (see patch_replaced), or as the new one. The
 * breakpoints of uprobes in Linux rely on the same. The page stays executable for the other threads. */
static int store_word(const struct range* r, uint64_t pc, uint32_t word) {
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
  static uint8_t seen[16384]; /* two instructions with the same byte: the second one is replaced at once */

  return __atomic_exchange_n(&seen[(pc >> 2 ^ pc >> 16) % sizeof seen], 1, __ATOMIC_RELAXED);
}

void patch_insn(uint32_t insn, uint64_t pc) {
  uint32_t word = patch_direct(insn);
  uint64_t now;

  if (disabled || (!word && !patch_has_stub(insn)))
    return;

  patch_lock();
  for (unsigned i = 0; i < used_ranges && !disabled; i++) {
    const struct range* r = &ranges[i];

    if (pc < r->start || pc >= r->end)
      continue;
    /* Another thread may have replaced it, or the text is that of another image now. */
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
static struct patch_stub* stub_at(uint64_t address) {
  const struct area* a = area_of(address);

  if (!a || address >= a->next || (address - a->start) % sizeof(struct patch_stub))
    return 0;
  return (struct patch_stub*)address;
}

static uint64_t site_of(const struct patch_stub* s) {
  return branch_target(s->next, (uint64_t)&s->next) - 4;
}

/* The words that patch_direct() returns, which every CPU has. */
static int is_direct(uint32_t word) {
  return (word & 0x3ffffc00) == 0x08dffc00 || (word & 0x3ffffc00) == 0x089ffc00 || /* ldar, stlr */
         (word & 0xffffffe0) == 0xd50b7a20 ||                                      /* dc cvac */
         (word & 0xffdffc1f) == 0xd61f0000 || word == 0xd65f03c0 ||                /* br, blr, ret */
         (word & 0xffe00c00) == 0xf8400c00 || (word & 0xffe00c00) == 0xf8400000 || /* ldr, ldur */
         (word & 0xffc00000) == 0xf9400000 || word == 0xd503201f || (word & 0xffffffe0) == 0xd2800000;
}

int patch_replaced(uint32_t insn, uint64_t pc) {
  int ours = 0;

  /* The thread that has replaced the word cleans the caches before it gives the lock back. After that no CPU has the
   * old word, so this cannot repeat, and a word that cannot raise SIGILL hides no undefined instruction. */
  patch_lock();
  if ((insn & 0xfc000000) == 0x14000000) {
    const struct patch_stub* s = stub_at(branch_target(insn, pc) - __builtin_offsetof(struct patch_stub, code));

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

int patch_original(uint64_t pc, uint32_t* insn, uint64_t* site) {
  patch_lock();
  const struct patch_stub* s = stub_at(pc);

  if (s) {
    *insn = s->insn;
    *site = site_of(s);
  }
  patch_unlock();
  return s != 0;
}

enum patch_left patch_leave(uint64_t* x, uint64_t* pc, uint64_t* pstate, int fault) {
  enum patch_left left = PATCH_OUTSIDE;

  (void)x, (void)pstate; /* the stubs change no other registers */
  patch_lock();
  const struct area* a = area_of(*pc);

  if (a && *pc < a->next) {
    const uint64_t offset = (*pc - a->start) % sizeof(struct patch_stub);
    const struct patch_stub* s = (const struct patch_stub*)(*pc - offset);
    const uint64_t code = __builtin_offsetof(struct patch_stub, code);

    if (offset < code)
      left = offset ? PATCH_BEHIND : PATCH_BEFORE; /* offset 4: a CPU that has the instruction has executed it */
    else
      left = (offset - code) / 4 >= s->commit ? PATCH_BEHIND : PATCH_BEFORE;

    /* The barrier of the stub that may have been skipped. */
    if (left == PATCH_BEHIND)
      __asm__ volatile("dmb ish" ::: "memory");
    *pc = left == PATCH_BEHIND ? site_of(s) + 4 : fault ? (uint64_t)s : site_of(s);
    patch_count(&patch_counters->events[fault ? PATCH_FAULTED : left == PATCH_BEHIND ? PATCH_FINISHED : PATCH_REWOUND]);
  }
  patch_unlock();
  return left;
}
