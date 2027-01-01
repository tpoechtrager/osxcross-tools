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

    /* a signal that was sent to the helper while it waits */
    if (r == -4 /* EINTR */)
      continue;
    if (r <= 0)
      die(120);
    c += r;
    n -= r;
  }
}

/* REAL_THREADS: map the shared table and find the record of the thread t. */
static void start_real_threads(struct helper_thread *t, const u64 *op,
                               const int **fd) {
  long r;

  r = sc(NR_mmap, (long)shared_table, sizeof shared_table, 3,
         0x11 /* MAP_SHARED | MAP_FIXED */, **fd, 0);
  sc(NR_close, *(*fd)++, 0, 0, 0, 0, 0);
  if (r < 0 && r > -4096)
    die(121);
  real_threads = 1;
  word_mask = (op[1] & 0xff) == 4 ? 0xffffffffull : ~0ull;
  lib_start = op[2];
  lib_size = op[3];
  t->record = (struct record *)shared_table[op[1] >> 8];
  t->record->head.tid = (u32)t->report.tid;
}

/* FORK_LIFE: keep the descriptor for the child that the next FORK starts. */
static void keep_fork_life(const int **fd) {
  if (fork_life >= 0) /* one that no FORK has taken */
    sc(NR_close, fork_life, 0, 0, 0, 0, 0);
  fork_life = *(*fd)++;
}

/* FORK. Returns 1 in the child, where the message of the parent is not to be
 * applied further, 0 in this process. */
static int fork_process(struct helper_thread *t, const int **fd) {
  if (fork_life < 0)
    die(121);
  int life = fork_life;

  fork_life = -1;
  /* with vfork the other threads run on, and the child gets their copy of
   * the text */
  threads_lock();
  patch_lock();
  long r = sc(NR_clone, 17 /* SIGCHLD */, 0, 0, 0, 0, 0);
  if (r == 0) { /* fork_child releases both locks */
    fork_child(t, **fd, life);
    return 1;
  }

  patch_unlock();
  threads_unlock();
  sc(NR_close, *(*fd)++, 0, 0, 0, 0, 0);
  sc(NR_close, life, 0, 0, 0, 0, 0);
  t->report.kind = TRAP_FORKED;
  t->report.fault_signal = (u64)(long long)r;
  send_all(t, &t->report, sizeof t->report);

  return 0;
}

/* CONFIRM: answer that everything up to here is applied. */
static void confirm(struct helper_thread *t) {
  t->report.kind = TRAP_APPLIED;
  send_all(t, &t->report, sizeof t->report);
}

/* SET_GROUP: join the process group, or start a session for group 0. */
static void set_group(const u64 *op) {
  if (op[1])
    sc(NR_setpgid, 0, op[1], 0, 0, 0, 0);
  else
    sc(NR_setsid, 0, 0, 0, 0, 0, 0);
}

#if defined(__aarch64__)
/* PATCH_TEXT, see patch-aarch64.h. */
static void patch_text(const u64 *op) {
  patch_lock();
  patch_add_text(op[1], op[2], op[3] & ~0xfffull, (op[3] & 0xfff) << 16);
  patch_unlock();
}

/* INSN_COUNTS: map the memory for the counts of the replaced instructions. */
static void map_insn_counts(const int **fd) {
  long r;

  r = sc(NR_mmap, 0, sizeof *patch_counters, 3, 1 /* MAP_SHARED */, **fd, 0);
  sc(NR_close, *(*fd)++, 0, 0, 0, 0, 0);
  if (r > 0 || r <= -4096)
    patch_counters = (struct patch_counters *)r;
}
#endif

/* MAP_SHM: shmat with SHM_REMAP; SHM_RDONLY without PROT_WRITE, SHM_EXEC with
 * PROT_EXEC. */
static void map_shm(const u64 *op) {
  long flags = 040000 | (op[3] & 2 ? 0 : 010000) | (op[3] & 4 ? 0100000 : 0);

  patch_lock();
  patch_forget(op[1], op[2], 1);
  long r = sc(NR_shmat, (long)(op[3] >> 8), op[1], flags, 0, 0, 0);
  patch_unlock();
  if (r < 0 && r > -4096)
    die(121);
}

/* FILE_AGAIN: a second mapping of the pages from the one before the address on
 * (an old size of 0). The part from the address on moves there. */
