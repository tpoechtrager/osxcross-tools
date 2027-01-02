/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The BIND files of bsd/ (inet_*) include port_before.h and port_after.h. Their weak aliases are for the names that
   FreeBSD's <arpa/inet.h> renames them to; Darwin's renames nothing. */
#define __weak_reference(function, alias) _Static_assert(1, "")
