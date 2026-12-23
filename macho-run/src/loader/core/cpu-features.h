// What the CPU of the host supports, for the choice of the mode.
#pragma once

// The host has the 32-bit ARM instruction set (AArch32), pointer authentication (FEAT_PAuth).
bool hostHasAarch32();
bool hostHasPauth();
