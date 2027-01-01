/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_INSN_AARCH64_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_INSN_AARCH64_H

/* Which A64 instruction a word is, for the CPU features that code for Apple's
 * platforms uses and an ARMv8.0 CPU lacks. A reserved encoding is A64_UNKNOWN.
 */

#include <stdint.h>

enum a64_kind {
  A64_UNKNOWN,
  /* LSE: ldadd, ldclr, ldeor, ldset, ldsmax, ldsmin, ldumax, ldumin, swp */
  A64_ATOMIC,
  A64_CAS,   /* LSE */
  A64_CASP,  /* LSE */
  A64_LDAPR, /* RCpc */
  /* RCpc2: ldapur and stlur, with their forms for bytes and halfwords */
  A64_LDAPUR,
  A64_EOR3, /* SHA3 */
  A64_BCAX, /* SHA3 */
  A64_RAX1, /* SHA3 */
  A64_XAR,  /* SHA3 */
  A64_DOT,  /* DotProd: udot, sdot */
  A64_DOT_ELEMENT,
  A64_RDM,
  A64_FP16,
  A64_FHM,
  A64_FCMA,
  A64_JSCVT,
  A64_AES,
  A64_PMULL, /* of two doublewords; that of bytes is in every ARMv8 CPU */
  A64_SHA1,
  A64_SHA256,
  A64_SHA512,
  A64_CRC32,
  A64_FRINTTS,
  A64_FLAGM,  /* cfinv, rmif, setf8, setf16 */
  A64_FLAGM2, /* axflag, xaflag */
  A64_SB,
  A64_DIT,     /* msr and mrs of PSTATE.DIT */
  A64_SSBS,    /* the same of PSTATE.SSBS */
  A64_DPB,     /* dc cvap */
  A64_DPB2,    /* dc cvadp */
  A64_SPECRES, /* cfp, dvp and cpp rctx */
  A64_LOR,     /* ldlar, stllr */
  /* Pointer authentication outside the hint space, which a CPU without it does
   * not execute as nop. */
  A64_PAUTH_BRANCH, /* braa, blraa, retaa and their forms */
  A64_PAUTH_LOAD,   /* ldraa, ldrab */
  A64_PAUTH_DATA,   /* pac, aut and xpac of a register */
  A64_PACGA
};

/* The kind of INSN, from a table of masks and values. The helper emulates and
 * replaces instructions by it; the loader takes the feature names for
 * MACHO_RUN_INSN_COUNTS. */
