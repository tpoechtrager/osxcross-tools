/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* nlist: the values of symbols of a Mach-O file, in the structure of <nlist.h>. macOS on Intel only. */
#include <fcntl.h>
#include <libkern/OSByteOrder.h>
#include <mach-o/fat.h>
#include <mach-o/loader.h>
#include <nlist.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* <mach-o/nlist.h> declares another struct nlist, so the entries of the file are declared here. */
struct file_symbol {
  uint32_t strx;
  uint8_t type, sect;
  uint16_t desc;
  uint32_t value; /* 64 bits in a 64-bit file */
};
struct file_symtab {
  uint32_t cmd, cmdsize, symoff, nsyms, stroff, strsize;
};
enum { FILE_STAB = 0xe0, FILE_SYMTAB = 2 };

#ifdef __LP64__
#define OWN_CPU CPU_TYPE_X86_64
#else
#define OWN_CPU CPU_TYPE_I386
#endif

/* Looks the names of LIST up in the image of SIZE bytes. Returns how many are missing, -1 if it is no Mach-O file of
   the host's byte order or its symbol table does not fit. */
static int look_up(const char* image, uint64_t size, struct nlist* list) {
  const struct mach_header* header = (const void*)image;
  const struct file_symtab* symtab = 0;
  uint64_t offset, entry;
  int wide, missing = 0;

  if (size < sizeof(struct mach_header_64) || (header->magic != MH_MAGIC && header->magic != MH_MAGIC_64))
    return -1;
  wide = header->magic == MH_MAGIC_64;
  offset = wide ? sizeof(struct mach_header_64) : sizeof(struct mach_header);
  for (uint32_t i = 0; i < header->ncmds; i++) {
    const struct load_command* command = (const void*)(image + offset);

    if (offset + sizeof *command > size || command->cmdsize < sizeof *command || offset + command->cmdsize > size)
      return -1;
    if (command->cmd == FILE_SYMTAB && command->cmdsize >= sizeof *symtab)
      symtab = (const void*)command;
    offset += command->cmdsize;
  }

  entry = wide ? 16 : 12;
  if (symtab && (symtab->symoff + symtab->nsyms * entry > size || (uint64_t)symtab->stroff + symtab->strsize > size))
    return -1;

  for (; list->n_name && *list->n_name; list++) {
    int found = 0;

    list->n_type = 0;
    list->n_other = 0;
    list->n_desc = 0;
    list->n_value = 0;
    for (uint32_t i = 0; symtab && !found && i < symtab->nsyms; i++) {
      struct file_symbol symbol;
      const char* name;
      size_t length = strlen(list->n_name);

      memcpy(&symbol, image + symtab->symoff + i * entry, sizeof symbol);
      if ((symbol.type & FILE_STAB) || symbol.strx >= symtab->strsize || symtab->strsize - symbol.strx <= length)
        continue;
      name = image + symtab->stroff + symbol.strx;
      if (memcmp(name, list->n_name, length + 1))
        continue;
      list->n_type = symbol.type;
      list->n_other = (char)symbol.sect;
      list->n_desc = (short)symbol.desc;
      list->n_value = symbol.value;
      if (wide) {
        uint64_t value;

        memcpy(&value, image + symtab->symoff + i * entry + 8, sizeof value);
        list->n_value = (unsigned long)value;
      }
      found = 1;
    }
    missing += !found;
  }

  return missing;
}

int nlist(const char* path, struct nlist* list) {
  struct stat st;
  int fd = open(path, O_RDONLY), result = -1;
  char* file;

  if (fd < 0)
    return -1;
  if (fstat(fd, &st) || st.st_size < (off_t)sizeof(struct fat_header) || (uint64_t)st.st_size != (size_t)st.st_size ||
      (file = mmap(0, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0)) == MAP_FAILED) {
    close(fd);
    return -1;
  }
  close(fd);

  const struct fat_header* fat = (const void*)file;
  uint64_t size = (uint64_t)st.st_size;

  if (OSSwapBigToHostInt32(fat->magic) == FAT_MAGIC) { /* the slice of the program's own CPU type */
    const struct fat_arch* arch = (const void*)(fat + 1);
    uint32_t n = OSSwapBigToHostInt32(fat->nfat_arch);

    for (uint32_t i = 0; i < n && (uint64_t)((const char*)(arch + i + 1) - file) <= size; i++) {
      uint64_t offset = OSSwapBigToHostInt32(arch[i].offset), length = OSSwapBigToHostInt32(arch[i].size);

      if (OSSwapBigToHostInt32(arch[i].cputype) == OWN_CPU && offset + length <= size) {
        result = look_up(file + offset, length, list);
        break;
      }
    }
  } else {
    result = look_up(file, size, list);
  }

  munmap(file, (size_t)st.st_size);
  return result;
}
