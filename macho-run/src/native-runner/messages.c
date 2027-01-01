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

/* The exchange with the loader: receiving its messages, doing what their
 * operations say, and sending. The format is in protocol.h. */

#include "helper.h"

struct iovec {
  void *base;
  uptr len;
};

struct msghdr {
  void *name;
  u32 namelen;
  struct iovec *iov;
  uptr iovlen;
  void *control;
  uptr controllen;
  int flags;
};

struct cmsghdr {
  uptr len;
  int level;
  int type;
};

/* the lifeline for the next child (FORK_LIFE) */
static int fork_life = -1;

/* Writes the n bytes at p to the channel of t; ends the helper if it cannot. */
void send_all(struct helper_thread *t, const void *p, uptr n) {
  const char *c = p;

  while (n) {
    long r = sc(NR_write, t->sock, (long)c, n, 0, 0, 0);

    if (r <= 0)
      die(120);
    c += r;
    n -= r;
  }
}

/* One message of the loader: map, protect and unmap what it says; with run set,
 * take its registers. */
int receive_message(struct helper_thread *t) {
  char *message = t->message;
  char *control = t->control;
  struct iovec iov = {message, sizeof t->message};
  struct msghdr mh = {0, 0, &iov, 1, control, sizeof t->control, 0};
  long n = -11; /* EAGAIN */

  /* The loader usually answers within a few microseconds. Waking a sleeping
   * process takes several times that. */
  for (int i = 0; i < spin_tries && n == -11; i++) {
    n = sc(NR_recvmsg, t->sock, (long)&mh, 0x40 /* MSG_DONTWAIT */, 0, 0, 0);
    /* the close of the socket may be reported before the last message, see
     * recvBlock in the loader */
    if (!n)
      n = -11;
  }
  if (n == -11)
    n = sc(NR_recvmsg, t->sock, (long)&mh, 0, 0, 0, 0);

  if (n < (long)(24 + sizeof t->report.regs))
    die(120);
  u64 nops = ((u64 *)message)[0], run = ((u64 *)message)[1],
      seq = ((u64 *)message)[2];

  if (nops > MAX_OPS)
    die(120);
  /* no descriptor left for one of the message */
  if (mh.flags & 8 /* MSG_CTRUNC */)
    die(117);
  const u64 *op = (const u64 *)(message + 24 + sizeof t->report.regs);
  const int *fd = 0;

  if (mh.controllen >= sizeof(struct cmsghdr))
    fd = (const int *)(control + (sizeof(struct cmsghdr) + sizeof(uptr) - 1) /
                                     sizeof(uptr) * sizeof(uptr));
  /* Real threads: operations of different threads are applied in the order of
   * their numbers. */
  if (seq) {
    u32 a;

    while ((a = __atomic_load_n(&applied, __ATOMIC_ACQUIRE)) != (u32)(seq - 1))
      sc(NR_futex, (long)&applied, 128, a, 0, 0, 0);
  }

  for (u64 i = 0; i < nops; i++, op += 4) {
    long r;

    if (op[0] == REAL_THREADS) {
      if (!fd)
        die(121);
      r = sc(NR_mmap, (long)shared_table, sizeof shared_table, 3,
             0x11 /* MAP_SHARED | MAP_FIXED */, *fd, 0);
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      if (r < 0 && r > -4096)
        die(121);
      real_threads = 1;
      word_mask = (op[1] & 0xff) == 4 ? 0xffffffffull : ~0ull;
      lib_start = op[2];
      lib_size = op[3];
      t->record = (struct record *)shared_table[op[1] >> 8];
      t->record->head.tid = (u32)t->report.tid;
      continue;
    }

    if (op[0] == SPAWN) {
      if (!fd || i + 1 >= nops)
        die(121);
      int sock = *fd++;

      t->spawn_failed |= spawn(sock, op[1], op[2], op[5], op[6], op[7]);
      i++;
      op += 4;
      continue;
    }

    if (op[0] == FORK_LIFE) {
      if (!fd)
        die(121);
      fork_life = *fd++;
      continue;
    }

    if (op[0] == FORK) { /* the last operation of its message */
      if (!fd || fork_life < 0)
        die(121);
      int life = fork_life;

      fork_life = -1;
      /* with vfork the other threads run on, and the child gets their copy of
       * the text */
      patch_lock();
      r = sc(NR_clone, 17 /* SIGCHLD */, 0, 0, 0, 0, 0);
      if (r == 0) {
        fork_child(t, *fd, life);
        return 0;
      }

      patch_unlock();
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      sc(NR_close, life, 0, 0, 0, 0, 0);
      t->report.kind = TRAP_FORKED;
      t->report.fault_signal = (u64)(long long)r;
      send_all(t, &t->report, sizeof t->report);
      continue;
    }

    if (op[0] == CONFIRM) {
      t->report.kind = TRAP_APPLIED;
      send_all(t, &t->report, sizeof t->report);
      continue;
    }

    if (op[0] == SET_GROUP) {
      if (op[1])
        sc(NR_setpgid, 0, op[1], 0, 0, 0, 0);
      else
        sc(NR_setsid, 0, 0, 0, 0, 0, 0);
      continue;
    }

    /* PR_SET_NAME: the process takes the name of the program */
    if (op[0] == SET_NAME) {
      sc(NR_prctl, 15, (long)&op[1], 0, 0, 0, 0);
      continue;
    }

    if (op[0] == ADDR32) {
      addr32_install();
      continue;
    }

    if (op[0] == PTRAUTH_OFF) {
      ptrauth_off();
      continue;
    }

#if defined(__aarch64__)
    if (op[0] == PATCH_TEXT) {
      patch_lock();
      patch_add_text(op[1], op[2], op[3] & ~0xfffull, (op[3] & 0xfff) << 16);
      patch_unlock();
      continue;
    }

    if (op[0] == INSN_COUNTS) {
      if (!fd)
        die(121);
      r = sc(NR_mmap, 0, sizeof *patch_counters, 3, 1 /* MAP_SHARED */, *fd, 0);
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      if (r > 0 || r <= -4096)
        patch_counters = (struct patch_counters *)r;
      continue;
    }
#endif

    /* shmat with SHM_REMAP; SHM_RDONLY without PROT_WRITE, SHM_EXEC with
     * PROT_EXEC */
    if (op[0] == MAP_SHM) {
      long flags =
          040000 | (op[3] & 2 ? 0 : 010000) | (op[3] & 4 ? 0100000 : 0);

      patch_lock();
      patch_forget(op[1], op[2], 1);
      r = sc(NR_shmat, (long)(op[3] >> 8), op[1], flags, 0, 0, 0);
      patch_unlock();
      if (r < 0 && r > -4096)
        die(121);
      continue;
    }

    /* A second mapping of the pages from the one before the address on (an old
     * size of 0). The part from the address on moves there. */
    if (op[0] == FILE_AGAIN) {
      r = sc(NR_mremap, op[1] - 4096, 0, op[2] + 4096, 1 /* MREMAP_MAYMOVE */,
             0, 0);
      if (r > 0 || r <= -4096) {
        long q = r;

        r = sc(NR_mremap, q + 4096, op[2], op[2], 3 /* and MREMAP_FIXED */,
               op[1], 0);
        sc(NR_munmap, q, 4096, 0, 0, 0, 0);
      }
      if (r < 0 && r > -4096)
        die(121);
      continue;
    }

    if (op[0] >= CTX_SAVE) {
      if (!t->cur_uc || (op[0] < SET_SLICE && op[1] >= CONTEXT_SLOTS))
        die(121);
      if (op[0] == CTX_SAVE) {
        ctx_save(t->cur_uc, op[1]);
      } else if (op[0] == CTX_RESTORE) {
        ctx_restore(t->cur_uc, op[1]);
#if defined(__aarch64__)
        t->exclusive.size = 0;
#endif
        new_slice = 1;
      } else {
        slice_us = op[1];
        new_slice = 1;
        if (!slice_us)
          timer_disarm();
      }
      continue;
    }

    /* The instructions that are replaced must be those of the mapping that
     * patch_add_text() was told about. A page that is only made readable and
     * executable once more stays that. */
    patch_lock();
    if (op[0] != PROTECT || op[3] != 5)
      patch_forget(op[1], op[2], op[0] != PROTECT);

    /* MAP_SHARED or MAP_PRIVATE, with MAP_FIXED; the protection is in the low
     * byte of op[3], the file offset in pages above it */
    if (op[0] == MAP_SHARED_PAGES || op[0] == MAP_PRIVATE_PAGES) {
      long flags = (op[0] == MAP_SHARED_PAGES ? 0x01 : 0x02) | 0x10;

      if (!fd)
        die(121);
#if defined(__arm__) || defined(__i386__)
      /* mmap2: pages */
      r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, *fd,
             (long)(op[3] >> 8));
#else
      r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, *fd,
             (long)(op[3] >> 8) * 4096);
#endif
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
    } else if (op[0] == PROTECT) {
      r = sc(NR_mprotect, op[1], op[2], op[3], 0, 0, 0);
    } else {
      r = sc(NR_munmap, op[1], op[2], 0, 0, 0, 0);
    }
    patch_unlock();

    if (r < 0 && r > -4096)
      die(121);
  }

  if (seq) {
    __atomic_store_n(&applied, (u32)seq, __ATOMIC_RELEASE);
    sc(NR_futex, (long)&applied, 129, 0x7fffffff, 0, 0, 0);
  }

  if (run) {
    const reg_t *src = (const reg_t *)(message + 24);

    for (int i = 0; i < REGS; i++)
      t->report.regs[i] = src[i];
    if (t->spawn_failed)
      t->report.regs[S_RET] = (reg_t)-35; /* EAGAIN of Darwin */
    t->spawn_failed = 0;
  }

  return run != 0;
}
