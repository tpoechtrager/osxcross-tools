// Whether a program runs natively or under Unicorn.
#pragma once
#include "driver/options.h"

// Sets O.native for O.program, and O.cpu if --cpu did not. Says why a program runs under Unicorn that nobody asked
// for with --unicorn. OPTION: the first option that needs Unicorn (--gdb, ...), or null.
void selectMode(Options& o, const char* option);