static void map_file_again(const u64 *op) {
  long r = sc(NR_mremap, op[1] - 4096, 0, op[2] + 4096, 1 /* MREMAP_MAYMOVE */,
              0, 0);
  if (r > 0 || r <= -4096) {
    long q = r;

    r = sc(NR_mremap, q + 4096, op[2], op[2], 3 /* and MREMAP_FIXED */, op[1],
           0);
    sc(NR_munmap, q, 4096, 0, 0, 0, 0);
  }
  if (r < 0 && r > -4096)
    die(121);
}

/* CTX_SAVE, CTX_RESTORE and SET_SLICE. */
static void context_operation(struct helper_thread *t, const u64 *op) {
  if (!t->cur_uc || (op[0] != SET_SLICE && op[1] >= CONTEXT_SLOTS))
    die(121);
#if defined(__aarch64__)
  /* a signal handler of the program starts and returns without one */
  if (op[0] == CTX_SAVE || op[0] == CTX_RESTORE)
    t->exclusive.size = 0;
#endif
  if (op[0] == CTX_SAVE) {
    ctx_save(t->cur_uc, op[1]);
  } else if (op[0] == CTX_RESTORE) {
    ctx_restore(t->cur_uc, op[1]);
    new_slice = 1;
  } else {
    slice_us = op[1];
    new_slice = 1;
    if (!slice_us)
      timer_disarm();
  }
}

/* MAP_SHARED_PAGES, MAP_PRIVATE_PAGES, PROTECT and UNMAP. */
static void change_mapping(const u64 *op, const int **fd) {
  long r;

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

#if defined(__arm__) || defined(__i386__)
    /* mmap2: pages */
    r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, **fd,
           (long)(op[3] >> 8));
#else
    r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, **fd,
           (long)(op[3] >> 8) * 4096);
#endif
    sc(NR_close, *(*fd)++, 0, 0, 0, 0, 0);
  } else if (op[0] == PROTECT) {
    r = sc(NR_mprotect, op[1], op[2], op[3], 0, 0, 0);
  } else {
    r = sc(NR_munmap, op[1], op[2], 0, 0, 0, 0);
  }
  patch_unlock();

  if (r < 0 && r > -4096)
    die(121);
}

/* Ends the helper for an operation that it does not know or that lacks its
 * second part, and when the message has more or fewer descriptors than its
 * operations take (nfds). */
static void check_operations(const u64 *op, u64 nops, u64 nfds) {
  u64 take = 0;

  for (u64 i = 0; i < nops; i++, op += 4) {
    switch (op[0]) {
    case MAP_SHARED_PAGES:
    case MAP_PRIVATE_PAGES:
    case FORK_LIFE:
#if defined(__aarch64__)
    case INSN_COUNTS:
#endif
      take++;
      break;
    case FORK:
      if (i + 1 != nops)
        die(121);
      take++;
      break;
    case REAL_THREADS:
      if (op[1] >> 8 >= SHARED_COUNT)
        die(121);
      take++;
      break;
    case SPAWN:
      /* the next operation is SPAWN_ARGS, with the record number last */
      if (i + 1 >= nops || op[4] != SPAWN_ARGS || op[7] >= SHARED_COUNT)
        die(121);
      take++;
      i++;
      op += 4;
      break;
    case PROTECT:
    case UNMAP:
    case CTX_SAVE:
    case CTX_RESTORE:
    case SET_SLICE:
    case SET_NAME:
    case ADDR32:
    case MAP_SHM:
    case SET_GROUP:
    case PTRAUTH_OFF:
#if defined(__aarch64__)
    case PATCH_TEXT:
#endif
    case FILE_AGAIN:
    case CONFIRM:
      break;
    default:
      die(121);
    }
  }

  if (take != nfds)
    die(121);
}

/* The number of descriptors of the message in mh. */
static u64 descriptor_count(const struct msghdr *mh) {
  const struct cmsghdr *c = mh->control;

  /* SOL_SOCKET, SCM_RIGHTS; the length does not count the padding */
  if (mh->controllen < sizeof *c || c->level != 1 || c->type != 1)
    return 0;

  return (c->len - sizeof *c) / sizeof(int);
}

/* Applies the nops operations at op; fd has the descriptors of the message.
 * Returns 0 in the child of a FORK. */
