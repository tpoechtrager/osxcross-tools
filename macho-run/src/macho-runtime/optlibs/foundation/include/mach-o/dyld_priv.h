#ifndef MRUN_DYLD_PRIV_H
#define MRUN_DYLD_PRIV_H
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
const char* dyld_image_path_containing_address(const void* address);
const struct mach_header* dyld_image_header_containing_address(const void* address);
#endif