static inline enum a64_kind a64_decode(uint32_t insn) {
  static const struct {
    uint32_t mask, value;
    enum a64_kind kind;
  } patterns[] = {
      {0x3f208c00, 0x38200000, A64_ATOMIC},
      {0x3f20fc00, 0x38208000, A64_ATOMIC}, /* swp */
      {0x3fa07c00, 0x08a07c00, A64_CAS},
      {0xbfa17c01, 0x08207c00, A64_CASP}, /* with an even Rs and Rt */
      /* Rs should be 31. LLVM and a Cortex-A510 ignore it, on a Cortex-A710
       * another one is undefined. */
      {0x3fe0fc00, 0x38a0c000, A64_LDAPR},
      {0x3fa00c00, 0x19000000, A64_LDAPUR}, /* stlur, ldapur: opc is 0x */
      /* ldapursb, ldapursh to X or W: opc is 1x */
      {0xbfa00c00, 0x19800000, A64_LDAPUR},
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
      /* FCMA: fcmla and fcadd of halves, singles (size 01, 10) and doubles
       * (size 11, only with Q) */
      {0xbfe0e400, 0x2e40c400, A64_FCMA},
      {0xbfe0e400, 0x2e80c400, A64_FCMA},
      {0xffe0e400, 0x6ec0c400, A64_FCMA},
      {0xbfe0ec00, 0x2e40e400, A64_FCMA},
      {0xbfe0ec00, 0x2e80e400, A64_FCMA},
      {0xffe0ec00, 0x6ec0e400, A64_FCMA},
      /* by element: half without Q has index 0 or 1 */
      {0xffc09c00, 0x2f401000, A64_FCMA},
      {0xffc09400, 0x6f401000, A64_FCMA},
      {0xffe09400, 0x6f801000, A64_FCMA},
      {0xfffffc00, 0x1e7e0000, A64_JSCVT},
      {0xbf60fc00, 0x0e20ec00, A64_FHM},
      {0xbf60fc00, 0x2e20cc00, A64_FHM},
      {0xbfc0b400, 0x0f800000, A64_FHM},
      {0xbfc0b400, 0x2f808000, A64_FHM},
      /* FP16, scalar. fcvt from and to half precision is in every ARMv8 CPU. */
      {0x7fe6fc00, 0x1ee00000, A64_FP16}, /* fcvt[npmz][su] */
      /* scvtf, ucvtf, fcvta[su], fmov with a general register */
      {0x7ff8fc00, 0x1ee00000, A64_FP16},
      {0xfffe0000, 0x9ec20000, A64_FP16}, /* scvtf, ucvtf of a fixed-point X */
      /* the same of W: at most 32 fractional bits */
      {0xfffe8000, 0x1ec28000, A64_FP16},
      {0xfffe0000, 0x9ed80000, A64_FP16}, /* fcvtz[su] to a fixed-point X */
      {0xfffe8000, 0x1ed88000, A64_FP16}, /* the same to W */
      {0xfffe7c00, 0x1ee04000, A64_FP16}, /* fmov, fabs, fneg, fsqrt */
      {0xfffe7c00, 0x1ee44000, A64_FP16}, /* frint[npmz] */
      {0xfffffc00, 0x1ee64000, A64_FP16}, /* frinta */
      {0xffff7c00, 0x1ee74000, A64_FP16}, /* frintx, frinti */
      /* Rm should be 0 for a comparison with 0. LLVM and the Cortex-A510, A710
       * and X2 ignore it. */
      {0xffe0fc07, 0x1ee02000, A64_FP16}, /* fcmp, fcmpe */
      {0xffe01fe0, 0x1ee01000, A64_FP16}, /* fmov of an immediate */
      {0xffe00c00, 0x1ee00400, A64_FP16}, /* fccmp, fccmpe */
      {0xffe08c00, 0x1ee00800, A64_FP16}, /* fmul ... fminnm */
      {0xffe0fc00, 0x1ee08800, A64_FP16}, /* fnmul */
      {0xffe00c00, 0x1ee00c00, A64_FP16}, /* fcsel */
      {0xffc00000, 0x1fc00000, A64_FP16}, /* fmadd, fmsub, fnmadd, fnmsub */
      /* FP16, vectors: three registers of the same type */
      {0x9f60fc00, 0x0e400400, A64_FP16}, /* fmaxnm, fminnm, fmaxnmp, fminnmp */
      {0xbf60fc00, 0x0e400c00, A64_FP16}, /* fmla, fmls */
      /* fadd, fsub, faddp, fabd, fmax, fmin, fmaxp, fminp */
      {0x9f60dc00, 0x0e401400, A64_FP16},
      {0x9fe0fc00, 0x0e401c00, A64_FP16}, /* fmulx, fmul */
      {0xbfe0fc00, 0x0e402400, A64_FP16}, /* fcmeq */
      {0xbf60f400, 0x2e402400, A64_FP16}, /* fcmge, fcmgt, facge, facgt */
      {0xbf60fc00, 0x0e403c00, A64_FP16}, /* frecps, frsqrts */
      {0xbfe0fc00, 0x2e403c00, A64_FP16}, /* fdiv */
      /* the scalar ones of them */
      {0xffe0fc00, 0x5e401c00, A64_FP16}, /* fmulx */
      {0xffe0fc00, 0x5e402400, A64_FP16}, /* fcmeq */
      {0xff60fc00, 0x5e403c00, A64_FP16}, /* frecps, frsqrts */
      {0xff60f400, 0x7e402400, A64_FP16}, /* fcmge, fcmgt, facge, facgt */
      {0xffe0fc00, 0x7ec01400, A64_FP16}, /* fabd */
      /* FP16, vectors: one register */
      {0x9fffec00, 0x0ef8c800, A64_FP16}, /* fcm* with 0 */
      {0xbffffc00, 0x0ef8e800, A64_FP16}, /* fcmlt with 0 */
      {0x9ffffc00, 0x0ef8f800, A64_FP16}, /* fabs, fneg */
      {0xbf7ffc00, 0x0e798800, A64_FP16}, /* frintn, frintp */
      {0xbffffc00, 0x2e798800, A64_FP16}, /* frinta */
      {0x9f7ffc00, 0x0e799800, A64_FP16}, /* frint[mzxi] */
      {0x9f7fec00, 0x0e79a800, A64_FP16}, /* fcvt[npmz][su] */
      {0x9ffffc00, 0x0e79c800, A64_FP16}, /* fcvta[su] */
      {0x9f7ffc00, 0x0e79d800, A64_FP16}, /* scvtf, ucvtf, frecpe, frsqrte */
      {0xbffffc00, 0x2ef9f800, A64_FP16}, /* fsqrt */
      /* the scalar ones of them */
      {0xdfffec00, 0x5ef8c800, A64_FP16}, /* fcm* with 0 */
      {0xfffffc00, 0x5ef8e800, A64_FP16}, /* fcmlt with 0 */
      {0xdf7fec00, 0x5e79a800, A64_FP16}, /* fcvt[npmz][su] */
      {0xdffffc00, 0x5e79c800, A64_FP16}, /* fcvta[su] */
      {0xdf7ffc00, 0x5e79d800, A64_FP16}, /* scvtf, ucvtf, frecpe, frsqrte */
      {0xfffffc00, 0x5ef9f800, A64_FP16}, /* frecpx */
      /* FP16, pairs and all elements */
      {0xbf7ffc00, 0x0e30c800, A64_FP16}, /* fmaxnmv, fminnmv */
      {0xbf7ffc00, 0x0e30f800, A64_FP16}, /* fmaxv, fminv */
      {0xff7ffc00, 0x5e30c800, A64_FP16}, /* fmaxnmp, fminnmp */
      {0xfffffc00, 0x5e30d800, A64_FP16}, /* faddp */
      {0xff7ffc00, 0x5e30f800, A64_FP16}, /* fmaxp, fminp */
      /* FP16, by element, immediate, fixed point: vector, scalar */
      {0xbfc0b400, 0x0f001000, A64_FP16}, /* fmla, fmls */
      {0xffc0b400, 0x5f001000, A64_FP16},
      {0x9fc0f400, 0x0f009000, A64_FP16}, /* fmul, fmulx */
      {0xdfc0f400, 0x5f009000, A64_FP16},
      {0xbff8fc00, 0x0f00fc00, A64_FP16}, /* fmov */
      {0x9ff0fc00, 0x0f10e400, A64_FP16}, /* scvtf, ucvtf */
      {0xdff0fc00, 0x5f10e400, A64_FP16},
      {0x9ff0fc00, 0x0f10fc00, A64_FP16}, /* fcvtzs, fcvtzu */
      {0xdff0fc00, 0x5f10fc00, A64_FP16},
      /* AES: aese, aesd, aesmc, aesimc */
      {0xffffcc00, 0x4e284800, A64_AES},
      {0xbfe0fc00, 0x0ee0e000, A64_PMULL},
      {0xffe0fc00, 0x5e000000, A64_SHA1},   /* sha1c */
      {0xffe0fc00, 0x5e001000, A64_SHA1},   /* sha1p */
      {0xffe0fc00, 0x5e002000, A64_SHA1},   /* sha1m */
      {0xffe0fc00, 0x5e003000, A64_SHA1},   /* sha1su0 */
      {0xfffffc00, 0x5e280800, A64_SHA1},   /* sha1h */
      {0xfffffc00, 0x5e281800, A64_SHA1},   /* sha1su1 */
      {0xffe0fc00, 0x5e004000, A64_SHA256}, /* sha256h */
      {0xffe0fc00, 0x5e005000, A64_SHA256}, /* sha256h2 */
      {0xffe0fc00, 0x5e006000, A64_SHA256}, /* sha256su1 */
      {0xfffffc00, 0x5e282800, A64_SHA256}, /* sha256su0 */
      {0xffe0fc00, 0xce608000, A64_SHA512}, /* sha512h */
      {0xffe0fc00, 0xce608400, A64_SHA512}, /* sha512h2 */
      {0xffe0fc00, 0xce608800, A64_SHA512}, /* sha512su1 */
      {0xfffffc00, 0xcec08000, A64_SHA512}, /* sha512su0 */
      /* CRC32: bytes and halfwords, words, doublewords; bit 12 selects the
       * Castagnoli polynomial */
      {0xffe0e800, 0x1ac04000, A64_CRC32},
      {0xffe0ec00, 0x1ac04800, A64_CRC32},
      {0xffe0ec00, 0x9ac04c00, A64_CRC32},
      /* FRINTTS: scalar, vectors of singles, of two doubles */
      {0xffbe7c00, 0x1e284000, A64_FRINTTS},
      {0x9fffec00, 0x0e21e800, A64_FRINTTS},
      {0xdfffec00, 0x4e61e800, A64_FRINTTS},
      {0xffffffff, 0xd500401f, A64_FLAGM},  /* cfinv */
      {0xffe07c10, 0xba000400, A64_FLAGM},  /* rmif */
      {0xfffffc1f, 0x3a00080d, A64_FLAGM},  /* setf8 */
      {0xfffffc1f, 0x3a00480d, A64_FLAGM},  /* setf16 */
      {0xffffffff, 0xd500403f, A64_FLAGM2}, /* xaflag */
      {0xffffffff, 0xd500405f, A64_FLAGM2}, /* axflag */
      {0xffffffff, 0xd50330ff, A64_SB},
      {0xfffffeff, 0xd503405f, A64_DIT}, /* msr dit, #0 or #1 */
      {0xffdfffe0, 0xd51b42a0, A64_DIT}, /* msr, mrs */
      {0xfffffeff, 0xd503403f, A64_SSBS},
      {0xffdfffe0, 0xd51b42c0, A64_SSBS},
      {0xffffffe0, 0xd50b7c20, A64_DPB},
      {0xffffffe0, 0xd50b7d20, A64_DPB2},
      {0xffffffe0, 0xd50b7380, A64_SPECRES},      /* cfp */
      {0xffffffe0, 0xd50b73a0, A64_SPECRES},      /* dvp */
      {0xffffffe0, 0xd50b73e0, A64_SPECRES},      /* cpp */
      {0x3ffffc00, 0x089f7c00, A64_LOR},          /* stllr */
      {0x3ffffc00, 0x08df7c00, A64_LOR},          /* ldlar */
      {0xfffffbff, 0xd65f0bff, A64_PAUTH_BRANCH}, /* retaa, retab */
      /* braaz, brabz, blraaz, blrabz */
      {0xffdff81f, 0xd61f081f, A64_PAUTH_BRANCH},
      {0xffdff800, 0xd71f0800, A64_PAUTH_BRANCH}, /* braa, brab, blraa, blrab */
      {0xff200400, 0xf8200400, A64_PAUTH_LOAD},
      {0xffffe000, 0xdac10000, A64_PAUTH_DATA}, /* pacia ... autdb */
      {0xffffe3e0, 0xdac123e0, A64_PAUTH_DATA}, /* paciza ... autdzb */
      {0xfffffbe0, 0xdac143e0, A64_PAUTH_DATA}, /* xpaci, xpacd */
      {0xffe0fc00, 0x9ac03000, A64_PACGA},
  };

  for (unsigned i = 0; i < sizeof patterns / sizeof patterns[0]; i++)
    if ((insn & patterns[i].mask) == patterns[i].value)
      return patterns[i].kind;
  return A64_UNKNOWN;
}

