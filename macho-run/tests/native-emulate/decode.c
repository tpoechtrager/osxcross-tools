/* a64_decode (src/native-runner/insn-aarch64.h) with words that llvm-mc assembled. */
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
    {0x1ee04020, A64_FP16},        /* fmov h0, h1 */
    {0x1ee1c3df, A64_FP16},        /* fsqrt h31, h30 */
    {0x1ee44020, A64_FP16},        /* frintn h0, h1 */
    {0x1ee64020, A64_FP16},        /* frinta h0, h1 */
    {0x1ee74020, A64_FP16},        /* frintx h0, h1 */
    {0x1ee7c020, A64_FP16},        /* frinti h0, h1 */
    {0x1ee00020, A64_FP16},        /* fcvtns w0, h1 */
    {0x9ef90020, A64_FP16},        /* fcvtzu x0, h1 */
    {0x9ee40020, A64_FP16},        /* fcvtas x0, h1 */
    {0x1ee203e0, A64_FP16},        /* scvtf h0, wzr */
    {0x9ee30020, A64_FP16},        /* ucvtf h0, x1 */
    {0x1ee60020, A64_FP16},        /* fmov w0, h1 */
    {0x9ee70020, A64_FP16},        /* fmov h0, x1 */
    {0x1ec28020, A64_FP16},        /* scvtf h0, w1, #32 */
    {0x9ec30020, A64_FP16},        /* ucvtf h0, x1, #64 */
    {0x1ed8fc20, A64_FP16},        /* fcvtzs w0, h1, #1 */
    {0x9ed90020, A64_FP16},        /* fcvtzu x0, h1, #64 */
    {0x1ee12000, A64_FP16},        /* fcmp h0, h1 */
    {0x1ee02018, A64_FP16},        /* fcmpe h0, #0.0 */
    {0x1ee12008, A64_FP16},        /* fcmp h0, #0.0 with Rm 1, which is ignored */
    {0x1eee1000, A64_FP16},        /* fmov h0, #1.0 */
    {0x1ee1141f, A64_FP16},        /* fccmpe h0, h1, #15, ne */
    {0x1ee21820, A64_FP16},        /* fdiv h0, h1, h2 */
    {0x1ee28820, A64_FP16},        /* fnmul h0, h1, h2 */
    {0x1ee20c20, A64_FP16},        /* fcsel h0, h1, h2, eq */
    {0x1fe28c20, A64_FP16},        /* fnmsub h0, h1, h2, h3 */
    {0x6ec20420, A64_FP16},        /* fminnmp v0.8h, v1.8h, v2.8h */
    {0x0ec20c20, A64_FP16},        /* fmls v0.4h, v1.4h, v2.4h */
    {0x6ec21420, A64_FP16},        /* fabd v0.8h, v1.8h, v2.8h */
    {0x2e421c20, A64_FP16},        /* fmul v0.4h, v1.4h, v2.4h */
    {0x0e422420, A64_FP16},        /* fcmeq v0.4h, v1.4h, v2.4h */
    {0x2ec22c20, A64_FP16},        /* facgt v0.4h, v1.4h, v2.4h */
    {0x4ec23c20, A64_FP16},        /* frsqrts v0.8h, v1.8h, v2.8h */
    {0x6e423c20, A64_FP16},        /* fdiv v0.8h, v1.8h, v2.8h */
    {0x5e421c20, A64_FP16},        /* fmulx h0, h1, h2 */
    {0x5e423c20, A64_FP16},        /* frecps h0, h1, h2 */
    {0x7e422c20, A64_FP16},        /* facge h0, h1, h2 */
    {0x7ec21420, A64_FP16},        /* fabd h0, h1, h2 */
    {0x6ef8d820, A64_FP16},        /* fcmle v0.8h, v1.8h, #0.0 */
    {0x5ef8e820, A64_FP16},        /* fcmlt h0, h1, #0.0 */
    {0x2ef8f820, A64_FP16},        /* fneg v0.4h, v1.4h */
    {0x0ef98820, A64_FP16},        /* frintp v0.4h, v1.4h */
    {0x2e798820, A64_FP16},        /* frinta v0.4h, v1.4h */
    {0x6ef99820, A64_FP16},        /* frinti v0.8h, v1.8h */
    {0x0e79b820, A64_FP16},        /* fcvtms v0.4h, v1.4h */
    {0x7e79c820, A64_FP16},        /* fcvtau h0, h1 */
    {0x7e79d820, A64_FP16},        /* ucvtf h0, h1 */
    {0x6ef9d820, A64_FP16},        /* frsqrte v0.8h, v1.8h */
    {0x6ef9f820, A64_FP16},        /* fsqrt v0.8h, v1.8h */
    {0x5ef9f820, A64_FP16},        /* frecpx h0, h1 */
    {0x0eb0c820, A64_FP16},        /* fminnmv h0, v1.4h */
    {0x4e30f820, A64_FP16},        /* fmaxv h0, v1.8h */
    {0x5e30d820, A64_FP16},        /* faddp h0, v1.2h */
    {0x5eb0f820, A64_FP16},        /* fminp h0, v1.2h */
    {0x0f3f1820, A64_FP16},        /* fmla v0.4h, v1.4h, v15.h[7] */
    {0x7f329020, A64_FP16},        /* fmulx h0, h1, v2.h[3] */
    {0x4f04fc00, A64_FP16},        /* fmov v0.8h, #-2.0 */
    {0x0f10e420, A64_FP16},        /* scvtf v0.4h, v1.4h, #16 */
    {0x7f1ffc20, A64_FP16},        /* fcvtzu h0, h1, #1 */
    {0x4e22ec20, A64_FHM},         /* fmlal v0.4s, v1.4h, v2.4h */
    {0x0ea2ec20, A64_FHM},         /* fmlsl v0.2s, v1.2h, v2.2h */
    {0x6e22cc20, A64_FHM},         /* fmlal2 v0.4s, v1.4h, v2.4h */
    {0x4fbf4820, A64_FHM},         /* fmlsl v0.4s, v1.4h, v15.h[7] */
    {0x2f828020, A64_FHM},         /* fmlal2 v0.2s, v1.2h, v2.h[0] */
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
    {0x1e23c020, A64_UNKNOWN}, /* fcvt h0, s1 */
    {0x1e63c020, A64_UNKNOWN}, /* fcvt h0, d1 */
    {0x0e216820, A64_UNKNOWN}, /* fcvtn v0.4h, v1.4s */
    {0x4e217820, A64_UNKNOWN}, /* fcvtl2 v0.4s, v1.8h */
    {0x1e380020, A64_UNKNOWN}, /* fcvtzs w0, s1 */
    {0x4e22d420, A64_UNKNOWN}, /* fadd v0.4s, v1.4s, v2.4s */
    {0x7e30c820, A64_UNKNOWN}, /* fmaxnmp s0, v1.2s */
    {0x4fa21820, A64_UNKNOWN}, /* fmla v0.4s, v1.4s, v2.s[3] */
    {0x4f30e420, A64_UNKNOWN}, /* scvtf v0.4s, v1.4s, #16 */
    {0x4f03f600, A64_UNKNOWN}, /* fmov v0.4s, #1.0 */
    /* Later features, encoded next to the ones above */
    {0xce420c20, A64_UNKNOWN}, /* sm3ss1 v0.4s, v1.4s, v2.4s, v3.4s */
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
    {0x1ec24020, A64_UNKNOWN}, /* scvtf h0, w1 with 48 fractional bits */
    {0x1ed04020, A64_UNKNOWN}, /* conversion with fixed point, rmode 2 */
    {0x1eea0020, A64_UNKNOWN}, /* scvtf with rmode 1 */
    {0x1ee26020, A64_UNKNOWN}, /* fcmp with op 1 */
    {0x1ee01020, A64_UNKNOWN}, /* fmov of an immediate with Rn 1 */
    {0x1ee3c020, A64_UNKNOWN}, /* scalar operation 7 with one operand */
    {0x1ee29820, A64_UNKNOWN}, /* scalar operation 9 with two operands */
    {0x0e422c20, A64_UNKNOWN}, /* three vectors, opcode 5 without U */
    {0x2e420c20, A64_UNKNOWN}, /* the same, opcode 1 with U */
    {0x5e421420, A64_UNKNOWN}, /* fadd as a scalar of the vector instructions */
    {0x2ef98820, A64_UNKNOWN}, /* two vectors, opcode 0x18 with U and bit 23 */
    {0x5ef8f820, A64_UNKNOWN}, /* fabs as a scalar of the vector instructions */
    {0x0e30d820, A64_UNKNOWN}, /* faddv */
    {0x2f021020, A64_UNKNOWN}, /* fmla by element with U */
    {0x0f08e420, A64_UNKNOWN}, /* scvtf of bytes */
    {0x0e62ec20, A64_UNKNOWN}, /* fmlal, size 1 */
    {0x0fc20020, A64_UNKNOWN}, /* fmlal by element, size 3 */
    /* The features of the Apple M1 besides those above, and the encodings next to them */
    {0x4e284841, A64_AES}, /* aese v1.16b, v2.16b */
    {0x4e285883, A64_AES}, /* aesd v3.16b, v4.16b */
    {0x4e286841, A64_AES}, /* aesmc v1.16b, v2.16b */
    {0x4e287bdf, A64_AES}, /* aesimc v31.16b, v30.16b */
    {0x0ee2e020, A64_PMULL}, /* pmull v0.1q, v1.1d, v2.1d */
    {0x4ee2e020, A64_PMULL}, /* pmull2 v0.1q, v1.2d, v2.2d */
    {0x5e020020, A64_SHA1}, /* sha1c q0, s1, v2.4s */
    {0x5e021020, A64_SHA1}, /* sha1p q0, s1, v2.4s */
    {0x5e022020, A64_SHA1}, /* sha1m q0, s1, v2.4s */
    {0x5e023020, A64_SHA1}, /* sha1su0 v0.4s, v1.4s, v2.4s */
    {0x5e280820, A64_SHA1}, /* sha1h s0, s1 */
    {0x5e281820, A64_SHA1}, /* sha1su1 v0.4s, v1.4s */
    {0x5e024020, A64_SHA256}, /* sha256h q0, q1, v2.4s */
    {0x5e025020, A64_SHA256}, /* sha256h2 q0, q1, v2.4s */
    {0x5e282820, A64_SHA256}, /* sha256su0 v0.4s, v1.4s */
    {0x5e026020, A64_SHA256}, /* sha256su1 v0.4s, v1.4s, v2.4s */
    {0xce628020, A64_SHA512}, /* sha512h q0, q1, v2.2d */
    {0xce628420, A64_SHA512}, /* sha512h2 q0, q1, v2.2d */
    {0xcec08020, A64_SHA512}, /* sha512su0 v0.2d, v1.2d */
    {0xce628820, A64_SHA512}, /* sha512su1 v0.2d, v1.2d, v2.2d */
    {0x1ac24020, A64_CRC32}, /* crc32b w0, w1, w2 */
    {0x1ac24420, A64_CRC32}, /* crc32h w0, w1, w2 */
    {0x1ac24820, A64_CRC32}, /* crc32w w0, w1, w2 */
    {0x9ac24c20, A64_CRC32}, /* crc32x w0, w1, x2 */
    {0x1ac25020, A64_CRC32}, /* crc32cb w0, w1, w2 */
    {0x1ac25420, A64_CRC32}, /* crc32ch w0, w1, w2 */
    {0x1ac25820, A64_CRC32}, /* crc32cw w0, w1, w2 */
    {0x9add5ffe, A64_CRC32}, /* crc32cx w30, wzr, x29 */
    {0x1e284020, A64_FRINTTS}, /* frint32z s0, s1 */
    {0x1e28c020, A64_FRINTTS}, /* frint32x s0, s1 */
    {0x1e294020, A64_FRINTTS}, /* frint64z s0, s1 */
    {0x1e29c020, A64_FRINTTS}, /* frint64x s0, s1 */
    {0x1e684020, A64_FRINTTS}, /* frint32z d0, d1 */
    {0x1e69c020, A64_FRINTTS}, /* frint64x d0, d1 */
    {0x0e21e820, A64_FRINTTS}, /* frint32z v0.2s, v1.2s */
    {0x6e21e820, A64_FRINTTS}, /* frint32x v0.4s, v1.4s */
    {0x4e61f820, A64_FRINTTS}, /* frint64z v0.2d, v1.2d */
    {0x6e61f820, A64_FRINTTS}, /* frint64x v0.2d, v1.2d */
    {0x4e21f820, A64_FRINTTS}, /* frint64z v0.4s, v1.4s */
    {0x6e61e820, A64_FRINTTS}, /* frint32x v0.2d, v1.2d */
    {0xd500401f, A64_FLAGM}, /* cfinv */
    {0xba1f842f, A64_FLAGM}, /* rmif x1, #63, #15 */
    {0xba0007e0, A64_FLAGM}, /* rmif xzr, #0, #0 */
    {0x3a00082d, A64_FLAGM}, /* setf8 w1 */
    {0x3a004bed, A64_FLAGM}, /* setf16 wzr */
    {0xd500405f, A64_FLAGM2}, /* axflag */
    {0xd500403f, A64_FLAGM2}, /* xaflag */
    {0xd50330ff, A64_SB}, /* sb */
    {0xd503405f, A64_DIT}, /* msr dit, #0 */
    {0xd503415f, A64_DIT}, /* msr dit, #1 */
    {0xd51b42a3, A64_DIT}, /* msr dit, x3 */
    {0xd53b42a3, A64_DIT}, /* mrs x3, dit */
    {0xd503403f, A64_SSBS}, /* msr ssbs, #0 */
    {0xd503413f, A64_SSBS}, /* msr ssbs, #1 */
    {0xd51b42df, A64_SSBS}, /* msr ssbs, xzr */
    {0xd53b42de, A64_SSBS}, /* mrs x30, ssbs */
    {0xd50b7c21, A64_DPB}, /* dc cvap, x1 */
    {0xd50b7d3f, A64_DPB2}, /* dc cvadp, xzr */
    {0xd50b7381, A64_SPECRES}, /* cfp rctx, x1 */
    {0xd50b73a2, A64_SPECRES}, /* dvp rctx, x2 */
    {0xd50b73e3, A64_SPECRES}, /* cpp rctx, x3 */
    {0x089f7c41, A64_LOR}, /* stllrb w1, [x2] */
    {0x489f7c41, A64_LOR}, /* stllrh w1, [x2] */
    {0x889f7c41, A64_LOR}, /* stllr w1, [x2] */
    {0xc89f7fe1, A64_LOR}, /* stllr x1, [sp] */
    {0x08df7c41, A64_LOR}, /* ldlarb w1, [x2] */
    {0x48df7c41, A64_LOR}, /* ldlarh w1, [x2] */
    {0x88df7c41, A64_LOR}, /* ldlar w1, [x2] */
    {0xc8df7fe1, A64_LOR}, /* ldlar x1, [sp] */
    {0xd65f0bff, A64_PAUTH_BRANCH}, /* retaa */
    {0xd65f0fff, A64_PAUTH_BRANCH}, /* retab */
    {0xd61f083f, A64_PAUTH_BRANCH}, /* braaz x1 */
    {0xd61f0c5f, A64_PAUTH_BRANCH}, /* brabz x2 */
    {0xd63f087f, A64_PAUTH_BRANCH}, /* blraaz x3 */
    {0xd63f0fdf, A64_PAUTH_BRANCH}, /* blrabz x30 */
    {0xd71f0822, A64_PAUTH_BRANCH}, /* braa x1, x2 */
    {0xd71f0c3f, A64_PAUTH_BRANCH}, /* brab x1, sp */
    {0xd73f0822, A64_PAUTH_BRANCH}, /* blraa x1, x2 */
    {0xd73f0fdf, A64_PAUTH_BRANCH}, /* blrab x30, sp */
    {0xf8200441, A64_PAUTH_LOAD}, /* ldraa x1, [x2] */
    {0xf8e007e1, A64_PAUTH_LOAD}, /* ldrab x1, [sp, #-4096] */
    {0xf83ffc41, A64_PAUTH_LOAD}, /* ldraa x1, [x2, #4088]! */
    {0xdac10041, A64_PAUTH_DATA}, /* pacia x1, x2 */
    {0xdac10441, A64_PAUTH_DATA}, /* pacib x1, x2 */
    {0xdac10be1, A64_PAUTH_DATA}, /* pacda x1, sp */
    {0xdac10c41, A64_PAUTH_DATA}, /* pacdb x1, x2 */
    {0xdac11041, A64_PAUTH_DATA}, /* autia x1, x2 */
    {0xdac11441, A64_PAUTH_DATA}, /* autib x1, x2 */
    {0xdac11841, A64_PAUTH_DATA}, /* autda x1, x2 */
    {0xdac11c41, A64_PAUTH_DATA}, /* autdb x1, x2 */
    {0xdac123e1, A64_PAUTH_DATA}, /* paciza x1 */
    {0xdac127e1, A64_PAUTH_DATA}, /* pacizb x1 */
    {0xdac12be1, A64_PAUTH_DATA}, /* pacdza x1 */
    {0xdac12fe1, A64_PAUTH_DATA}, /* pacdzb x1 */
    {0xdac133e1, A64_PAUTH_DATA}, /* autiza x1 */
    {0xdac137e1, A64_PAUTH_DATA}, /* autizb x1 */
    {0xdac13be1, A64_PAUTH_DATA}, /* autdza x1 */
    {0xdac13fe1, A64_PAUTH_DATA}, /* autdzb x1 */
    {0xdac143e1, A64_PAUTH_DATA}, /* xpaci x1 */
    {0xdac147ff, A64_PAUTH_DATA}, /* xpacd xzr */
    {0x9adf3041, A64_PACGA}, /* pacga x1, x2, sp */
    {0x0e284800, A64_UNKNOWN}, /* aese with Q 0 */
    {0x4e684800, A64_UNKNOWN}, /* aese with size 1 */
    {0x4e288800, A64_UNKNOWN}, /* two registers, opcode 8 */
    {0x6e284800, A64_UNKNOWN}, /* aese with U */
    {0x0e62e000, A64_UNKNOWN}, /* pmull of halfwords */
    {0x0ea2e000, A64_UNKNOWN}, /* pmull of words */
    {0x2ee2e000, A64_UNKNOWN}, /* pmull with U */
    {0x5e007000, A64_UNKNOWN}, /* three-register SHA, opcode 7 */
    {0x5e800000, A64_UNKNOWN}, /* sha1c with size 2 */
    {0x7e000000, A64_UNKNOWN}, /* sha1c with U */
    {0x5e283800, A64_UNKNOWN}, /* two-register SHA, opcode 3 */
    {0x5e680800, A64_UNKNOWN}, /* sha1h with size 1 */
    {0xcec08400, A64_UNKNOWN}, /* sm4e */
    {0xce60c000, A64_UNKNOWN}, /* sm3partw1 */
    {0x1ac04c00, A64_UNKNOWN}, /* crc32x with W */
    {0x9ac04000, A64_UNKNOWN}, /* crc32b with X */
    {0x1ac06000, A64_UNKNOWN}, /* two sources, opcode 24 */
    {0x1ea84000, A64_UNKNOWN}, /* frint32z of type 2 */
    {0x1ee84000, A64_UNKNOWN}, /* frint32z of halfwords */
    {0x0e61e800, A64_UNKNOWN}, /* frint32z of .1d */
    {0xd500411f, A64_UNKNOWN}, /* cfinv with an immediate */
    {0xba000410, A64_UNKNOWN}, /* rmif with o2 */
    {0xba00080d, A64_UNKNOWN}, /* setf8 of X */
    {0x3a00080c, A64_UNKNOWN}, /* setf8 with another mask */
    {0xd50331ff, A64_UNKNOWN}, /* sb with CRm 1 */
    {0xd503425f, A64_UNKNOWN}, /* msr dit, #2 */
    {0xd503423f, A64_UNKNOWN}, /* msr ssbs, #2 */
    {0xd51b4280, A64_UNKNOWN}, /* msr s3_3_c4_c2_4 */
    {0xd51b42e0, A64_UNKNOWN}, /* msr tco */
    {0xd50b7a21, A64_UNKNOWN}, /* dc cvac */
    {0xd50b7c61, A64_UNKNOWN}, /* dc cgvap */
    {0xd50b7e21, A64_UNKNOWN}, /* dc civac */
    {0xd50b73c1, A64_UNKNOWN}, /* cosp rctx */
    {0x08807c41, A64_UNKNOWN}, /* stllr with Rs 0 */
    {0x089f0041, A64_UNKNOWN}, /* stllr with Rt2 0 */
    {0x089ffc41, A64_UNKNOWN}, /* stlrb */
    {0x08dffc41, A64_UNKNOWN}, /* ldarb */
    {0xd69f0bff, A64_UNKNOWN}, /* eretaa */
    {0xd65f03c0, A64_UNKNOWN}, /* ret */
    {0xd61f0020, A64_UNKNOWN}, /* br x1 */
    {0xd71f0000, A64_UNKNOWN}, /* braa without the key */
    {0xd65f0be0, A64_UNKNOWN}, /* retaa with Rm 0 */
    {0xd503233f, A64_UNKNOWN}, /* paciasp */
    {0xdac12000, A64_UNKNOWN}, /* paciza with Rn 0 */
    {0xdac14800, A64_UNKNOWN}, /* one source of PAuth, opcode 18 */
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
