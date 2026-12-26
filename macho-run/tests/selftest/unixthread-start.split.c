//--- unixthread-start.c
/* A program whose start code gets control from LC_UNIXTHREAD and that has no main, as the programs of Go: the stack is the
   one of the kernel, and the libraries are ready. Built for macOS 10.7 with -nostartfiles -e _begin. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((used)) static void run(long* sp) {
  int argc = (int)sp[0];
  char** argv = (char**)(sp + 1);
  char** envp = argv + argc + 1;
  char** apple = envp;
  int env = 0;

  while (*apple) {
    env += getenv(strtok(strdup(*apple), "=")) != NULL;
    apple++;
  }

  printf("argc %d, argv[1] %s, end %d, environment %d\n", argc, argc > 1 ? argv[1] : "-", argv[argc] == NULL,
         env == apple - envp);
  apple++;
  printf("path %.16s\n", *apple);
  exit(argc == 2 ? 0 : 1);
}

__asm__(".text\n.globl _begin\n_begin:\n  movq %rsp, %rdi\n  andq $-16, %rsp\n  call _run\n  hlt\n");
//--- unixthread-start.expected
argc 2, argv[1] arg1, end 1, environment 1
path executable_path=
