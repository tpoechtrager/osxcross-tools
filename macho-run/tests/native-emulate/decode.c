/* a64_decode (src/native-runner/insn-aarch64.h) with words that llvm-mc assembled. Built as C and as C++14. */
#include "../../src/native-runner/insn-aarch64.h"
#include <stdio.h>
#include <string.h>

static const struct {
  uint32_t insn;
  enum a64_kind kind;
} table[] = {
    {0x38210062, A64_ATOMIC},      /* ldaddb w1, w2, [x3] */
    {0x78fe03ff, A64_ATOMIC},      /* ldaddalh w30, wzr, [sp] */
    {0xb8211062, A64_ATOMIC},      /* ldclr w1, w2, [x3] */
    {0xf8a12062, A64_ATOMIC},      /* ldeora x1, x2, [x3] */
    {0x38613062, A64_ATOMIC},      /* ldsetlb w1, w2, [x3] */
    {0x78214062, A64_ATOMIC},      /* ldsmaxh w1, w2, [x3] */
    {0xf8215062, A64_ATOMIC},      /* ldsmin x1, x2, [x3] */
    {0xb8216062, A64_ATOMIC},      /* ldumax w1, w2, [x3] */
    {0xf8e17062, A64_ATOMIC},      /* lduminal x1, x2, [x3] */
    {0xb8218062, A64_ATOMIC},      /* swp w1, w2, [x3] */
    {0x38e18062, A64_ATOMIC},      /* swpalb w1, w2, [x3] */
    {0x08a17c62, A64_CAS},         /* casb w1, w2, [x3] */
    {0x48e1fc62, A64_CAS},         /* casalh w1, w2, [x3] */
    {0x88a17c62, A64_CAS},         /* cas w1, w2, [x3] */
    {0xc8ffffe2, A64_CAS},         /* casal xzr, x2, [sp] */
    {0x08227cc4, A64_CASP},        /* casp w2, w3, w4, w5, [x6] */
    {0x487effe0, A64_CASP},        /* caspal x30, xzr, x0, x1, [sp] */
    {0x19100041, A64_LDAPUR},      /* stlurb w1, [x2, #-256] */
    {0x194ff041, A64_LDAPUR},      /* ldapurb w1, [x2, #255] */
    {0x19800041, A64_LDAPUR},      /* ldapursb x1, [x2] */
    {0x19c00041, A64_LDAPUR},      /* ldapursb w1, [x2] */
    {0x59000041, A64_LDAPUR},      /* stlurh w1, [x2] */
    {0x59400041, A64_LDAPUR},      /* ldapurh w1, [x2] */
    {0x59800041, A64_LDAPUR},      /* ldapursh x1, [x2] */
    {0x59c00041, A64_LDAPUR},      /* ldapursh w1, [x2] */
    {0x99000041, A64_LDAPUR},      /* stlur w1, [x2] */
    {0x99400041, A64_LDAPUR},      /* ldapur w1, [x2] */
    {0x99800041, A64_LDAPUR},      /* ldapursw x1, [x2] */
    {0xd9000041, A64_LDAPUR},      /* stlur x1, [x2] */
    {0xd94083e1, A64_LDAPUR},      /* ldapur x1, [sp, #8] */
    {0xce020c20, A64_EOR3},        /* eor3 v0.16b, v1.16b, v2.16b, v3.16b */
    {0xce220c20, A64_BCAX},        /* bcax v0.16b, v1.16b, v2.16b, v3.16b */
    {0xce628c20, A64_RAX1},        /* rax1 v0.2d, v1.2d, v2.2d */
    {0xce82fc20, A64_XAR},         /* xar v0.2d, v1.2d, v2.2d, #63 */
    {0x2e829420, A64_DOT},         /* udot v0.2s, v1.8b, v2.8b */
    {0x4e829420, A64_DOT},         /* sdot v0.4s, v1.16b, v2.16b */
    {0x6fa2e820, A64_DOT_ELEMENT}, /* udot v0.4s, v1.16b, v2.4b[3] */
    {0x0fbfe020, A64_DOT_ELEMENT}, /* sdot v0.2s, v1.8b, v31.4b[1] */
    {0x2e428420, A64_RDM},         /* sqrdmlah v0.4h, v1.4h, v2.4h */
    {0x7fa2f020, A64_RDM},         /* sqrdmlsh s0, s1, v2.s[1] */
    {0x6e428420, A64_RDM},         /* sqrdmlah v0.8h, v1.8h, v2.8h */
    {0x2e9d8fdf, A64_RDM},         /* sqrdmlsh v31.2s, v30.2s, v29.2s */
    {0x7e428420, A64_RDM},         /* sqrdmlah h0, h1, h2 */
    {0x7e858c83, A64_RDM},         /* sqrdmlsh s3, s4, s5 */
    {0x6fa2d820, A64_RDM},         /* sqrdmlah v0.4s, v1.4s, v2.s[3] */
    {0x2f7ff820, A64_RDM},         /* sqrdmlsh v0.4h, v1.4h, v15.h[7] */
    {0x7f52d820, A64_RDM},         /* sqrdmlah h0, h1, v2.h[5] */
    {0x7f9ff820, A64_RDM},         /* sqrdmlsh s0, s1, v31.s[2] */
    {0x6ea2b420, A64_UNKNOWN},     /* sqrdmulh v0.4s, v1.4s, v2.4s */
    {0x0e629020, A64_UNKNOWN},     /* sqdmlal v0.4s, v1.4h, v2.4h */
    {0x2f524020, A64_UNKNOWN},     /* mls v0.4h, v1.4h, v2.h[1] */
    {0x1ee22820, A64_FP16},        /* fadd h0, h1, h2 */
    {0x4e420c20, A64_FP16},        /* fmla v0.8h, v1.8h, v2.8h */
    {0x4e22ec20, A64_FHM},         /* fmlal v0.4s, v1.4h, v2.4h */
    {0x6e82cc20, A64_FCMA},        /* fcmla v0.4s, v1.4s, v2.4s, #90 */
    {0x1e7e0020, A64_JSCVT},       /* fjcvtzs w0, d1 */
    {0x2e85dc83, A64_FCMA},        /* fcmla v3.2s, v4.2s, v5.2s, #270 */
    {0x6ec2d420, A64_FCMA},        /* fcmla v0.2d, v1.2d, v2.2d, #180 */
    {0x2e82e420, A64_FCMA},        /* fcadd v0.2s, v1.2s, v2.2s, #90 */
    {0x6eddf7df, A64_FCMA},        /* fcadd v31.2d, v30.2d, v29.2d, #270 */
    {0x6f823820, A64_FCMA},        /* fcmla v0.4s, v1.4s, v2.s[1], #90 */
    {0x2f621020, A64_FCMA},        /* fcmla v0.4h, v1.4h, v2.h[1], #0 */
    {0x6f625820, A64_FCMA},        /* fcmla v0.8h, v1.8h, v2.h[3], #180 */
    {0x6e42cc20, A64_FCMA},        /* fcmla v0.8h, v1.8h, v2.8h, #90 */
    {0x2e42e420, A64_FCMA},        /* fcadd v0.4h, v1.4h, v2.4h, #90 */
    {0x1e7e03ff, A64_JSCVT},       /* fjcvtzs wzr, d31 */
    {0x1e780020, A64_UNKNOWN},     /* fcvtzs w0, d1 */
    {0x9e7e0020, A64_UNKNOWN},     /* fjcvtzs has no X form */
    {0x1e3e0020, A64_UNKNOWN},     /* nor one from single precision */
    /* ARMv8.0 */
    {0x88dffc41, A64_UNKNOWN}, /* ldar w1, [x2] */
    {0x885ffc41, A64_UNKNOWN}, /* ldaxr w1, [x2] */
    {0x8801fc62, A64_UNKNOWN}, /* stlxr w1, w2, [x3] */
    {0xc87f0861, A64_UNKNOWN}, /* ldxp x1, x2, [x3] */
    {0xc8218c82, A64_UNKNOWN}, /* stlxp w1, x2, x3, [x4] */
    {0x38636841, A64_UNKNOWN}, /* ldrb w1, [x2, x3] */
    {0xb8404041, A64_UNKNOWN}, /* ldur w1, [x2, #4] */
    {0xb8804441, A64_UNKNOWN}, /* ldrsw x1, [x2], #4 */
    {0x1ee24020, A64_UNKNOWN}, /* fcvt s0, h1 */
    {0x6e221c20, A64_UNKNOWN}, /* eor v0.16b, v1.16b, v2.16b */
    {0x2e62c020, A64_UNKNOWN}, /* umull v0.4s, v1.4h, v2.4h */
    {0xd503201f, A64_UNKNOWN}, /* nop */
    /* Later features, encoded next to the ones above */
    {0xce420c20, A64_UNKNOWN}, /* sm3ss1 v0.4s, v1.4s, v2.4s, v3.4s */
    {0xce628020, A64_UNKNOWN}, /* sha512h q0, q1, v2.2d */
    {0x4e829c20, A64_UNKNOWN}, /* usdot v0.4s, v1.16b, v2.16b */
    {0x6e42fc20, A64_UNKNOWN}, /* bfdot v0.4s, v1.8h, v2.8h */
    {0xf83fd020, A64_UNKNOWN}, /* ld64b x0, [x1] */
    {0x1dc00820, A64_UNKNOWN}, /* ldapur q0, [x1] */
    {0x99800841, A64_UNKNOWN}, /* stlr w1, [x2, #-4]! */
    {0x19221061, A64_UNKNOWN}, /* ldclrp x1, x2, [x3] */
    /* Reserved */
    {0x3820e000, A64_UNKNOWN}, /* atomic operation 14 */
    {0x38219062, A64_UNKNOWN}, /* atomic operation 9 */
    {0x08237cc4, A64_UNKNOWN}, /* casp with an odd first register */
    {0x08227cc5, A64_UNKNOWN}, /* casp with an odd third register */
    {0x99c00041, A64_UNKNOWN}, /* ldapursw to W */
    {0xd9800041, A64_UNKNOWN}, /* sign extension of a doubleword */
    {0xd9c00041, A64_UNKNOWN},
    {0x2ec2d420, A64_UNKNOWN},            /* fcmla of .1d */
    {0x2e02c420, A64_UNKNOWN},            /* fcmla of bytes */
    {0x2ec2e420, A64_UNKNOWN},            /* fcadd of .1d */
    {0x2f821020, A64_UNKNOWN},            /* fcmla by element of .2s */
    {0x2f621820, A64_UNKNOWN},            /* fcmla by element of .4h with index 2 */
    {0x6fa21020, A64_UNKNOWN},            /* fcmla by element of .4s with L */
    {0x6fc21020, A64_UNKNOWN},            /* fcmla by element of doubles */
    {0x2e008400, A64_UNKNOWN}, /* sqrdmlah of bytes */
    {0x2ec28420, A64_UNKNOWN}, /* sqrdmlah of doublewords */
    {0x7e008400, A64_UNKNOWN},
    {0x2f00d000, A64_UNKNOWN}, /* by element, size 0 */
    {0x7fc0d000, A64_UNKNOWN}, /* by element, size 3 */
    {0x2e429420, A64_UNKNOWN}, /* udot of halfwords */
    {0x2fc2e020, A64_UNKNOWN}, /* udot by element, size 3 */
};

int main(void) {
  int failed = 0;

  for (unsigned i = 0; i < sizeof table / sizeof table[0]; i++) {
    enum a64_kind kind = a64_decode(table[i].insn);

    if (kind != table[i].kind) {
      printf("0x%08x: kind %d, expected %d\n", (unsigned)table[i].insn, (int)kind, (int)table[i].kind);
      failed++;
    }
  }

  /* All ldaprb, ldaprh and ldapr, with any Rs (bits 20 to 16). */
  for (uint32_t i = 0; i < 1u << 17; i++) {
    uint32_t insn = 0x38a0c000 | i >> 15 << 30 | (i >> 10 & 31) << 16 | (i & 1023);

    if (a64_decode(insn) != A64_LDAPR) {
      printf("0x%08x: not ldapr\n", (unsigned)insn);
      failed++;
    }
  }

  if (strcmp(a64_feature(A64_CASP), "LSE") || strcmp(a64_feature(A64_LDAPUR), "RCpc2") || *a64_feature(A64_UNKNOWN)) {
    printf("wrong names of the features\n");
    failed++;
  }

  return failed != 0;
}
