/* The decoder (src/native-runner/insn-aarch64.h) against llvm-mc for RDM, FP16, FHM, FCMA, JSCVT, AES, PMULL, SHA1,
 * SHA256, SHA3, SHA512 and FRINTTS, see complete.sh. These instructions have bits 27 to 25 set. All values of bits 10 to 31 with that are tried, with a few of bits 0 to 9:
 * fcmp and fccmp have opcode bits in Rd, fmov of an immediate needs 0 in Rn.
 *
 * complete gen PART PARTS: the words, as input for llvm-mc --disassemble.
 * complete check GROUP WITH WITHOUT: the output of llvm-mc --show-encoding with the features and without them. A word
 * that is valid only with them must have the kind of its feature in the decoder, another word none of these five. */
#include "../../src/native-runner/insn-aarch64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const uint32_t lows[] = {0x000, 0x001, 0x008, 0x010, 0x018, 0x022};
#define LOWS (sizeof lows / sizeof lows[0])
#define TOPS (1u << 22) /* bits 10 to 31 */

static int in_space(uint32_t insn) {
  return (insn >> 25 & 7) == 7;
}

static int low_index(uint32_t insn) {
  for (unsigned i = 0; i < LOWS; i++)
    if ((insn & 0x3ff) == lows[i])
      return (int)i;
  return -1;
}

static int gen(unsigned part, unsigned parts) {
  for (uint32_t top = part; top < TOPS; top += parts) {
    if (!in_space(top << 10))
      continue;
    for (unsigned i = 0; i < LOWS; i++) {
      uint32_t w = top << 10 | lows[i];

      printf("0x%02x 0x%02x 0x%02x 0x%02x\n", w & 255, w >> 8 & 255, w >> 16 & 255, w >> 24);
    }
  }
  return 0;
}

static const enum a64_kind kinds[] = {A64_RDM,    A64_FP16,  A64_FHM,  A64_FCMA,   A64_JSCVT,  A64_AES,  A64_PMULL,  A64_SHA1,
                                      A64_SHA256, A64_SHA512, A64_EOR3, A64_BCAX,   A64_RAX1,   A64_XAR,  A64_FRINTTS};

static int is_checked(enum a64_kind kind) {
  for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
    if (kind == kinds[i])
      return 1;
  return 0;
}

static enum a64_kind kind_of(const char* mnemonic) {
  if (!strncmp(mnemonic, "aes", 3))
    return A64_AES;
  if (!strncmp(mnemonic, "pmull", 5))
    return A64_PMULL;
  if (!strncmp(mnemonic, "sha1", 4))
    return A64_SHA1;
  if (!strncmp(mnemonic, "sha256", 6))
    return A64_SHA256;
  if (!strncmp(mnemonic, "sha512", 6))
    return A64_SHA512;
  if (!strcmp(mnemonic, "eor3"))
    return A64_EOR3;
  if (!strcmp(mnemonic, "bcax"))
    return A64_BCAX;
  if (!strcmp(mnemonic, "rax1"))
    return A64_RAX1;
  if (!strcmp(mnemonic, "xar"))
    return A64_XAR;
  if (!strncmp(mnemonic, "frint32", 7) || !strncmp(mnemonic, "frint64", 7))
    return A64_FRINTTS;
  if (!strcmp(mnemonic, "fjcvtzs"))
    return A64_JSCVT;
  if (!strncmp(mnemonic, "sqrdml", 6))
    return A64_RDM;
  if (!strcmp(mnemonic, "fcmla") || !strcmp(mnemonic, "fcadd"))
    return A64_FCMA;
  if (!strncmp(mnemonic, "fmlal", 5) || !strncmp(mnemonic, "fmlsl", 5))
    return A64_FHM;
  return A64_FP16;
}

/* Bit 7: valid without the features. Bits 0 to 6: the kind if it is valid with them. */
static unsigned char seen[TOPS * LOWS];

static int read_output(const char* file, int without) {
  char line[256], mnemonic[32];
  unsigned b[4], count = 0;
  FILE* f = fopen(file, "r");

  if (!f) {
    perror(file);
    return 0;
  }
  while (fgets(line, sizeof line, f)) {
    const char* e = strstr(line, "encoding: [");

    if (!e || sscanf(e, "encoding: [0x%x,0x%x,0x%x,0x%x]", &b[0], &b[1], &b[2], &b[3]) != 4 ||
        sscanf(line, " %31s", mnemonic) != 1)
      continue;

    uint32_t w = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
    int low = low_index(w);

    if (low < 0 || !in_space(w)) /* llvm-mc prints some words with other bits than it read */
      continue;
    if (without)
      seen[(w >> 10) * LOWS + (unsigned)low] |= 0x80;
    else
      seen[(w >> 10) * LOWS + (unsigned)low] |= (unsigned char)kind_of(mnemonic);
    count++;
  }
  fclose(f);
  return count != 0;
}

static int check(const char* group, const char* with, const char* without) {
  unsigned checked = 0, failed = 0, printed = 0;

  if (!read_output(with, 0) || !read_output(without, 1)) {
    printf("no output of llvm-mc\n");
    return 1;
  }

  for (uint32_t top = 0; top < TOPS; top++)
    for (unsigned i = 0; i < LOWS; i++) {
      uint32_t w = top << 10 | lows[i];
      /* fcmp with 0: llvm-mc ignores Rm and prints an encoding with 0 there. */
      uint32_t printed_top = (w & 0xff20fc07) == 0x1e202000 && w & 8 ? top & ~(31u << 6) : top;
      unsigned char s = seen[printed_top * LOWS + i];

      if (!in_space(w))
        continue;

      enum a64_kind want = s & 0x80 ? A64_UNKNOWN : (enum a64_kind)(s & 0x7f), got = a64_decode(w);

      if (!is_checked(got))
        got = A64_UNKNOWN;
      if (*group && strcasecmp(group, a64_feature(want)) && strcasecmp(group, a64_feature(got)))
        continue;
      checked += want != A64_UNKNOWN;
      if (want == got)
        continue;
      /* The first words and then one in a thousand, so that different gaps show. */
      if (printed < 20 || (failed % 1000 == 0 && printed < 60)) {
        printf("0x%08x: \"%s\", expected \"%s\"\n", (unsigned)w, a64_feature(got), a64_feature(want));
        printed++;
      }
      failed++;
    }

  printf("%s: %u instructions, %u words differ\n", *group ? group : "all", checked, failed);
  if (!checked)
    printf("nothing was checked\n");
  return failed != 0 || !checked;
}

int main(int argc, char** argv) {
  if (argc == 4 && !strcmp(argv[1], "gen"))
    return gen((unsigned)atoi(argv[2]), (unsigned)atoi(argv[3]));
  if (argc == 5 && !strcmp(argv[1], "check"))
    return check(argv[2], argv[3], argv[4]);
  return 2;
}
