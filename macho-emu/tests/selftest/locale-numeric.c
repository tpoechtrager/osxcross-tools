// The decimal point of LC_NUMERIC in printf, strtod and sscanf. Prints the results; the expected output is
// locale-numeric.expected (printed by the same program on macOS 26).
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static void show(const char* name) {
  char b[64], *e;
  double d = 0, x;
  float f = 0;
  int n;

  if (!setlocale(LC_ALL, name)) {
    printf("%s: no locale\n", name);
    return;
  }
  snprintf(b, sizeof b, "%.2f|%g|%e|%a|%#.0f|%10.3f", 3.14159, 2.5, 1234.5, 0.75, 7.0, -2.5);
  printf("%s: %s\n", name, b);
  x = strtod("3,25", &e);
  printf("  strtod 3,25 = %g rest [%s]\n", x, e);
  x = strtod("3.25", &e);
  printf("  strtod 3.25 = %g rest [%s]\n", x, e);
  x = strtod("0x1,8p1", &e);
  printf("  strtod 0x1,8p1 = %g rest [%s]\n", x, e);
  x = atof("1,5");
  printf("  atof 1,5 = %g\n", x);
  n = sscanf("6,5 7.5", "%lf %f", &d, &f);
  printf("  sscanf = %d %g %g\n", n, d, f);
  n = sscanf(",5", "%lf", &d);
  printf("  sscanf ,5 = %d %g\n", n, n == 1 ? d : 0.0);
}

int main(void) {
  show("C");
  show("de_DE.UTF-8");
  show("pt_BR");
  show("en_US.UTF-8");
  show("fr_FR.ISO8859-1");
  return 0;
}
