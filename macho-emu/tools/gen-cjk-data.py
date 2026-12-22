#!/usr/bin/env python3
"""gen-cjk-data.py FREEBSD UNICODE > src/macho-runtime/libc/locale/cjk-data.h

Class flags and case mappings of the wide characters above 127 in the multibyte code sets of Asia.

SJIS is computed from Unicode data (Unicode License V3). UNICODE is a directory with license.txt
(https://www.unicode.org/license.txt), CP932.TXT (https://www.unicode.org/Public/MAPPINGS/VENDORS/MICSFT/WINDOWS/) and
UnicodeData.txt, DerivedCoreProperties.txt, PropList.txt and EastAsianWidth.txt of
https://www.unicode.org/Public/16.0.0/ucd/.

The other code sets come from the mklocale sources of FreeBSD releng/10.4. FREEBSD is a checkout of that commit, of
which only COPYRIGHT and share/mklocale are needed:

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
    ('SJIS', None, None),  # from Unicode data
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
    ('CP949', 'ko_KR.CP949',
     '684aa60e94c074746af01d8143a1cf3816b44c7f2e3373da15f119d705282c36'),
]
UNICODE_SHA256 = {
    'CP932.TXT':
        'c9bc0b0cd42e0fbcb82a09635bb5abed86afbdd4abc9e76fa5716638217cb59f',
    'UnicodeData.txt':
        'ff58e5823bd095166564a006e47d111130813dcf8bf234ef79fa51a870edb48f',
    'DerivedCoreProperties.txt':
        '39d35161f2954497f69e08bdb9e701493f476a3d30222de20028feda36c1dabd',
    'PropList.txt':
        '53d614508e2a0b2305a8aa21cd60d993de9326cdf65993660dfcce4503548583',
    'EastAsianWidth.txt':
        '43adc76c0686a42cb370764eb8cfe2b2a45b10b855e5572a2db4a0eecce15d5b',
}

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
            sys.exit('%s: unexpected %r' % (path, s))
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
    - An ideograph is two columns wide (UAX #11), whether a file says so or not. Every other character keeps the width
      that it has: one column if it is printable and has no width."""
    alpha = wide = 0
    for c, f in flags.items():
        if f & (U | L | I | Q) and not f & A:
            flags[c] |= A
            alpha += 1
        if f & I and not f & SW3:
            flags[c] |= SW2
            wide += 1
    return alpha, wide


def unicode_data(directory):
    """The data files of UNICODE as lists of their fields, comments removed."""
    out = {}
    for name, sha in UNICODE_SHA256.items():
        with open(os.path.join(directory, name), 'rb') as f:
            data = f.read()
        if hashlib.sha256(data).hexdigest() != sha:
            sys.exit('%s is not the expected version of %s' % (directory, name))
        lines = (l.split('#')[0] for l in data.decode('latin-1').split('\n'))
        sep = None if name == 'CP932.TXT' else ';'
        out[name] = [[x.strip() for x in l.split(sep)] for l in lines if l.strip()]
    return out


def code_points(records, wanted=None):
    """The code points of a property file (\"first..last ; name\") with the property wanted, or all of them."""
    for r in records:
        if wanted is None or r[1] == wanted:
            first, _, last = r[0].partition('..')
            yield from ((c, r[1]) for c in range(int(first, 16), int(last or first, 16) + 1))