static inline int a64_is_pauth(enum a64_kind kind) {
  return kind >= A64_PAUTH_BRANCH && kind <= A64_PACGA;
}

/* The name of the feature, "" for A64_UNKNOWN. */
static inline const char *a64_feature(enum a64_kind kind) {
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
  case A64_AES:
    return "AES";
  case A64_PMULL:
    return "PMULL";
  case A64_SHA1:
    return "SHA1";
  case A64_SHA256:
    return "SHA256";
  case A64_SHA512:
    return "SHA512";
  case A64_CRC32:
    return "CRC32";
  case A64_FRINTTS:
    return "FRINTTS";
  case A64_FLAGM:
    return "FlagM";
  case A64_FLAGM2:
    return "FlagM2";
  case A64_SB:
    return "SB";
  case A64_DIT:
    return "DIT";
  case A64_SSBS:
    return "SSBS";
  case A64_DPB:
    return "DPB";
  case A64_DPB2:
    return "DPB2";
  case A64_SPECRES:
    return "SPECRES";
  case A64_LOR:
    return "LOR";
  case A64_PAUTH_BRANCH:
  case A64_PAUTH_LOAD:
  case A64_PAUTH_DATA:
  case A64_PACGA:
    return "PAuth";
  case A64_UNKNOWN:
    break;
  }

  return "";
}

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_INSN_AARCH64_H
