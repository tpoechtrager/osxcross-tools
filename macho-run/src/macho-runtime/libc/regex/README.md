# Regular expressions of the runtime

`musl/` holds the regular expression files of musl 1.2.6 (`src/regex`), which are the TRE library of Ville
Laurikari as changed by musl (2-clause BSD license in the files, `COPYRIGHT-musl` for musl's changes).
`fnmatch.c` and `glob.c` are not taken, and `regerror.c` is replaced.

`darwin.c` is the runtime's own: the functions of Darwin's `<regex.h>` and `<xlocale/_regex.h>`, with
`regerror`'s texts. `regex-darwin.h` is what it shares with musl's files. `regex_t`, `regoff_t` (64 bit on
every architecture), the flags and the error numbers are those of the SDK.

Changes to musl's files:

- The parser follows macOS 26, not musl and GNU: an empty expression or branch is `REG_EMPTY`; a repetition
  of a repetition or of an anchor is `REG_BADRPT`; in basic expressions `\+`, `\?` and `\|` are ordinary
  characters, and so is every other escaped character (no `\d`, `\n`, `\b` and the like); extended
  expressions have no back references; `[[:<:]]`, `[[:>:]]`, collating symbols and equivalence classes are
  accepted; a bad bound or byte sequence has Darwin's error number.
- It reads up to an end pointer, so a pattern may contain NULs (`REG_PEND`, `regncomp`). `REG_NOSPEC`.
- The matchers read the input through `struct regex_input`: bytes or wide characters, with a length or up to
  the NUL.
- Fixes for multibyte text: back references compared one byte only, and backtracking did not restore the
  length of the current character.
- A back reference to a subexpression that did not match fails; a subexpression dropped by `{0}` reports -1.
- Memory for the backtracking matcher is aligned for the 64-bit `regoff_t` on 32-bit targets.
