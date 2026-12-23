/* C frames with cleanups that an exception unwinds: their personality routine is __gcc_personality_v0.
   Build with -fexceptions (see personality-main.cpp). */
#include <stdio.h>

static void note (const char **p)
{
  printf ("cleanup %s\n", *p);
}

static void __attribute__ ((noinline)) inner (void (*f) (int), int x)
{
  const char *name __attribute__ ((cleanup (note))) = "inner";
  f (x);
  puts ("inner returns");
}

void outer (void (*f) (int), int x)
{
  const char *name __attribute__ ((cleanup (note))) = "outer";
  inner (f, x);
  puts ("outer returns");
}
