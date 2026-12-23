/* Which A64 instruction a word is, for the CPU features that code for Apple's platforms uses and an ARMv8.0 CPU lacks.
 * Used by the helper (C, freestanding) and the loader (C++14), on every host.
 * LSE, RCpc, RCpc2, SHA3, DotProd, RDM, FCMA and JSCVT are matched exactly: a reserved encoding is A64_UNKNOWN. The
 * patterns of the other features also match reserved encodings. */
#ifndef INSN_AARCH64_H
#define INSN_AARCH64_H
#include <stdint.h>

enum a64_kind {
  A64_UNKNOWN,
  A64_ATOMIC, /* LSE: ldadd, ldclr, ldeor, ldset, ldsmax, ldsmin, ldumax, ldumin, swp */
  A64_CAS,    /* LSE */
  A64_CASP,   /* LSE */
  A64_LDAPR,  /* RCpc */
  A64_LDAPUR, /* RCpc2: ldapur and stlur, with their forms for bytes and halfwords */
  A64_EOR3,   /* SHA3 */
  A64_BCAX,   /* SHA3 */
  A64_RAX1,   /* SHA3 */
  A64_XAR,    /* SHA3 */
  A64_DOT,    /* DotProd: udot, sdot */
  A64_DOT_ELEMENT,
  A64_RDM,
  A64_FP16,
  A64_FHM,
  A64_FCMA,
  A64_JSCVT
};

static inline enum a64_kind a64_decode(uint32_t insn) {
  static const struct {
    uint32_t mask, value;
    enum a64_kind kind;
  } patterns[] = {
      {0x3f208c00, 0x38200000, A64_ATOMIC},
      {0x3f20fc00, 0x38208000, A64_ATOMIC}, /* swp */
      {0x3fa07c00, 0x08a07c00, A64_CAS},
      {0xbfa17c01, 0x08207c00, A64_CASP}, /* with an even Rs and Rt */
      /* Rs should be 31. LLVM and a Cortex-A510 ignore it, on a Cortex-A710 another one is undefined. */
      {0x3fe0fc00, 0x38a0c000, A64_LDAPR},
      {0x3fa00c00, 0x19000000, A64_LDAPUR}, /* stlur, ldapur: opc is 0x */
      {0xbfa00c00, 0x19800000, A64_LDAPUR}, /* ldapursb, ldapursh to X or W: opc is 1x */
      {0xffe00c00, 0x99800000, A64_LDAPUR}, /* ldapursw */
      {0xffe08000, 0xce000000, A64_EOR3},
      {0xffe08000, 0xce200000, A64_BCAX},
      {0xffe0fc00, 0xce608c00, A64_RAX1},
      {0xffe00000, 0xce800000, A64_XAR},
      {0x9fe0fc00, 0x0e809400, A64_DOT},
      {0x9fc0f400, 0x0f80e000, A64_DOT_ELEMENT},
      /* RDM: halfwords and words (size 01 and 10) */
      {0xbfe0f400, 0x2e408400, A64_RDM},
      {0xbfe0f400, 0x2e808400, A64_RDM},
      {0xffe0f400, 0x7e408400, A64_RDM},
      {0xffe0f400, 0x7e808400, A64_RDM},
      {0xbfc0d400, 0x2f40d000, A64_RDM}, /* by element */
      {0xbfc0d400, 0x2f80d000, A64_RDM},
      {0xffc0d400, 0x7f40d000, A64_RDM},
      {0xffc0d400, 0x7f80d000, A64_RDM},
      /* FCMA: fcmla and fcadd of halves, singles (size 01, 10) and doubles (size 11, only with Q) */
      {0xbfe0e400, 0x2e40c400, A64_FCMA},
      {0xbfe0e400, 0x2e80c400, A64_FCMA},
      {0xffe0e400, 0x6ec0c400, A64_FCMA},
      {0xbfe0ec00, 0x2e40e400, A64_FCMA},
      {0xbfe0ec00, 0x2e80e400, A64_FCMA},
      {0xffe0ec00, 0x6ec0e400, A64_FCMA},
      {0xffc09c00, 0x2f401000, A64_FCMA}, /* by element: half without Q has index 0 or 1 */
      {0xffc09400, 0x6f401000, A64_FCMA},
      {0xffe09400, 0x6f801000, A64_FCMA},
      {0xfffffc00, 0x1e7e0000, A64_JSCVT},
      {0xbf60fc00, 0x0e20ec00, A64_FHM},
      {0xbf60fc00, 0x2e20cc00, A64_FHM},
      {0xbfc0b400, 0x0f800000, A64_FHM},
      {0xbfc0b400, 0x2f808000, A64_FHM},
      {0xffff7c00, 0x1ee24000, A64_UNKNOWN}, /* fcvt from half precision is in every ARMv8 CPU */
      {0x7fc00000, 0x1ec00000, A64_FP16},
      {0xffc00000, 0x1fc00000, A64_FP16},
      {0x9f60c400, 0x0e400400, A64_FP16},
      {0xdf60c400, 0x5e400400, A64_FP16},
      {0x9f7e0c00, 0x0e780800, A64_FP16},
      {0xdf7e0c00, 0x5e780800, A64_FP16},
      {0xbf7fcc00, 0x0e30c800, A64_FP16},
      {0xff7e0c00, 0x5e300800, A64_FP16},
      {0xbfc0b400, 0x0f001000, A64_FP16},
      {0x9fc0f400, 0x0f009000, A64_FP16},
      {0xffc0b400, 0x5f001000, A64_FP16},
      {0xdfc0f400, 0x5f009000, A64_FP16},
      {0xbff8fc00, 0x0f00fc00, A64_FP16},
  };

  for (unsigned i = 0; i < sizeof patterns / sizeof patterns[0]; i++)
    if ((insn & patterns[i].mask) == patterns[i].value)
      return patterns[i].kind;
  return A64_UNKNOWN;
}

/* The name of the feature, "" for A64_UNKNOWN. */
static inline const char* a64_feature(enum a64_kind kind) {
  switch (kind) {
    case A64_ATOMIC:
    case A64_CAS:
    case A64_CASP:
      return "LSE";
    case A64_LDAPR:
      return "RCpc";
    case A64_LDAPUR:
      return "RCpc2";
    case A64_EOR3:
    case A64_BCAX:
    case A64_RAX1:
    case A64_XAR:
      return "SHA3";
    case A64_DOT:
    case A64_DOT_ELEMENT:
      return "DotProd";
    case A64_RDM:
      return "RDM";
    case A64_FP16:
      return "FP16";
    case A64_FHM:
      return "FHM";
    case A64_FCMA:
      return "FCMA";
    case A64_JSCVT:
      return "JSCVT";
    case A64_UNKNOWN:
      break;
  }

  return "";
}
#endif