def sjis(directory):
    """(flags, upper, lower) of the characters of Shift-JIS with the Windows extensions (CP932.TXT), from the
    properties of their Unicode characters:
    - print and graph: letters, marks, numbers, punctuation and symbols; a space separator is space, blank and print
    - alphabetic, upper case, lower case: the derived properties of these names
    - punct and special: punctuation and symbols that are not alphabetic
    - ideogram: the property Ideographic; phonogram: the letters of hiragana and katakana
    - digit value (low byte): decimal digits and the letters with the property Hex_Digit
    - width: two columns for a double byte character whose East Asian width is wide, fullwidth or ambiguous (UAX #11
      gives the ambiguous ones two columns in East Asian code sets), else one column
    - case mappings: the simple ones, if the other character is in the code set"""
    data = unicode_data(directory)
    ucd = {int(r[0], 16): r for r in data['UnicodeData.txt']}
    # CJK ideographs are ranges in UnicodeData.txt
    for first in [r for r in data['UnicodeData.txt'] if r[1].endswith(', First>')]:
        last = data['UnicodeData.txt'][data['UnicodeData.txt'].index(first) + 1]
        for c in range(int(first[0], 16), int(last[0], 16) + 1):
            ucd[c] = first
    props = {}
    for name, wanted in (('DerivedCoreProperties.txt', ('Alphabetic', 'Uppercase', 'Lowercase')),
                         ('PropList.txt', ('Ideographic', 'Hex_Digit'))):
        for w in wanted:
            props[w] = {c for c, _ in code_points(data[name], w)}
    width = dict(code_points(data['EastAsianWidth.txt']))

    chars = {int(r[0], 16): int(r[1], 16) for r in data['CP932.TXT'] if len(r) > 1 and r[1]}
    codes = {}
    # A character with several codes maps to the lowest one, but not to the NEC selection of the IBM extensions
    # (0xed40 to 0xeefc), which only duplicates others.
    for code in sorted(chars, key=lambda x: (0xed00 <= x <= 0xeeff, x)):
        codes.setdefault(chars[code], code)

    flags, upper, lower = {}, {}, {}
    for code, u in chars.items():
        if code < 0x80 or u not in ucd:
            continue
        name, category = ucd[u][1], ucd[u][2]
        if category == 'Zs':
            f = S | B | R
        elif category[0] in 'LMNPS':
            f = R | G
            f |= A if u in props['Alphabetic'] else (P | T if category[0] in 'PS' else 0)
            f |= (U if u in props['Uppercase'] else 0) | (L if u in props['Lowercase'] else 0)
            f |= I if u in props['Ideographic'] else 0
            f |= Q if category[0] == 'L' and ('HIRAGANA' in name or 'KATAKANA' in name) else 0
            if category == 'Nd':
                f |= int(ucd[u][6])
            elif u in props['Hex_Digit']:
                f |= ord(name[-1]) - ord('A') + 10
        else:
            continue
        flags[code] = f | (SW2 if code > 0xff and width.get(u, 'N') in ('W', 'F', 'A') else SW1)
        for field, m in ((12, upper), (13, lower)):
            if ucd[u][field] and int(ucd[u][field], 16) in codes:
                m[code] = codes[int(ucd[u][field], 16)]
    return flags, upper, lower


def notice(text):
    """The licence comment of a source file, or None."""
    for m in re.finditer(r'/\*(.*?)\*/', text, re.S):
        if 'Redistribution' in m.group(1):
            lines = [re.sub(r'^\s*\*( |$)', '', l).rstrip() for l in m.group(1).split('\n')]
            return '\n'.join(l for l in lines if '$FreeBSD$' not in l).strip('\n').rstrip()
    return None


def licences(freebsd, unicode, texts):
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
    with open(os.path.join(unicode, 'license.txt'), encoding='utf-8') as f:
        out.append('SJIS: CP932.TXT and the Unicode Character Database 16.0.0 of Unicode, Inc.:\n\n'
                   + '\n'.join(l.rstrip() for l in f.read().strip().split('\n')))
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
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    freebsd, unicode = sys.argv[1:]
    texts, tables = {}, []
    for name, loc, sha in SOURCES:
        if loc is None:
            flags, upper, lower = sjis(unicode)
        else:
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

    print('/* Generated by tools/gen-cjk-data.py. Do not edit. Class flags (<runetype.h>) of the characters above 127 of\n'
          '   the multibyte code sets: runs from a start up to the next start, and the case mappings (character, upper\n'
          '   case, lower case). SJIS is computed from Unicode data, the other code sets come from share/mklocale of\n'
          '   FreeBSD releng/10.4 (%s).\n\n%s\n*/' % (COMMIT, licences(freebsd, unicode, texts)))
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
