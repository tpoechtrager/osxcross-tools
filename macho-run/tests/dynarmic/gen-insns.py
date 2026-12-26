#!/usr/bin/env python3
"""Writes arm64 test code for insns.c: every instruction of a list on its own, and random sequences of them.

usage: gen-insns.py OUTPUT.S [SEED [SEQUENCES]]

A function gets its operands in q0-q7 and x0-x7 and changes only those and the flags. The table `insns` has the name,
the function and the needed CPU features (0: Armv8.0) of each."""
import random
import re
import sys

V80, LSE, RDM, FP16, DOT, FHM, SHA3, FCMA, JSCVT, CRYPTO = 0, 1, 2, 4, 8, 16, 32, 64, 128, 256
# Only run on their own: one side is known to be wrong or not to have them, see known() in run.sh.
ALONE = re.compile(r"sqdml[as]l|lds(max|min)")

L = []  # (text, feature); {d} {n} {m} {a}: register numbers


def add(text, feature=V80):
    L.append((text, feature))


# Scalar floating point.
for r in "sd":
    for op in "fadd fsub fmul fdiv fmax fmin fmaxnm fminnm fnmul fmulx fabd frecps frsqrts".split():
        add(f"{op} {r}{{d}}, {r}{{n}}, {r}{{m}}")
    for op in "fmadd fmsub fnmadd fnmsub".split():
        add(f"{op} {r}{{d}}, {r}{{n}}, {r}{{m}}, {r}{{a}}")
    for op in "fsqrt fabs fneg fmov frintn frintp frintm frintz frinta frintx frinti frecpe frsqrte frecpx".split():
        add(f"{op} {r}{{d}}, {r}{{n}}")
    for op in "fcvtns fcvtnu fcvtps fcvtpu fcvtms fcvtmu fcvtzs fcvtzu fcvtas fcvtau".split():
        for g in "wx":
            add(f"{op} {g}{{d}}, {r}{{n}}")
        add(f"{op} {r}{{d}}, {r}{{n}}")
    for op in "scvtf ucvtf".split():
        for g in "wx":
            add(f"{op} {r}{{d}}, {g}{{n}}")
            add(f"{op} {r}{{d}}, {g}{{n}}, #7")
        add(f"{op} {r}{{d}}, {r}{{n}}")
        add(f"{op} {r}{{d}}, {r}{{n}}, #5")
    for op in "fcvtzs fcvtzu".split():
        add(f"{op} w{{d}}, {r}{{n}}, #9")
        add(f"{op} x{{d}}, {r}{{n}}, #33")
        add(f"{op} {r}{{d}}, {r}{{n}}, #12")
    for op in "fcmeq fcmge fcmgt facge facgt".split():
        add(f"{op} {r}{{d}}, {r}{{n}}, {r}{{m}}")
    for op in "fcmeq fcmge fcmgt fcmle fcmlt".split():
        add(f"{op} {r}{{d}}, {r}{{n}}, #0.0")
    add(f"fcmp {r}{{n}}, {r}{{m}}")
    add(f"fcmpe {r}{{n}}, {r}{{m}}")
    add(f"fcmp {r}{{n}}, #0.0")
    add(f"fccmp {r}{{n}}, {r}{{m}}, #5, ge")
    add(f"fcsel {r}{{d}}, {r}{{n}}, {r}{{m}}, mi")
for t in ("s{d}, d{n}", "d{d}, s{n}", "h{d}, s{n}", "h{d}, d{n}", "s{d}, h{n}", "d{d}, h{n}"):
    add("fcvt " + t)
add("fcvtxn s{d}, d{n}")
for g, r in (("w", "s"), ("x", "d")):
    add(f"fmov {g}{{d}}, {r}{{n}}")
    add(f"fmov {r}{{d}}, {g}{{n}}")
add("fjcvtzs w{d}, d{n}", JSCVT)

