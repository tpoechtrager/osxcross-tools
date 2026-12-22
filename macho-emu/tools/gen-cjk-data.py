#!/usr/bin/env python3
"""gen-cjk-data.py FREEBSD > src/macho-runtime/libc/cjk-data.h

Class flags and case mappings of the wide characters above 127 in the multibyte code sets of Asia, from the mklocale
sources of FreeBSD releng/10.4. FREEBSD is a checkout of that commit, of which only COPYRIGHT and share/mklocale are
needed:

  git clone --filter=blob:none --no-checkout https://github.com/freebsd/freebsd-src
  git -C freebsd-src sparse-checkout set share/mklocale
  git -C freebsd-src checkout d869f4ade283f4691dc249e435376a5883824be2

The files are read as usr.bin/mklocale of that release reads them: each class keyword sets the flags of lex.l in the
32 bit class of <runetype.h>, repeated keywords add their flags, TODIGIT adds the digit value to the low byte, and
MAPLOWER and MAPUPPER map a range to the range that starts at the given character."""
import hashlib
import os
import re
import sys

COMMIT = 'd869f4ade283f4691dc249e435376a5883824be2'
# (name of the table, file, SHA-256)
SOURCES = [
    ('eucJP', 'ja_JP.eucJP',
     '8d8cf13c0720cf9f0508114e8d48b912732ceff05b329ceac72c1be34968312b'),
    ('SJIS', 'ja_JP.SJIS',
     'aff999994580534b2d9adce95d21bee0f25a1153c837eb771e2e11d618a2bb88'),
    ('GBK', 'zh_CN.GBK',
     '65cc903c165edd3306cd0bd9948010c06914c79b8f4530d1cc61410cff67578b'),
    ('GB18030', 'zh_CN.GB18030',
     '214fcfe18883301f2294aaa523b6e7dd83df1dba578b712573157982e9c154b7'),
    ('eucCN', 'zh_CN.eucCN',
     '01b85ab35aa635b46a53039b187d161e653b53daff7d49107d0feeee70eec281'),
    ('Big5', 'zh_TW.Big5',
     '40d38d3926f03161aa57cebec3f4406fb10797a5f13c2e31531c43dad34bbf6f'),
    ('eucKR', 'ko_KR.eucKR',
     'd15598e2c47c3c20344e4c16a9def8e4e14384f81c8a1477378f0913c1aced5d'),
]

# <ctype.h> of FreeBSD 10.4, the same values as in <_ctype.h> of Darwin
A, C, D, G, L, P, S, U, X, B, R, I, T, Q = (0x100 << i for i in range(14))
SW0, SW1, SW2, SW3 = 0x20000000, 0x40000000, 0x80000000, 0xc0000000
# lex.l
LISTS = {'ALPHA': A | R | G, 'CONTROL': C, 'DIGIT': D | R | G, 'GRAPH': G | R, 'LOWER': L | R | G, 'PUNCT': P | R | G,
         'SPACE': S, 'UPPER': U | R | G, 'XDIGIT': X | R | G, 'BLANK': B, 'PRINT': R, 'IDEOGRAM': I | R | G,
         'SPECIAL': T | R | G, 'PHONOGRAM': Q | R | G, 'SWIDTH0': SW0, 'SWIDTH1': SW1, 'SWIDTH2': SW2, 'SWIDTH3': SW3}
ESCAPES = {'a': 7, 'b': 8, 'f': 12, 'n': 10, 'r': 13, 't': 9, 'v': 11}

TOKEN = re.compile(r"""(?P<skip>/\*.*?\*/|^\#[^\n]*\n|\s+)
    |(?P<line>(?:ENCODING|VARIABLE)[^\n]*)
    |(?P<char>'\\[abfnrtv]'|'.')
    |(?P<num>0x[0-9a-fA-F]+|0[0-7]+|[0-9]+)
    |(?P<word>MAPLOWER|MAPUPPER|TODIGIT|[A-Z]+[0-3]?)
    |(?P<open>[<(\[])|(?P<close>[>)\]])|(?P<thru>\.\.\.|-)|(?P<colon>:)
    |(?P<other>.)""", re.M | re.S | re.X)


