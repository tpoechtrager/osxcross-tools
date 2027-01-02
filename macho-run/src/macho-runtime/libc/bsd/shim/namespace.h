/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* FreeBSD libc hides its own symbols with this; nothing to do here. */

/* The names that FreeBSD's libc calls its own system calls by. */
#define _open open
#define _read read
#define _close close
