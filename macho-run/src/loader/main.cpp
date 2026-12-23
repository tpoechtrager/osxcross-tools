#include "support/fds.h"
#include "support/path.h"
#include "syscalls/host-terminal.h"
#include <csignal>
#include <cstdlib>
#include "core/machine.h"

int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN); // a write to a closed pipe is an error of the call
  initFds();

  Options o = parseOptions(argc, argv);
  hostTerminal::start(o.guestChild, o.terminalFd, o.native);
  g_stack_size = (uint64_t)o.stackMb * 0x100000;

  std::string self = selfExePath();

  // The loader is build/loader/macho-run in the macho-run directory.
  g_emu_dir = !self.empty() ? dirnameOf(dirnameOf(dirnameOf(self))) : std::string(".");
  g_rt_dir = g_emu_dir + "/build/macho-runtime";

  // Not deleted: with real threads other threads of the loader may still use it when this one ends the run.
  Machine* machine = new Machine(o);

  machine->exitWith([machine] { return machine->run(); });
}