def tokens(path, text):
    for m in TOKEN.finditer(text):
        kind, s = m.lastgroup, m.group()
        if kind == 'skip' or kind == 'line':
            continue
        if kind == 'other':
            # ja_JP.SJIS has a stray "*/", which lex skips with a message
            sys.stderr.write('%s: skipping %r\n' % (path, s))
        elif kind == 'char':
            yield 'num', ESCAPES[s[2]] if len(s) == 4 else ord(s[1])
        elif kind == 'num':
            yield 'num', int(s, 16 if s[:2] == '0x' else 8 if len(s) > 1 and s[0] == '0' else 10)
        else:
            yield kind, s


def parse(path, text):
    """(flags, upper, lower), dicts by character"""
    flags, upper, lower = {}, {}, {}
    toks = list(tokens(path, text))
    pos = 0

    def peek():
        return toks[pos][0] if pos < len(toks) else None

    def take(kind):
        nonlocal pos
        if peek() != kind:
            sys.exit('%s: %s expected at token %d %r' % (path, kind, pos, toks[max(pos - 3, 0):pos + 3]))
        pos += 1
        return toks[pos - 1][1]

    def span():
        first = last = take('num')
        if peek() == 'thru':
            take('thru')
            last = take('num')
        return first, last

    while pos < len(toks):
        key = take('word')
        if key in LISTS:
            while True:
                first, last = span()
                for c in range(first, last + 1):
                    flags[c] = flags.get(c, 0) | LISTS[key]
                if peek() != 'num':
                    break
        elif key in ('MAPLOWER', 'MAPUPPER', 'TODIGIT'):
            while peek() == 'open':
                take('open')
                first = last = take('num')
                if peek() == 'thru':
                    take('thru')
                    last = take('num')
                    take('colon')
                to = take('num')
                take('close')
                for i, c in enumerate(range(first, last + 1)):
                    if key == 'TODIGIT':
                        if to + i:
                            flags[c] = flags.get(c, 0) | (to + i)
                        continue
                    m = lower if key == 'MAPLOWER' else upper
                    if c >= 256 and m.get(c, to + i) != to + i:
                        sys.exit('%s: conflicting %s of 0x%x' % (path, key, c))
                    m[c] = to + i
        else:
            sys.exit('%s: unknown keyword %s' % (path, key))
    return flags, upper, lower


def complete(flags):
    """Adds what the runtime needs and the files do not say. Returns the number of characters that got each.
    - Only ALPHA sets the alphabetic flag, so kana, ideographs and the Greek letters would not be alphabetic. Upper and
      lower case characters are alphabetic (C requires it), and so are ideographs and phonograms (Unicode, Alphabetic).
    - Some ideographs have no width, such as the NEC and IBM extensions of SJIS. An ideograph is two columns wide
      (UAX #11). Every other character keeps the width that mklocale gives it: one column if it is printable."""
    alpha = wide = 0
    for c, f in flags.items():
        if f & (U | L | I | Q) and not f & A:
            flags[c] |= A
            alpha += 1
        if f & I and not f & SW3:
            flags[c] |= SW2
            wide += 1
    return alpha, wide


def notice(text):
    """The licence comment of a source file, or None."""
    for m in re.finditer(r'/\*(.*?)\*/', text, re.S):
        if 'Redistribution' in m.group(1):
            lines = [re.sub(r'^\s*\*( |$)', '', l).rstrip() for l in m.group(1).split('\n')]
            return '\n'.join(l for l in lines if '$FreeBSD$' not in l).strip('\n').rstrip()
    return None