# Vector floating point.
for t, f in (("2s", V80), ("4s", V80), ("2d", V80), ("4h", FP16), ("8h", FP16)):
    for op in """fadd fsub fmul fdiv fmax fmin fmaxnm fminnm fmulx fabd frecps frsqrts fmla fmls fcmeq fcmge fcmgt facge
                 facgt faddp fmaxp fminp fmaxnmp fminnmp""".split():
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}", f)
    for op in """fsqrt fabs fneg frintn frintp frintm frintz frinta frintx frinti frecpe frsqrte fcvtns fcvtnu fcvtps fcvtpu
                 fcvtms fcvtmu fcvtzs fcvtzu fcvtas fcvtau scvtf ucvtf""".split():
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}", f)
    for op in "fcvtzs fcvtzu scvtf ucvtf".split():
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, #6", f)
    for op in "fcmeq fcmge fcmgt fcmle fcmlt".split():
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, #0.0", f)
    e = t[-1]
    for op in "fmla fmls fmul fmulx".split():
        # The index form with half precision can only name v0 to v15, which the tests keep to.
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{e}[1]", f)
    if t in ("4s", "8h", "4h"):
        for op in "fmaxv fminv fmaxnmv fminnmv".split():
            add(f"{op} {e}{{d}}, v{{n}}.{t}", f)
    if t in ("2s", "4s", "2d"):
        add(f"fcadd v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}, #90", FCMA)
        add(f"fcmla v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}, #180", FCMA)
for op in "fadd fsub fmul fdiv fmax fmin fmaxnm fminnm fnmul".split():
    add(f"{op} h{{d}}, h{{n}}, h{{m}}", FP16)
for op in "fmadd fnmsub".split():
    add(f"{op} h{{d}}, h{{n}}, h{{m}}, h{{a}}", FP16)
for op in "fsqrt frintx frinta frecpe frsqrte".split():
    add(f"{op} h{{d}}, h{{n}}", FP16)
add("fcvtzs w{d}, h{n}", FP16)
add("scvtf h{d}, x{n}", FP16)
add("fcmp h{n}, h{m}", FP16)
for op in "faddp fmaxp fminp fmaxnmp fminnmp".split():
    add(f"{op} s{{d}}, v{{n}}.2s")
    add(f"{op} d{{d}}, v{{n}}.2d")
for t in ("fcvtl v{d}.4s, v{n}.4h", "fcvtl2 v{d}.4s, v{n}.8h", "fcvtl v{d}.2d, v{n}.2s", "fcvtn v{d}.4h, v{n}.4s",
          "fcvtn2 v{d}.8h, v{n}.4s", "fcvtn v{d}.2s, v{n}.2d", "fcvtn2 v{d}.4s, v{n}.2d", "fcvtxn v{d}.2s, v{n}.2d",
          "fcvtxn2 v{d}.4s, v{n}.2d", "fmla s{d}, s{n}, v{m}.s[2]", "fmls d{d}, d{n}, v{m}.d[1]",
          "fmulx s{d}, s{n}, v{m}.s[3]", "urecpe v{d}.4s, v{n}.4s", "ursqrte v{d}.4s, v{n}.4s"):
    add(t)
for op in "fmlal fmlal2 fmlsl fmlsl2".split():
    add(f"{op} v{{d}}.4s, v{{n}}.4h, v{{m}}.4h", FHM)

# Vector integers.
FULL = ("8b", "16b", "4h", "8h", "2s", "4s", "2d")
for op in """add sub cmeq cmge cmgt cmhi cmhs cmtst sqadd uqadd sqsub uqsub sshl ushl srshl urshl sqshl uqshl sqrshl uqrshl
             addp""".split():
    for t in FULL:
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}")
for op in "mul mla mls smax smin umax umin smaxp sminp umaxp uminp sabd uabd saba uaba shadd uhadd srhadd urhadd shsub uhsub".split():
    for t in FULL[:-1]:
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}")
for op in "sqdmulh sqrdmulh".split():
    for t in ("4h", "8h", "2s", "4s"):
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}")
for op in "sqrdmlah sqrdmlsh".split():
    for t in ("4h", "8h", "2s", "4s"):
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}", RDM)
for op in "zip1 zip2 uzp1 uzp2 trn1 trn2".split():
    for t in FULL:
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, v{{m}}.{t}")
for op in "and orr eor bic orn bsl bit bif pmul".split():
    add(f"{op} v{{d}}.16b, v{{n}}.16b, v{{m}}.16b")