static int apply_operations(struct helper_thread *t, const u64 *op, u64 nops,
                            const int *fd) {
  for (u64 i = 0; i < nops; i++, op += 4) {
    if (op[0] == REAL_THREADS) {
      start_real_threads(t, op, &fd);
    } else if (op[0] == SPAWN) {
      int sock = *fd++;

      t->spawn_failed |= spawn(sock, op[1], op[2], op[5], op[6], op[7]);
      i++;
      op += 4;
    } else if (op[0] == FORK_LIFE) {
      keep_fork_life(&fd);
    } else if (op[0] == FORK) { /* the last operation of its message */
      if (fork_process(t, &fd))
        return 0;
    } else if (op[0] == CONFIRM) {
      confirm(t);
    } else if (op[0] == SET_GROUP) {
      set_group(op);
    } else if (op[0] == SET_NAME) {
      /* PR_SET_NAME: the process takes the name of the program */
      sc(NR_prctl, 15, (long)&op[1], 0, 0, 0, 0);
    } else if (op[0] == ADDR32) {
      addr32_install();
    } else if (op[0] == PTRAUTH_OFF) {
      ptrauth_off();
#if defined(__aarch64__)
    } else if (op[0] == PATCH_TEXT) {
      patch_text(op);
    } else if (op[0] == INSN_COUNTS) {
      map_insn_counts(&fd);
#endif
    } else if (op[0] == MAP_SHM) {
      map_shm(op);
    } else if (op[0] == FILE_AGAIN) {
      map_file_again(op);
    } else if (op[0] == CTX_SAVE || op[0] == CTX_RESTORE ||
               op[0] == SET_SLICE) {
      context_operation(t, op);
    } else {
      change_mapping(op, &fd);
    }
  }

  return 1;
}

/* The next message of the loader into the buffers of mh. Returns its length or
 * a negative errno. A signal that was sent to the helper does not end the
 * wait. */
static long read_message(struct helper_thread *t, struct msghdr *mh) {
  long n = -11; /* EAGAIN */

  /* The loader usually answers within a few microseconds. Waking a sleeping
   * process takes several times that. */
  for (int i = 0; i < spin_tries && n == -11; i++) {
    n = sc(NR_recvmsg, t->sock, (long)mh, 0x40 /* MSG_DONTWAIT */, 0, 0, 0);
    /* the close of the socket may be reported before the last message, see
     * recvBlock in the loader */
    if (!n)
      n = -11;
  }
  while (n == -11 || n == -4 /* EINTR */)
    n = sc(NR_recvmsg, t->sock, (long)mh, 0, 0, 0, 0);

  return n;
}

/* Real threads: operations of different threads are applied in the order of
 * their numbers. Waits until it is the turn of seq. */
static void wait_turn(u64 seq) {
  u32 a;

  while ((a = __atomic_load_n(&applied, __ATOMIC_ACQUIRE)) != (u32)(seq - 1))
    sc(NR_futex, (long)&applied, 128, a, 0, 0, 0);
}

/* The operations of number seq are applied: the next ones may follow. */
static void end_turn(u64 seq) {
  __atomic_store_n(&applied, (u32)seq, __ATOMIC_RELEASE);
  sc(NR_futex, (long)&applied, 129, 0x7fffffff, 0, 0, 0);
}

/* The registers of the program from a message of the loader, for the return to
 * it. */
static void take_registers(struct helper_thread *t, const char *message) {
  const reg_t *src = (const reg_t *)(message + 24);

  for (int i = 0; i < REGS; i++)
    t->report.regs[i] = src[i];
  if (t->spawn_failed)
    t->report.regs[S_RET] = 35; /* EAGAIN of Darwin */
  t->spawn_failed = 0;
}

/* One message of the loader: map, protect and unmap what it says; with run set,
 * take its registers. */
int receive_message(struct helper_thread *t) {
  char *message = t->message;
  char *control = t->control;
  struct iovec iov = {message, sizeof t->message};
  struct msghdr mh = {0, 0, &iov, 1, control, sizeof t->control, 0};
  long n = read_message(t, &mh);

  if (n < (long)(24 + sizeof t->report.regs))
    die(120);
  u64 nops = ((u64 *)message)[0], run = ((u64 *)message)[1],
      seq = ((u64 *)message)[2];

  /* MSG_TRUNC: longer than the buffer */
  if (nops > MAX_OPS || mh.flags & 0x20 ||
      n != (long)(24 + sizeof t->report.regs + nops * 32))
    die(120);
  /* no descriptor left for one of the message */
  if (mh.flags & 8 /* MSG_CTRUNC */)
    die(117);
  const u64 *op = (const u64 *)(message + 24 + sizeof t->report.regs);
  /* behind the header, which is a multiple of the size of a word */
  const int *fd = (const int *)(control + sizeof(struct cmsghdr));

  check_operations(op, nops, descriptor_count(&mh));
  if (seq)
    wait_turn(seq);
  if (!apply_operations(t, op, nops, fd))
    return 0;
  if (seq)
    end_turn(seq);
  if (run)
    take_registers(t, message);
  return run != 0;
}
