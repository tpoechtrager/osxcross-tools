// Whether a program runs natively or under Unicorn.
#pragma once
#include "driver/options.h"

#include <string>

// Sets O.native or O.dynarmic for O.program, and O.cpu if --cpu did not. Says
// why a program runs under Unicorn or dynarmic that nobody asked for with
// --unicorn or --dynarmic. OPTION: the first option that needs Unicorn (--gdb,
// ...), or null.
void selectMode(Options &o, const char *option);

#if HAVE_DYNARMIC
// The message about a program that was given to dynarmic, styled: LEAD
// ("running in", ...), the backend and what to try if it does not work.
std::string dynarmicHint(const Options &o, const char *lead);
#endif