for op in "abs neg sqabs sqneg suqadd usqadd".split():
    for t in FULL:
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}")
for op in "cls clz".split():
    for t in FULL[:-1]:
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}")
for t in ("cnt v{d}.16b, v{n}.16b", "not v{d}.8b, v{n}.8b", "rbit v{d}.16b, v{n}.16b", "rev64 v{d}.8h, v{n}.8h",
          "rev32 v{d}.16b, v{n}.16b", "rev16 v{d}.8b, v{n}.8b", "ext v{d}.16b, v{n}.16b, v{m}.16b, #5",
          "tbl v{d}.16b, {{v2.16b, v3.16b}}, v{m}.16b", "tbx v{d}.16b, {{v2.16b, v3.16b, v4.16b}}, v{m}.16b",
          "tbl v{d}.8b, {{v{n}.16b}}, v{m}.8b", "dup v{d}.8h, w{n}", "dup v{d}.4s, v{n}.s[3]", "ins v{d}.b[7], w{n}",
          "ins v{d}.h[2], v{n}.h[5]", "umov w{d}, v{n}.b[9]", "smov x{d}, v{n}.h[3]"):
    add(t)
for w, n in (("8h", "8b"), ("4s", "4h"), ("2d", "2s")):
    for op in "saddl uaddl ssubl usubl smull umull smlal umlal smlsl umlsl sabdl uabdl sabal uabal".split():
        add(f"{op} v{{d}}.{w}, v{{n}}.{n}, v{{m}}.{n}")
    for op in "saddw uaddw ssubw usubw".split():
        add(f"{op} v{{d}}.{w}, v{{n}}.{w}, v{{m}}.{n}")
    for op in "addhn subhn raddhn rsubhn".split():
        add(f"{op} v{{d}}.{n}, v{{n}}.{w}, v{{m}}.{w}")
    for op in "xtn sqxtn uqxtn sqxtun".split():
        add(f"{op} v{{d}}.{n}, v{{n}}.{w}")
    for op in "shrn rshrn sqshrn uqshrn sqrshrn uqrshrn sqshrun sqrshrun".split():
        add(f"{op} v{{d}}.{n}, v{{n}}.{w}, #3")
    for op in "sshll ushll".split():
        add(f"{op} v{{d}}.{w}, v{{n}}.{n}, #4")
    for op in "saddlp uaddlp sadalp uadalp".split():
        add(f"{op} v{{d}}.{w[0] if w != '2d' else '2'}{w[1]}, v{{n}}.{dict(s='8h', h='16b', d='4s')[w[1]]}")
for w, n in (("4s", "4h"), ("2d", "2s")):
    for op in "sqdmull sqdmlal sqdmlsl".split():
        add(f"{op} v{{d}}.{w}, v{{n}}.{n}, v{{m}}.{n}")
        add(f"{op} v{{d}}.{w}, v{{n}}.{n}, v{{m}}.{n[-1]}[1]")
for t, s in (("8b", 5), ("16b", 7), ("8h", 9), ("4s", 21), ("2d", 40)):
    for op in "sshr ushr srshr urshr ssra usra srsra ursra shl sqshl uqshl sqshlu sli sri".split():
        add(f"{op} v{{d}}.{t}, v{{n}}.{t}, #{s}")
for t, e in (("8b", "b"), ("16b", "b"), ("4h", "h"), ("8h", "h"), ("4s", "s")):
    for op in "addv smaxv sminv umaxv uminv".split():
        add(f"{op} {e}{{d}}, v{{n}}.{t}")
    for op in "saddlv uaddlv".split():
        add(f"{op} {dict(b='h', h='s', s='d')[e]}{{d}}, v{{n}}.{t}")
add("pmull v{d}.8h, v{n}.8b, v{m}.8b")
add("pmull v{d}.1q, v{n}.1d, v{m}.1d", CRYPTO)
add("pmull2 v{d}.1q, v{n}.2d, v{m}.2d", CRYPTO)
for op in "aese aesd aesmc aesimc".split():
    add(f"{op} v{{d}}.16b, v{{n}}.16b", CRYPTO)
for op in "sha1c sha1p sha1m".split():
    add(f"{op} q{{d}}, s{{n}}, v{{m}}.4s", CRYPTO)
