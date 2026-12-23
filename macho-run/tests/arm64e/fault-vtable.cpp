// The vtable pointer of an object is signed with the address of the object: a copy of its bytes to another object does
// not work.
#include <cstdio>
#include <cstring>

struct Animal {
  virtual int legs() {
    return 4;
  }
};

struct Bird : Animal {
  int legs() override {
    return 2;
  }
};

__attribute__((noinline)) static int legs(Animal* a) {
  return a->legs();
}

int main() {
  Animal cat;
  Bird bird;

  if (legs(&cat) != 4 || legs(&bird) != 2)
    return 1;
  memcpy((void*)&cat, (void*)&bird, sizeof cat);
  printf("legs %d\n", legs(&cat));
  return 0;
}
