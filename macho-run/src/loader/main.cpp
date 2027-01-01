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

// The entry of macho-run: sets up the descriptors of the loader, parses the
// options and runs the program in a Machine.

#include "support/directories.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "support/terminal-settings.h"
#include <csignal>
#include <cstdlib>
#if defined(MACHO_RUN_STATIC) && defined(__GLIBC__)
#include <nss.h>
#endif
#include "core/machine.h"
#include "driver/options.h"

int main(int argc, char **argv) {
#if defined(MACHO_RUN_STATIC) && defined(__GLIBC__)
  // A static glibc loads the modules of /etc/nsswitch.conf from the system,
  // which need not fit it: getaddrinfo crashed with the resolve module of
  // systemd. Names that only such modules know (mDNS) are not found.
  __nss_configure_lookup("hosts", "files dns");
  __nss_configure_lookup("services", "files");
#endif
  // a write to a closed pipe is an error of the call
  const bool ignoresSigpipe = signal(SIGPIPE, SIG_IGN) == SIG_IGN;
  initFds();

  Options o = parseOptions(argc, argv);
  o.ignoresSigpipe = ignoresSigpipe;
  terminal::start(o.guestChild, o.terminalFd, o.native);
  stackSize = (uint64_t)o.stackMb * 0x100000;

  std::string self = selfExePath();

  // The loader is build/loader/macho-run in the macho-run directory.
  machoRunDir =
      !self.empty() ? dirnameOf(dirnameOf(dirnameOf(self))) : std::string(".");
  runtimeDir = machoRunDir + "/build/macho-runtime";

  // Not deleted: with real threads other threads of the loader may still use it
  // when this one ends the run.
  Machine *machine = new Machine(o);

  machine->exitWith([machine] { return machine->run(); });
}