def licences(freebsd, texts):
    """The notices for the generated header."""
    with open(os.path.join(freebsd, 'COPYRIGHT'), encoding='latin-1') as f:
        top = f.read()
    start = top.index('Copyright (c) 1992-')
    bsd = top.index('The 4.4BSD and 4.4BSD-Lite software')
    end = top.index('SUCH DAMAGE.', bsd) + len('SUCH DAMAGE.')
    # The Regents deleted the advertising clause on 1999-07-22 (COPYRIGHT of FreeBSD).
    berkeley, n = re.subn(r'\n3\. All advertising.*?(?=\n4\. )', '', top[top.index('Copyright 1979', bsd):end],
                          flags=re.S)
    if n != 1:
        sys.exit('COPYRIGHT: advertising clause not found')

    out, without = [], []
    for name, text in texts.items():
        own = notice(text)
        if own:
            out.append('share/mklocale/%s.src:\n\n%s' % (name, own))
        else:
            without.append(name)
    out.append('share/mklocale/%s\n(no notice of their own; COPYRIGHT of FreeBSD):\n\n%s'
               % (', '.join(name + '.src' for name in without), top[start:bsd].rstrip()))
    if '(Berkeley)' in texts['ja_JP.eucJP']:
        out.append('share/mklocale/ja_JP.eucJP.src is from 4.4BSD (COPYRIGHT of FreeBSD, without the advertising clause\n'
                   'that the Regents deleted in 1999):\n\n' + berkeley)
    return '\n\n'.join(out)


def merge_runs(flags):
    """[(start, flags)] from 128 up: the class of a character is that of the last run that starts at or below it."""
    runs, nxt = [(0x80, 0)], 0x80
    for c in sorted(x for x in flags if x >= 0x80):
        if c != nxt and runs[-1][1] != 0:
            runs.append((nxt, 0))
        if runs[-1][1] != flags[c]:
            if runs[-1][0] == c:
                runs[-1] = (c, flags[c])
            else:
                runs.append((c, flags[c]))
        nxt = c + 1
    if runs[-1][1] != 0:
        runs.append((nxt, 0))
    return runs


def table(name, rows, per_line):
    print('static const unsigned %s = {' % name)
    for i in range(0, len(rows), per_line):
        print('  ' + ','.join('{%s}' % ','.join('0x%x' % v for v in r) for r in rows[i:i + per_line]) + ',')
    print('};')


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    freebsd = sys.argv[1]
    texts, tables = {}, []
    for name, loc, sha in SOURCES:
        path = os.path.join(freebsd, 'share', 'mklocale', loc + '.src')
        with open(path, 'rb') as f:
            data = f.read()
        if hashlib.sha256(data).hexdigest() != sha:
            sys.exit('%s is not the file of commit %s' % (path, COMMIT))
        texts[loc] = data.decode('latin-1')
        flags, upper, lower = parse(path, texts[loc])
        sys.stderr.write('%s: alphabetic added to %d characters, width 2 to %d\n' % ((name,) + complete(flags)))
        maps = [(c, upper.get(c, c), lower.get(c, c)) for c in sorted(set(upper) | set(lower))
                if c >= 0x80 and (upper.get(c, c) != c or lower.get(c, c) != c)]
        tables.append((name, merge_runs(flags), maps))

    print('/* Generated by tools/gen-cjk-data.py from share/mklocale of FreeBSD releng/10.4\n'
          '   (%s). Do not edit. Class flags (<runetype.h>) of the characters above\n'
          '   127 of the multibyte code sets: runs from a start up to the next start, and the case mappings (character,\n'
          '   upper case, lower case).\n\n%s\n*/' % (COMMIT, licences(freebsd, texts)))
    for name, runs, maps in tables:
        table('cjk_%s_runs[][2]' % name, runs, 6)
        table('cjk_%s_maps[][3]' % name, maps or [(0, 0, 0)], 5)
    print('struct cjk_table { const unsigned (*runs)[2]; int nruns; const unsigned (*maps)[3]; int nmaps; };')
    print('static const struct cjk_table cjk_tables[] = {')
    for name, _, _ in tables:
        print('  {cjk_%s_runs, (int)(sizeof cjk_%s_runs / sizeof *cjk_%s_runs), cjk_%s_maps, '
              '(int)(sizeof cjk_%s_maps / sizeof *cjk_%s_maps)},' % ((name,) * 6))
    print('};')


if __name__ == '__main__':
    main()
