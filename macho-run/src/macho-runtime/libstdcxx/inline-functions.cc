/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Inline functions that the libstdc++ of iOS exports, in the way GCC compiled it.
#include <iterator>
#include <locale>

template class std::istreambuf_iterator<char>;
template class std::istreambuf_iterator<wchar_t>;

char emitWiden(const std::ctype<char>& c) { return c.widen('a'); }
