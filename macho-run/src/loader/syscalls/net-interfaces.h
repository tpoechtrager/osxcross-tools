#pragma once
#include <cstdint>

class Memory;

// The network interfaces of the host for getifaddrs: records of
// InterfaceRecordSize bytes in Darwin's layouts (struct record in
// macho-runtime/libc/net/interfaces.c). Writes them to BUF when SIZE bytes are
// enough, and returns the size they need, or -errno of Darwin.
int64_t hostInterfaces(Memory &mem, uint64_t buf, uint64_t size);
