/* C++ exceptions through C frames (personality_check). */
//--- personality-c.c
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
//--- personality-main.cpp
// C++ exceptions through the C frames of personality-c.c: their cleanups run, then the handler.
#include <cstdio>

extern "C" void outer (void (*f) (int), int x);

static void maybe_throw (int x)
{
  if (x)
    throw x;
}

int main ()
{
  for (int i = 0; i < 3; i++)
    try
      {
        outer (maybe_throw, i);
        std::puts ("no exception");
      }
    catch (int e)
      {
        std::printf ("caught %d\n", e);
      }
  return 0;
}
//--- personality.expected
inner returns
cleanup inner
outer returns
cleanup outer
no exception
cleanup inner
cleanup outer
caught 1
cleanup inner
cleanup outer
caught 2
