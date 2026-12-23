/* Emulation of the instructions of FP16, FHM and of FCMA in half precision. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

enum emu_result emulate_half(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  (void)kind, (void)insn, (void)s;
  return EMU_UNKNOWN;
}