for t in ("sha1h s{d}, s{n}", "sha1su0 v{d}.4s, v{n}.4s, v{m}.4s", "sha1su1 v{d}.4s, v{n}.4s", "sha256h q{d}, q{n}, v{m}.4s",
          "sha256h2 q{d}, q{n}, v{m}.4s", "sha256su0 v{d}.4s, v{n}.4s", "sha256su1 v{d}.4s, v{n}.4s, v{m}.4s"):
    add(t, CRYPTO)
for t in ("sha512h q{d}, q{n}, v{m}.2d", "sha512h2 q{d}, q{n}, v{m}.2d", "sha512su0 v{d}.2d, v{n}.2d",
          "sha512su1 v{d}.2d, v{n}.2d, v{m}.2d", "eor3 v{d}.16b, v{n}.16b, v{m}.16b, v{a}.16b",
          "bcax v{d}.16b, v{n}.16b, v{m}.16b, v{a}.16b", "rax1 v{d}.2d, v{n}.2d, v{m}.2d", "xar v{d}.2d, v{n}.2d, v{m}.2d, #13"):
    add(t, SHA3)
for op in "sdot udot".split():
    add(f"{op} v{{d}}.4s, v{{n}}.16b, v{{m}}.16b", DOT)
    add(f"{op} v{{d}}.2s, v{{n}}.8b, v{{m}}.4b[2]", DOT)

# Integers and flags.
for g in "wx":
    for op in "adds subs ands bics add sub and orr eor orn eon adc adcs sbc sbcs mul mneg udiv sdiv lslv lsrv asrv rorv".split():
        add(f"{op} {g}{{d}}, {g}{{n}}, {g}{{m}}")
    for op in "adds subs ands eor".split():
        for sh in "lsl lsr asr".split():
            add(f"{op} {g}{{d}}, {g}{{n}}, {g}{{m}}, {sh} #{11 if g == 'w' else 37}")
    for op in "rbit rev rev16 clz cls".split():
        add(f"{op} {g}{{d}}, {g}{{n}}")
    for op in "madd msub".split():
        add(f"{op} {g}{{d}}, {g}{{n}}, {g}{{m}}, {g}{{a}}")
    for c in "eq cs mi vs hi ge gt".split():
        add(f"csel {g}{{d}}, {g}{{n}}, {g}{{m}}, {c}")
        add(f"csneg {g}{{d}}, {g}{{n}}, {g}{{m}}, {c}")
        add(f"ccmp {g}{{n}}, {g}{{m}}, #9, {c}")
        add(f"ccmn {g}{{n}}, #13, #6, {c}")
    add(f"extr {g}{{d}}, {g}{{n}}, {g}{{m}}, #13")
    add(f"sbfm {g}{{d}}, {g}{{n}}, #5, #17")
    add(f"ubfm {g}{{d}}, {g}{{n}}, #21, #9")
    add(f"bfm {g}{{d}}, {g}{{n}}, #7, #19")
    add(f"adds {g}{{d}}, {g}{{n}}, #2047")
    add(f"subs {g}{{d}}, {g}{{n}}, #1, lsl #12")
    add(f"tst {g}{{n}}, #0xff00ff00" if g == "w" else "tst x{n}, #0xff00ff00ff00ff00")
for op in "smulh umulh".split():
    add(f"{op} x{{d}}, x{{n}}, x{{m}}")
for op in "smaddl umaddl smsubl umsubl".split():
    add(f"{op} x{{d}}, w{{n}}, w{{m}}, x{{a}}")
add("subs x{d}, x{n}, w{m}, sxtb #2")
add("adds x{d}, x{n}, w{m}, uxth #3")
for t, g in (("b", "w"), ("h", "w"), ("w", "w"), ("x", "x")):
    add(f"crc32{t} w{{d}}, w{{n}}, {g}{{m}}")
    add(f"crc32c{t} w{{d}}, w{{n}}, {g}{{m}}")

# Memory: x8 points to 64 bytes that belong to the state.
MEM = []
for op in "ldadd ldclr ldeor ldset ldsmax ldsmin ldumax ldumin swp".split():
    for s, g in (("b", "w"), ("h", "w"), ("", "w"), ("", "x")):
        for o in ("", "al"):
            MEM.append((f"{op}{o}{s} {g}{{n}}, {g}{{d}}, [x8]", LSE))
