/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The environment.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

char* getenv(const char* name) {
  char** e;
  char* r = 0;
  size_t n = strlen(name);

  mrun_lock(&env_lock);
  for (e = environ; e && *e; e++)
    if (!strncmp(*e, name, n) && (*e)[n] == '=') {
      r = *e + n + 1;
      break;
    }

  mrun_unlock(&env_lock);
  /* The environment of a program starts empty (--env), but a program that looks for a tool (Clang for the linker)
     searches PATH: without a PATH of its own it gets the one that execvp uses. */
  if (!r && n == 4 && !strcmp(name, "PATH"))
    return "/usr/local/bin:/usr/bin:/bin";
  return r;
}

/* Only memory that the libc allocated for the environment is written over or freed: the strings of setenv, listed in
   env_owned, and env_array. The strings of putenv, the initial environment on the stack and the arrays and strings
   that the program put there stay as they are. */
static size_t env_owned_index(const char* s) {
  size_t i;

  for (i = 0; i < env_owned_count; i++)
    if (env_owned[i] == s)
      break;

  return i;
}

static void env_own(char* s) {
  if (env_owned_count == env_owned_room) {
    size_t room = env_owned_room * 2 + 16;
    char** v = realloc(env_owned, room * sizeof(char*));

    if (!v)
      return; /* the string is never freed */

    env_owned = v;
    env_owned_room = room;
  }

  env_owned[env_owned_count++] = s;
}

/* A string that left the environment. The heap reports 0 for a block that the program has freed itself. */
static void env_release(char* s) {
  size_t i = env_owned_index(s);

  if (i == env_owned_count)
    return;

  env_owned[i] = env_owned[--env_owned_count];

  if (mrun_heap_size(s))
    free(s);
}

/* Adds S to the environment of COUNT entries. The array is allocated anew when it is not ours or full. */
static int env_append(char* s, size_t count) {
  char** v = environ;

  if (v != env_array || mrun_heap_size(v) < (count + 2) * sizeof(char*)) {
    v = malloc((2 * count + 8) * sizeof(char*));

    if (!v) {
      errno = ENOMEM;
      return -1;
    }

    if (count)
      memcpy(v, environ, count * sizeof(char*));
    if (environ == env_array && mrun_heap_size(env_array))
      free(env_array);
    environ = env_array = v;
  }

  v[count] = s;
  v[count + 1] = 0;
  return 0;
}

static int setenv_locked(const char* name, const char* value, int overwrite) {
  char** e;
  char* s;
  size_t n, vl, count = 0;

  if (!name || !*name || strchr(name, '=')) {
    errno = EINVAL;
    return -1;
  }

  n = strlen(name);
  vl = strlen(value);

  for (e = environ; e && *e; e++, count++)
    if (!strncmp(*e, name, n) && (*e)[n] == '=')
      break;

  if (e && *e && !overwrite)
    return 0;

  /* The value may be part of the string that it replaces (getenv). */
  if (e && *e && env_owned_index(*e) < env_owned_count && mrun_heap_size(*e) >= n + vl + 2) {
    memmove(*e + n + 1, value, vl + 1);
    return 0;
  }

  s = malloc(n + vl + 2);

  if (!s) {
    errno = ENOMEM;
    return -1;
  }

  memcpy(s, name, n);
  s[n] = '=';
  memcpy(s + n + 1, value, vl + 1);

  if (e && *e) {
    char* old = *e;

    *e = s;
    env_release(old);
  } else if (env_append(s, count)) {
    free(s);
    return -1;
  }

  env_own(s);
  return 0;
}

int setenv(const char* name, const char* value, int overwrite) {
  mrun_lock(&env_lock);
  int r = setenv_locked(name, value, overwrite);
  mrun_unlock(&env_lock);
  return r;
}

int unsetenv(const char* name) {
  char **e, **o;
  char* holds_name = 0;
  size_t n;

  if (!name || !*name || strchr(name, '=')) {
    errno = EINVAL;
    return -1;
  }

  n = strlen(name);

  /* The array may be the one of the stack: shift the pointers in place. */
  mrun_lock(&env_lock);
  for (e = o = environ; e && *e; e++)
    if (strncmp(*e, name, n) || (*e)[n] != '=')
      *o++ = *e;
    else if (name >= *e && name <= *e + strlen(*e))
      holds_name = *e; /* released when name is no longer read */
    else
      env_release(*e);

  if (o)
    *o = 0;
  if (holds_name)
    env_release(holds_name);
  mrun_unlock(&env_lock);
  return 0;
}

/* The string itself becomes part of the environment, not a copy (as on macOS). */
int putenv(char* str) {
  char *eq = strchr(str, '='), **e;
  size_t n, count = 0;
  int r = 0;

  if (!eq) {
    errno = EINVAL;
    return -1;
  }

  n = eq - str;
  mrun_lock(&env_lock);
  for (e = environ; e && *e; e++, count++)
    if (!strncmp(*e, str, n) && (*e)[n] == '=')
      break;

  if (e && *e) {
    char* old = *e;

    *e = str;
    if (old != str)
      env_release(old);
  } else {
    r = env_append(str, count);
  }

  mrun_unlock(&env_lock);
  return r;
}
