# From the command line to main

This page follows a dynamically linked program from `./macho-run program` to its `main` function.  
The files are in [src/loader](../../src/loader) unless noted otherwise.

## 1. Options and mode

`main.cpp` calls `parseOptions` in `driver/options.cpp`.  
Everything up to the name of the program is for the loader, the rest is for the program.  
The last step selects [native mode or Unicorn](loader/native-mode.md#selecting-the-mode).

`main.cpp` also finds the runtimes. Their directory is relative to the executable of the loader.

## 2. The CPU

`Machine::run` in `core/machine-start.cpp` reads the program and selects the [slice](loader/images.md#universal-binaries).  
It then creates the CPU backend with `makeNativeCpu` or `makeUnicornCpu`.  
In native mode, this starts the native helper.

From here on, the rest of the loader only uses the interfaces `Cpu` and `Memory` in `cpu/`.

## 3. The images

`Machine::prepareProgram` in `core/program.cpp` does the following:

1. It selects the runtime variant that fits the architecture and the platform of the program.
2. It maps `libsystem`, the C library.
3. It creates a `DynLoader`, which maps the program and all dylibs that it needs.
4. It decides whether to check [signed pointers](loader/pointer-authentication.md).
5. `DynLoader::bind` adjusts the pointers in all images and fills in the imports.
6. `DynLoader::publish` writes the list of images and initializers into the C library.

See [Loading images](loader/images.md) for the details.

## 4. The stack

`core/stack.cpp` puts the arguments, the environment and the path of the program on the stack.  
The first argument register gets the address of this block, the second one the address of `main`.  
The program counter is set to `start_dyn` in the C library.

## 5. The run

`Machine::execute` in `core/execute.cpp` starts the CPU.

With real threads, it hands over to `runThreads`, which handles all threads until the program ends.

With green threads, it is a loop.  
It runs one thread until its turn ends or it makes a system call, delivers signals and selects the next thread.

## 6. The runtime

The first code of the program that runs is `start_dyn` in  
`dyld-start-*.S` in [dyld](../../src/macho-runtime/dyld). There is one file for each architecture. It does the following:

1. Store the arguments and the environment for the C library (`__libc_init`).
2. Run the initializers of the C library.
3. Run the initializers of the dylibs, then those of the program ([mod-init.c](../../src/macho-runtime/crt/mod-init.c)).
4. Call `main` with `argc`, `argv` and `envp`.
5. Call `exit` with its result.

## The end

`exit` ends with a system call, and the loader ends with the same status.

If something goes wrong, the loader code throws `Fail` with a status and a message.  
`exitWith` in `core/machine.cpp` prints the message after `macho-run:`.  
It then ends the native helper, removes temporary files, restores the terminal and exits.

## Statically linked programs

A static program contains the C library, so steps 3 and 6 are shorter.  
The loader maps the program and starts it at its entry point in [crt1](../../src/macho-runtime/crt).  
Rebuilding the runtime does not change such a program. Link it again to get the new C library.