for s, g in (("b", "w"), ("h", "w"), ("", "w"), ("", "x")):
    MEM.append((f"cas{s} {g}{{d}}, {g}{{n}}, [x8]", LSE))
    MEM.append((f"ldr{s} {g}{{d}}, [x8]\ncasal{s} {g}{{d}}, {g}{{n}}, [x8]", LSE))
    MEM.append((f"ldaxr{s} {g}{{d}}, [x8]\nstlxr{s} w9, {g}{{n}}, [x8]\nadd x{{d}}, x{{d}}, x9", V80))
    MEM.append((f"ldar{s} {g}{{d}}, [x8]\nstlr{s} {g}{{n}}, [x8]", V80))
MEM.append(("stxr w9, x{n}, [x8]\nmov x{d}, x9", V80))
MEM.append(("ldxr x9, [x8]\nclrex\nstxr w9, x{n}, [x8]\nmov x{d}, x9", V80))
MEM.append(("caspal x2, x3, x4, x5, [x8]", LSE))
MEM.append(("ldp x2, x3, [x8]\ncaspal x2, x3, x4, x5, [x8]", LSE))
MEM.append(("ldaxp x{d}, x9, [x8]\nstlxp w9, x{n}, x{m}, [x8]\nadd x{d}, x{d}, x9", V80))
for t in ("ldp q{d}, q9, [x8]\nmov v{n}.16b, v9.16b", "stp q{d}, q{n}, [x8, #32]", "ldrsb x{d}, [x8, #3]", "ldrsh w{d}, [x8, #6]",
          "ldrsw x{d}, [x8, #12]", "ldur x{d}, [x8, #5]", "stur x{d}, [x8, #13]", "str h{d}, [x8, #22]", "ldr b{d}, [x8, #9]",
          "ld2 {{v2.4s, v3.4s}}, [x8]", "ld3 {{v2.8b, v3.8b, v4.8b}}, [x8]", "ld4 {{v2.8h, v3.8h, v4.8h, v5.8h}}, [x8]",
          "st2 {{v2.16b, v3.16b}}, [x8]", "st3 {{v2.4h, v3.4h, v4.4h}}, [x8]", "st4 {{v2.2d, v3.2d, v4.2d, v5.2d}}, [x8]",
          "ld1r {{v{d}.4h}}, [x8]", "ld1 {{v{d}.s}}[2], [x8]", "st1 {{v{d}.d}}[1], [x8]"):
    MEM.append((t, V80))
L += MEM


def body(rng, text, vary):
    n = {k: (rng.randrange(8) if vary else i) for i, k in enumerate("dnma")}
    return text.format(**n)


def main():
    out = open(sys.argv[1], "w")
    rng = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
    sequences = int(sys.argv[3]) if len(sys.argv) > 3 else 1500
    table = []
    out.write(".arch armv8.5-a+crc+crypto+sha3+fp16+fp16fml\n.text\n.p2align 2\n")

    def function(name, text, feature):
        out.write(f"F{len(table)}:\n{text}\nret\n")
        table.append((name, feature))

    for text, feature in L:
        t = body(rng, text, False)
        function(t.replace("\n", "; "), t, feature)

    # Sequences of Armv8.0 instructions, so that every arm64 CPU can say which result is right, and of all.
    more = [x for x in L if x[1] not in (FP16, RDM, FHM) and not ALONE.match(x[0])]
    base = [x for x in more if x[1] == V80]
    for i in range(sequences):
        pool = base if i % 2 == 0 else more
        lines, feature = [], 0
        for _ in range(rng.randrange(5, 40)):
            text, f = rng.choice(pool)
            feature |= f
            lines.append(body(rng, text, True))
        function(f"sequence {i}", "\n".join(lines), feature)

    out.write(".data\n.p2align 3\n#ifdef __APPLE__\n.globl _insns\n_insns:\n#else\n.globl insns\ninsns:\n#endif\n")
    for i, (name, feature) in enumerate(table):
        out.write(f".quad N{i}, F{i}, {feature}\n")
    out.write(".quad 0, 0, 0\n")
    for i, (name, _) in enumerate(table):
        out.write(f'N{i}: .asciz "{name}"\n')
    print(f"{len(L)} instructions, {sequences} sequences")


main()
