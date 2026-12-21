// The one function of dyld's private header that CoreFoundation's bundle code calls (emu-cf.c has it).
#include <mach-o/dyld.h>
const char* dyld_image_path_containing_address(const void* addr);
