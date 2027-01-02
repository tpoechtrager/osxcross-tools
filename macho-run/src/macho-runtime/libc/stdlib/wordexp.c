/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* wordexp: the /bin/sh of the host expands the words (variables, ~, command substitution, field splitting, quotes),
   as Darwin's wordexp also runs /bin/sh. The checks before it follow POSIX and match macOS 26: an unquoted
   | & ; < > ( ) { } or newline gives WRDE_BADCHAR, a command substitution with WRDE_NOCMD gives WRDE_CMDSUB. A
   failing shell gives WRDE_BADVAL with WRDE_UNDEF (an unset variable), else WRDE_SYNTAX. Each word and the vector
   are allocated with malloc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wordexp.h>

/* Index after the end of the $( ) or ${ } that starts at s[i] ('(' or '{' at s[i]); strlen(s) if it is open. */
static size_t skip_group(const char* s, size_t i) {
  char open = s[i], close = open == '(' ? ')' : '}';
  int depth = 0;

  for (; s[i]; i++)
    if (s[i] == '\\' && s[i + 1])
      i++;
    else if (s[i] == open)
      depth++;
    else if (s[i] == close && !--depth)
      return i + 1;
  return i;
}

static int check(const char* s, int flags) {
  int dq = 0;

  for (size_t i = 0; s[i];) {
    char c = s[i];

    if (c == '\\') {
      i += s[i + 1] ? 2 : 1;
    } else if (c == '\'' && !dq) {
      const char* e = strchr(s + i + 1, '\'');

      i = e ? (size_t)(e - s) + 1 : strlen(s);
    } else if (c == '"') {
      dq = !dq;
      i++;
    } else if (c == '`' || (c == '$' && s[i + 1] == '(')) {
      if (flags & WRDE_NOCMD)
        return WRDE_CMDSUB;
      if (c == '`') {
        const char* e = strchr(s + i + 1, '`');

        i = e ? (size_t)(e - s) + 1 : strlen(s);
      } else
        i = skip_group(s, i + 1);
    } else if (c == '$' && s[i + 1] == '{') {
      i = skip_group(s, i + 1);
    } else if (!dq && strchr("|&;<>(){}\n", c)) {
      return WRDE_BADCHAR;
    } else
      i++;
  }
  return 0;
}

void wordfree(wordexp_t* w) {
  if (!w || !w->we_wordv)
    return;
  for (size_t i = 0; i < w->we_wordc; i++)
    free(w->we_wordv[w->we_offs + i]);
  free(w->we_wordv);
  w->we_wordv = NULL;
  w->we_wordc = 0;
}

int wordexp(const char* words, wordexp_t* w, int flags) {
  size_t n = 0, cap = 4096, len = 0, count = 0, offs, i;
  char *cmd, *out, *p;
  FILE* f;
  int r, status;

  if ((r = check(words, flags)))
    return r;
  if (flags & WRDE_REUSE)
    wordfree(w);
  if (!(flags & WRDE_APPEND)) {
    w->we_wordc = 0;
    w->we_wordv = NULL;
    if (!(flags & WRDE_DOOFFS))
      w->we_offs = 0;
  }

  /* sh -c '{ [set -u;] eval "set -- "'<words, quoted>' && for a do printf "%s\0" "$a"; done; } [2>/dev/null]' */
  for (i = 0; words[i]; i++)
    len += words[i] == '\'' ? 4 : 1;
  if (!(cmd = malloc(len + 96)))
    return WRDE_NOSPACE;
  strcpy(cmd, (flags & WRDE_UNDEF) ? "{ set -u; eval \"set -- \"'" : "{ eval \"set -- \"'");
  p = cmd + strlen(cmd);
  for (i = 0; words[i]; i++)
    if (words[i] == '\'')
      memcpy(p, "'\\''", 4), p += 4;
    else
      *p++ = words[i];
  strcpy(p, (flags & WRDE_SHOWERR) ? "' && for a do printf '%s\\0' \"$a\"; done; }" : "' && for a do printf '%s\\0' \"$a\"; done; } 2>/dev/null");
  f = popen(cmd, "r");
  free(cmd);
  if (!f || !(out = malloc(cap)))
    return f && pclose(f), WRDE_NOSPACE;
  while ((r = (int)fread(out + n, 1, cap - n, f)) > 0)
    if ((n += (size_t)r) == cap) {
      char* o = realloc(out, cap *= 2);

      if (!o) {
        free(out);
        pclose(f);
        return WRDE_NOSPACE;
      }
      out = o;
    }
  status = pclose(f);
  if (status) {
    free(out);
    return (flags & WRDE_UNDEF) ? WRDE_BADVAL : WRDE_SYNTAX;
  }

  for (i = 0; i < n; i++)
    count += out[i] == 0;
  offs = (flags & WRDE_DOOFFS) ? w->we_offs : 0;
  char** v = realloc(w->we_wordv, (offs + w->we_wordc + count + 1) * sizeof *v);

  if (!v) {
    free(out);
    return WRDE_NOSPACE;
  }
  if (!w->we_wordv)
    for (i = 0; i < offs; i++)
      v[i] = NULL;
  w->we_wordv = v;
  for (p = out; p < out + n; p += strlen(p) + 1) {
    char* word = strdup(p);

    if (!word) {
      v[offs + w->we_wordc] = NULL;
      free(out);
      return WRDE_NOSPACE;
    }
    v[offs + w->we_wordc++] = word;
  }
  v[offs + w->we_wordc] = NULL;
  free(out);
  return 0;
}
