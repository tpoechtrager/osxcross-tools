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
