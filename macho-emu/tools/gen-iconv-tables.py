#!/usr/bin/env python3
"""gen-iconv-tables.py FREEBSD UNICODE MUSL WHATWG > src/macho-runtime/libc/locale/iconv-tables.h

The mapping tables of iconv (libc/locale/iconv.c) for the code sets other than the Unicode forms and ASCII.

FREEBSD is a checkout of FreeBSD (commit COMMIT below), of which only share/i18n is needed:

  git clone --filter=blob:none --sparse https://github.com/freebsd/freebsd-src
  git -C freebsd-src sparse-checkout set share/i18n
  git -C freebsd-src checkout 566fc6d9420bb7dea6ff3f06e54721241bbabc46

UNICODE is a directory with KOI8-R.TXT and KOI8-U.TXT (https://www.unicode.org/Public/MAPPINGS/VENDORS/MISC/)
and BIG5.TXT (https://www.unicode.org/Public/MAPPINGS/OBSOLETE/EASTASIA/OTHER/). MUSL is src/locale of musl
1.2.5 (big5.h, hkscs.h; MIT). WHATWG is a directory with index-macintosh.txt of the Encoding Standard
(https://encoding.spec.whatwg.org/index-macintosh.txt).

macOS builds its iconv from the FreeBSD mapping files, so the tables are composed from them as the citrus
modules of FreeBSD do it (mapper.dir names the chain of each code set). The few places where macOS 26 does
something else were found by comparing the complete mappings and are written out below, as is the list of
places where macOS is wrong and this iconv is not."""
import collections
import glob
import hashlib
import os
import re
import sys

COMMIT = '566fc6d9420bb7dea6ff3f06e54721241bbabc46'
SHA256 = {
    'KOI8-R.TXT': '83d73a3884a33784fc4a6b3711067ff3ea2c606b5d2e72cb326ad857d973363c',
    'KOI8-U.TXT': '854bad6ab67c3644c7b60758cff3d0f30eb54dc45a354c3e5ce470da4015f042',
    'BIG5.TXT': 'd1b60c58a1d327918f1616a620162c60ad2079a229ee42a73488f186e11f3aac',
    'index-macintosh.txt': '5e2b0aa162f3032cf6c96a119f59f698da80c16d58014080a6bd246d7ade3c38',
}


def read(directory, name, encoding='utf-8'):
    with open(os.path.join(directory, name), 'rb') as f:
        data = f.read()
    if name in SHA256 and hashlib.sha256(data).hexdigest() != SHA256[name]:
        sys.exit('%s: not the expected version' % name)
    return data.decode(encoding)


# FreeBSD's mapping files and the chains of mapper.dir

def num(s):
    return int(s, 0)


class Table:
    """A .src file of mapper_std."""

    def __init__(self, path):
        self.map, self.invalid, self.ilseq = {}, None, None
        inmap = False
        for line in open(path, encoding='latin-1'):
            line = line.split('#')[0].strip()
            if not line:
                continue
            if not inmap:
                p = line.split(None, 1)
                if p[0] == 'BEGIN_MAP':
                    inmap = True
                elif p[0] == 'DST_INVALID':
                    self.invalid = num(p[1])
                elif p[0] == 'DST_ILSEQ':
                    self.ilseq = num(p[1])
                continue
            if line == 'END_MAP':
                break
            k, v = (x.strip() for x in line.split('=', 1))
            lo, _, hi = k.partition('-')
            lo = num(lo.strip())
            hi = num(hi.strip()) if hi.strip() else lo
            linear = v.endswith('-')
            v = v.rstrip('- ').strip()
            for i, key in enumerate(range(lo, hi + 1)):
                self.map[key] = None if v in ('INVALID', 'ILSEQ') else num(v) + (i if linear else 0)

    def get(self, x):
        v = self.map.get(x)
        return None if v is None or v in (self.invalid, self.ilseq) else v


class Csmapper:
    def __init__(self, root):
        self.root = root
        self.tables = {}
        self.chains = {}
        for f in glob.glob(root + '/*/mapper.dir*.src') + [root + '/mapper.dir.src']:
            for line in open(f):
                p = line.split('#')[0].split()
                if len(p) >= 2:
                    self.chains[p[0]] = (p[1], ' '.join(p[2:]))

    def table(self, rel):
        if rel not in self.tables:
            self.tables[rel] = Table(os.path.join(self.root, rel))
        return self.tables[rel]

    def __call__(self, name, x):
        """x through the chain of name, None without a mapping."""
        if name not in self.chains:  # the single code sets, whose mapper.dir the FreeBSD build writes
            a, b = (s.replace(':', '@') for s in name.split('/', 1))
            found = glob.glob('%s/*/%s%%%s.src' % (self.root, a, b))
            if not found:
                raise KeyError(name)
            self.chains[name] = ('mapper_std', os.path.relpath(found[0], self.root)[:-4] + '.mps')
        module, arg = self.chains[name]
        if module == 'mapper_std':
            # The tables of plane 2 hold the low 16 bits.
            if name.startswith('UCS:SIP/'):
                return self.table(arg[:-4] + '.src').get(x - 0x20000) if 0x20000 <= x < 0x30000 else None
            if name.startswith('UCS:BMP/') and 'GB18030' not in name and x > 0xffff:
                return None
            r = self.table(arg[:-4] + '.src').get(x)
            return r + 0x20000 if r is not None and name.endswith('/UCS:SIP') else r
        if module == 'mapper_parallel':
            for n in arg.split(','):
                r = self(n.strip(), x)
                if r is not None:
                    return r
            return None
        if module == 'mapper_serial':
            for n in arg.split(','):
                x = self(n.strip(), x)
                if x is None:
                    return None
            return x
        if module == 'mapper_zone':
            a, _, off = arg.partition(':')
            lo, hi = (num(s.strip()) for s in a.split('-'))
            if not lo <= x <= hi:
                return None
            return x + num(off.strip().lstrip('+')) if off else x
        raise ValueError(module)


# Code sets: decode maps canonical bytes (as a number) to a code point, encode maps a code point to bytes.

BMP = [cp for cp in range(0x10000) if not 0xd800 <= cp < 0xe000]


def le(v):
    """The single byte code sets write a replacement of several bytes, lowest byte first."""
    return v.to_bytes((v.bit_length() + 7) // 8 or 1, 'little')


def vendor(directory, name):
    r = {}
    for line in read(directory, name, 'latin-1').splitlines():
        p = line.split()
        if len(p) > 1 and p[0].startswith('0x') and p[1].startswith('0x') and p[1] != '0xFFFD':
            r[int(p[0], 16)] = int(p[1], 16)
    return r


def single(cs, name, unicode_dir):
    koi = vendor(unicode_dir, name + '.TXT') if name.startswith('KOI8') else None
    dec, enc = {}, {}
    for b in range(256):
        v = koi[b] if koi and b >= 0xc0 else cs(name + '/UCS', b)  # FreeBSD lacks 0xC0 to 0xFE of KOI8
        if v is not None:
            dec[b] = v
    values = {cp: cs('UCS/' + name, cp) for cp in BMP}
    # The tables of ISO-8859-2 and -3 give one word, such as "gal.", to long ranges of characters that have
    # no replacement, a mistake that macOS has too. Here they are not encodable.
    words = collections.Counter(v for v in values.values() if v is not None and v > 0xffff)
    for cp, v in values.items():
        if v is not None and words[v] <= 10:
            enc[cp] = le(v)
    if koi:
        for b in range(0xc0, 0x100):
            enc[koi[b]] = bytes([b])
    # The replacement "EUR" of the euro sign: macOS has it only with //TRANSLIT.
    if len(enc.get(0x20ac, b'')) > 1:
        del enc[0x20ac]
    return dec, enc


def latin1(sbcs):
    """FreeBSD maps ISO-8859-1 one to one; macOS also has the replacements of the other Latin tables."""
    dec = {b: b for b in range(256)}
    enc = {cp: bytes([cp]) for cp in range(256)}
    for cp in BMP[256:]:
        for name in ('ISO-8859-9', 'ISO-8859-15', 'CP1254', 'CP1252', 'ISO-8859-4'):
            d, e = sbcs[name]
            v = e.get(cp)
            if v is not None and cp not in d.values() and not (v == b'?' and cp != 0x3f):
                enc[cp] = v
                break
    return dec, enc


def mac_roman(whatwg):
    dec = {b: b for b in range(0x7f)}  # macOS has no character at 0x7F
    for line in read(whatwg, 'index-macintosh.txt').splitlines():
        p = line.split()
        if p and p[0].isdigit():
            dec[128 + int(p[0])] = int(p[1], 16)
    return dec, {v: bytes([k]) for k, v in dec.items()}


# The multibyte code sets: framing of the citrus modules, which number the characters of the charsets of a
# code set (csids) and hand them to the mapper chain.

class Euc:
    def __init__(self, csids):
        self.csids = csids
        self.bits = [0x0000, 0x8080, 0x0080, 0x8000]

    def codes(self):
        for b in range(0x80):
            yield b, 0, b
        for a in range(0xa1, 0xff):
            for b in range(0xa1, 0xff):
                for i, c in enumerate(self.csids):
                    if c == 0x8080:
                        yield a << 8 | b, i, (a << 8 | b) & ~0x8080
                    if c == 0x8000:
                        yield 0x8f0000 | a << 8 | b, i, (a << 8 | b) & ~0x8080
        for i, c in enumerate(self.csids):
            if c == 0x0080:
                for b in range(0xa1, 0x100):
                    yield 0x8e00 | b, i, b & 0x7f

    def encode(self, i, idx):
        w = self.csids[i] | idx
        m = w & 0x8080
        nm = w & ~m
        cs = self.bits.index(m) if m in self.bits else 1
        n = [1, 2, 2, 3][cs]
        out = bytearray()
        if cs in (2, 3):
            out.append(0x8e if cs == 2 else 0x8f)
            n -= 1
        for k in range(n - 1, -1, -1):
            out.append((nm >> (k * 8) & 0xff) | (0x80 if cs else 0))
        return bytes(out)


def sjis1(c):
    return 0x81 <= c <= 0x9f or 0xe0 <= c <= 0xfc


def sjis2(c):
    return 0x40 <= c <= 0x7e or 0x80 <= c <= 0xfc


class Sjis:
    def codes(self):
        for b in range(256):
            if not sjis1(b):
                yield (b, 0, b) if b < 0x80 else (b, 1, b & 0x7f)
        for a in range(256):
            for b in range(256):
                if sjis1(a) and sjis2(b):
                    row = a - 0x81
                    if row >= 0x5f:
                        row -= 0x40
                    row = row * 2 + 0x21
                    col = b - 0x1f
                    if col >= 0x61:
                        col -= 1
                    if col > 0x7e:
                        row, col = row + 1, col - 0x5e
                    yield a << 8 | b, 2, row << 8 | col

    def encode(self, i, idx):
        if i < 2:
            w = idx + 0x80 * i
        else:
            row, col = idx >> 8, idx & 0xff
            if not (0x21 <= row <= 0x97 and 0x21 <= col <= 0x7e):
                return None
            off = 0x81 if row < 0x5f else 0xc1
            row, col = row - 0x21, col - 0x21
            if row & 1:
                col += 0x9f
            else:
                col += 0x40
                if col >= 0x7f:
                    col += 1
            w = (row // 2 + off) << 8 | col
        if w & 0xff00:
            return bytes([w >> 8, w & 0xff]) if sjis1(w >> 8) and sjis2(w & 0xff) else None
        return None if sjis1(w) else bytes([w & 0xff])


def lead(c):
    return 0x81 <= c <= 0xfe


def trail(c):
    return 0x40 <= c <= 0x7e or 0x80 <= c <= 0xfe


class Gbk:
    """GBK, CP949 and, with four, GB18030."""

    def __init__(self, four, ids):
        self.four, self.ids = four, ids

    def split(self, w):
        if w < 0x80:
            c, idx = 0, w
        elif w >= 0x10000:
            c, idx = 3, w
        elif w >> 8 >= 0xa1 and w & 0xff >= 0xa1:
            c, idx = 1, w & 0x7f7f
        else:
            c, idx = 2, w
        return (self.ids.index(c), idx) if c in self.ids else None

    def codes(self):
        words = list(range(0x81)) + [a << 8 | b for a in range(0x81, 0xff) for b in range(0x40, 0xff) if trail(b)]
        if self.four:  # the planes above the BMP are missing in macOS
            words += [a << 24 | b << 16 | c << 8 | d for a in range(0x81, 0x85) for b in range(0x30, 0x3a)
                      for c in range(0x81, 0xff) for d in range(0x30, 0x3a)]
        for w in words:
            x = self.split(w)
            if x:
                yield w, x[0], x[1]

    def encode(self, i, idx):
        c = self.ids[i]
        if c == 4:
            return None
        w = idx | 0x8080 if c == 1 else idx
        n = 1 if not w & ~0xff else 2 if not w & ~0xffff else 4
        o = w.to_bytes(n, 'big')
        if n == 1:
            ok = o[0] <= 0x80
        elif n == 2:
            ok = lead(o[0]) and trail(o[1])
        else:
            ok = self.four and lead(o[0]) and 0x30 <= o[1] <= 0x39 and lead(o[2]) and 0x30 <= o[3] <= 0x39
        return o if ok else None


class Big5:
    def __init__(self, rows, excludes=()):
        self.rows, self.excludes = rows, excludes

    def inrow(self, c):
        return self.rows[0] <= c <= self.rows[1]

    def incol(self, c):
        return 0x40 <= c <= 0x7e or 0xa1 <= c <= 0xfe

    def excluded(self, w):
        return any(a <= w <= b for a, b in self.excludes)

    def codes(self):
        words = [b for b in range(256) if not self.inrow(b)]
        words += [a << 8 | b for a in range(256) for b in range(256) if self.inrow(a) and self.incol(b)]
        for w in words:
            if not self.excluded(w):
                yield w, 0 if w < 0x100 else 1, w

    def encode(self, i, w):
        if w & ~0xffff or self.excluded(w):
            return None
        if w & 0x8000:
            return bytes([w >> 8, w & 0xff]) if self.inrow(w >> 8) and self.incol(w & 0xff) else None
        return None if w & ~0xff or self.inrow(w) else bytes([w])


ROWS = (0x81, 0xfe)
MULTI = {
    'EUC-JP': (Euc([0, 0x8080, 0x0080, 0x8000]), ['ISO646-US', 'JISX0208:1990', 'JISX0201-KANA', 'JISX0212']),
    'EUC-CN': (Euc([0, 0x8080]), ['ISO646-US', 'GB2312']),
    'EUC-KR': (Euc([0, 0x8080]), ['ISO646-US', 'KSC5601']),
    'SHIFT_JIS': (Sjis(), ['ISO646-JP', 'JISX0201-KANA', 'JISX0208:1990']),
    'CP932': (Sjis(), ['ISO646-US', 'JISX0201-KANA', 'CP932KANJI']),
    'GBK': (Gbk(False, [0, 1, 2]), ['ISO646-US', 'GB2312:GBK', 'GBK']),
    'CP949': (Gbk(False, [0, 1, 2]), ['ISO646-US', 'KSC5601', 'CP949EXT']),
    'GB18030': (Gbk(True, [0, 3, 2, 1, 4]), ['ISO646-US', 'GBKUCS', 'GBK:GB18030', 'GB2312:GB18030',
                                            'GB18030SUPP']),
    'BIG5': (Big5(ROWS, [(0xa3c0, 0xa3fe), (0xc8d4, 0xc8fe)]), ['ISO646-US', 'Big5-ETen']),
    'BIG5-HKSCS': (Big5(ROWS), ['ISO646-US', 'Big5-HKSCS']),
    'CP950': (Big5((0xa1, 0xfe)), ['ISO646-US', 'CP950']),
}


def to_uni(cs, name, x):
    if name == 'ISO646-US':
        return x if x < 0x80 else None
    if name == 'ISO646-JP':
        return None if x >= 0x80 else {0x5c: 0xa5, 0x7e: 0x203e}.get(x, x)
    return cs(name + '/UCS', x)


def from_uni(cs, name, cp):
    if name == 'ISO646-US':
        return cp if cp < 0x80 else None
    if name == 'ISO646-JP':
        if cp in (0xa5, 0x203e):
            return {0xa5: 0x5c, 0x203e: 0x7e}[cp]
        return cp if cp < 0x80 and cp not in (0x5c, 0x7e) else None
    return cs('UCS/' + name, cp)


def multibyte(cs, name):
    frame, charsets = MULTI[name]
    dec, enc = {}, {}
    for code, i, idx in frame.codes():
        u = to_uni(cs, charsets[i], idx)
        if u is not None:
            dec[code] = u
    for cp in BMP + (list(range(0x20000, 0x30000)) if name == 'BIG5-HKSCS' else []):
        for i, c in enumerate(charsets):
            v = from_uni(cs, c, cp)
            if v is not None:
                o = frame.encode(i, v)
                if o is not None:
                    enc[cp] = o
                elif v > 0xff:  # a replacement of several characters
                    enc[cp] = b'?'
                break
    return dec, enc


def musl_big5(musl):
    """The characters of musl's HKSCS table, which has the additions of 2008."""
    def array(name):
        return [int(s, 0) for s in re.findall(r'0x[0-9a-fA-F]+|\d+', read(musl, name))]
    hkscs = array('hkscs.h')
    r = {}
    for c in list(range(0x87, 0xa1)) + list(range(0xfa, 0xff)):
        row = c - 0x87 if c < 0xa1 else c - 0x87 - (0xfa - 0xa1)
        for trail_byte in list(range(0x40, 0x7f)) + list(range(0xa1, 0xff)):
            d = trail_byte - 0x40
            if d > 0x3e:
                d -= 0x22
            i = row * 157 + d
            v = (hkscs[4867 + i // 16] >> (i % 16)) % 2 << 17 | hkscs[i]
            if v and v >> 8 != 0xdc:  # 0xDCxx: two characters
                r[c << 8 | trail_byte] = v
    big5 = array('big5.h')
    for c in range(0xa1, 0xfa):
        for trail_byte in list(range(0x40, 0x7f)) + list(range(0xa1, 0xff)):
            d = trail_byte - 0x40
            if d > 0x3e:
                d -= 0x22
            v = big5[(c - 0xa1) * 157 + d]
            if v:
                r[c << 8 | trail_byte] = v
    return r


# What macOS 26 does and the sources above do not say: code point not encodable (None) or other bytes.
MAC_ENCODE = {
    'SHIFT_JIS': {0x5c: None},
    'EUC-CN': {0x2015: None, 0xffe1: None},
    'GBK': dict.fromkeys([0xa0, 0xa1, 0xa2, 0xa3, 0xb4, 0xb6, 0xb8, 0x2dc, 0x2dd] + list(range(0x2002, 0x200b)) +
                         [0x2011, 0x2012, 0x201a, 0x201b, 0x201e, 0x201f, 0x2020, 0x2022, 0x2024, 0x2039, 0x203a,
                          0x205f, 0x30a0, 0xfe58, 0xff61, 0xff62, 0xff63, 0xff64], None),
    'BIG5': dict(zip(list(range(0x3094, 0x309b)) + list(range(0x31f0, 0x3200)),
                     [bytes((0xc6, b)) for b in range(0xf8, 0xff)] +
                     [bytes((0xc7, b)) for b in (0x47, 0x4f, 0x51, 0x60, 0x64, 0x67, 0x6a, 0x6d, 0x70, 0x73, 0x78,
                                                 0xa3, 0xa4, 0xa5, 0xa6, 0xa7)])),
    'GB18030': {0x20ac: b'?'},
}
# The same for decoding: bytes to code point.
MAC_DECODE = {
    'BIG5': {0xc7fd: 0xf7aa, 0xc7fe: 0xf7ab},
    'BIG5-HKSCS': {0x8862: 0xca, 0x8864: 0xca, 0x88a3: 0xea, 0x88a5: 0xea, 0xa2cc: 0x3038, 0xa2ce: 0x303a,
                   0xa3e0: 0x2420, 0xc6cd: 0x2f33, 0xc6cf: 0x306b, 0xc6d3: 0x306f, 0xc6d5: 0x3071,
                   0xc6d7: 0x3073, 0xc6de: 0x307a, 0xc6df: 0x307b, 0xf9fe: 0xffed},
}


def code_sets(cs, unicode_dir, musl, whatwg):
    r = {}
    for name in ['ISO-8859-%d' % i for i in (2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15, 16)] + \
            ['CP%d' % i for i in range(1250, 1259)] + ['CP437', 'CP850', 'CP866', 'KOI8-R', 'KOI8-U']:
        r[name] = single(cs, name, unicode_dir)
    r['ISO-8859-1'] = latin1(r)
    r['MACROMAN'] = mac_roman(whatwg)
    for name in MULTI:
        r[name] = multibyte(cs, name)

    # Big5: macOS takes the symbols and kana of Unicode's BIG5.TXT instead of ETen's, and HKSCS of 2008.
    unicode_big5 = vendor(unicode_dir, 'BIG5.TXT')
    hkscs = musl_big5(musl)
    for name in ('BIG5', 'BIG5-HKSCS'):
        dec, enc = r[name]
        new = {c: u for c, u in unicode_big5.items() if name == 'BIG5' or c >> 8 < 0xa3}
        if name == 'BIG5-HKSCS':
            for c, u in hkscs.items():
                new.setdefault(c, u)
        dec.update(new)
        dec.update(MAC_DECODE[name])
    dec, enc = r['BIG5']
    inverse = {}
    for code in sorted(dec):
        inverse.setdefault(dec[code], code)
    for cp, code in inverse.items():
        old = enc.get(cp)
        if old is None or dec.get(int.from_bytes(old, 'big')) != cp:
            enc[cp] = code.to_bytes(1 if code < 0x100 else 2, 'big')
    enc.pop(0x20ac, None)
    # The HKSCS encoder of macOS fails for most characters (U+4E00 among them). Here it is the inverse of
    # the decoder, with the replacements of Big5.
    dec = r['BIG5-HKSCS'][0]
    enc = {cp: v for cp, v in r['BIG5'][1].items() if len(v) == 1}
    inverse = {}
    for code in sorted(dec):
        inverse.setdefault(dec[code], code)
    for cp, code in inverse.items():
        enc[cp] = code.to_bytes(1 if code < 0x100 else 2, 'big')
    r['BIG5-HKSCS'] = (dec, enc)

    dec, enc = r['GB18030']
    r['GB18030'] = (dec, {cp: v for cp, v in enc.items() if cp <= 0xffff})
    for name, changes in MAC_ENCODE.items():
        for cp, v in changes.items():
            if v is None:
                r[name][1].pop(cp, None)
            else:
                r[name][1][cp] = v
    # U+2015 has two codes in GBK; macOS writes the second.
    r['GBK'][1][0x2015] = b'\xa8\x44'
    r['BIG5'][1].update({0x309b: b'?', 0x309c: b'?', 0x309f: b'?', 0x30a0: b'?', 0xff0f: b'\xa2\x41',
                         0xff3c: b'\xa2\x42'})
    del r['BIG5'][1][0x3006], r['BIG5'][1][0x3007]
    return r


# Output

SINGLE = ['ISO-8859-%d' % i for i in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15, 16)] + \
    ['CP%d' % i for i in range(1250, 1259)] + ['CP437', 'CP850', 'CP866', 'KOI8-R', 'KOI8-U', 'MACROMAN']
ORDER = SINGLE + ['EUC-JP', 'SHIFT_JIS', 'CP932', 'EUC-CN', 'GBK', 'GB18030', 'BIG5', 'CP950', 'BIG5-HKSCS',
                  'EUC-KR', 'CP949']
# How an encoder treats a character with a replacement in the list of all replacements.
RULE_NONE, RULE_SINGLE, RULE_QUESTION = 0, 1, 2
RULES = {name: RULE_SINGLE for name in SINGLE if name not in ('MACROMAN', 'CP1253')}
RULES.update({name: RULE_QUESTION for name in ('GBK', 'CP949', 'BIG5', 'CP950')})


def ident(name):
    return re.sub('[^A-Za-z0-9]', '_', name).lower()


def inverse_of(dec):
    """The code that the reverse table of iconv.c has for each character: the smallest."""
    inv = {}
    for code in sorted(dec):
        inv.setdefault(dec[code], code)
    return inv


def variants(sets):
    """All replacements of the single byte code sets, as strings of code points."""
    r = {}
    for name in SINGLE:
        if name in ('MACROMAN', 'ISO-8859-2', 'ISO-8859-3'):  # the latter two have garbage words
            continue
        dec, enc = sets[name]
        native = set(dec.values())
        for cp, v in enc.items():
            if cp not in native and all(b in dec for b in v):
                s = tuple(dec[b] for b in v)
                r.setdefault(cp, {}).setdefault(s, 0)
                r[cp][s] += 1
    r.setdefault(0xa0, {})[(0x20,)] = 0
    r.setdefault(0x20ac, {})[(0x45, 0x55, 0x52)] = 0
    for cp in (0xbf, 0xfe56, 0xff1f):  # '?' only: //TRANSLIT of macOS does not have it
        if r.get(cp, {}).keys() == {(0x3f,)}:
            del r[cp]
    # Characters outside ASCII first, then the more common one.
    return {cp: sorted(v, key=lambda s: (max(s) < 128, -v[s], s)) for cp, v in r.items()}


def default_code(rule, inv, repl):
    """The bytes that iconv.c derives from the replacements of a character, or None."""
    for s in repl:
        if rule == RULE_SINGLE and all(c in inv for c in s):
            return b''.join(inv[c].to_bytes(1, 'big') for c in s)
        if rule == RULE_QUESTION:
            if len(s) == 1 and s[0] in inv:
                return inv[s[0]].to_bytes(1 if inv[s[0]] < 0x100 else 2, 'big')
            return b'?'
    return None


def gb_linear(code):
    a, b, c, d = code.to_bytes(4, 'big')
    return (((a - 0x81) * 10 + (b - 0x30)) * 126 + (c - 0x81)) * 10 + (d - 0x30)


class Pool:
    def __init__(self):
        self.data = bytearray()

    def add(self, values):
        b = b''.join(v.to_bytes(2, 'big') for v in values)
        i = 0
        while True:
            i = self.data.find(b, i)
            if i < 0 or i % 2 == 0:
                break
            i += 1
        if i < 0:
            i = len(self.data)
            self.data += b
        return i // 2


NOCHAR, ASTRAL = 0xffff, 0xfffe


def rows_of(pool, codes, astral):
    """Rows of the two byte codes: lead byte, first and last trail byte, offset into the pool."""
    leads = {}
    for code, cp in codes.items():
        leads.setdefault(code >> 8 & 0xff, {})[code & 0xff] = cp
    rows = []
    for a in sorted(leads):
        cols = leads[a]
        first, last = min(cols), max(cols)
        values = []
        for b in range(first, last + 1):
            v = cols.get(b, NOCHAR)
            if v > 0xfffd and v != NOCHAR:
                astral.append((a << 8 | b, v))
                v = ASTRAL
            values.append(v)
        rows.append((a, first, len(values), pool.add(values)))
    return rows


def emit(name, ctype, items, per_line=8):
    print('static const %s %s[] = {' % (ctype, name))
    for i in range(0, len(items), per_line):
        print('  ' + ' '.join(x + ',' for x in items[i:i + per_line]))
    print('};')


def output(sets, license_text):
    print(HEADER + license_text + ' */')
    repl = variants(sets)
    strings, offsets, entries = [], {}, []
    for cp in sorted(repl):
        for s in repl[cp]:
            if s not in offsets:
                offsets[s] = len(strings)
                strings += list(s) + [0]
            assert cp <= 0xffff and offsets[s] <= 0xffff
            entries.append('{0x%x, %d}' % (cp, offsets[s]))
    emit('iconv_repl_chars', 'uint16_t', ['0x%x' % c for c in strings], 12)
    emit('iconv_repl', 'struct iconv_repl', entries)

    pool = Pool()
    highs = {}
    tables = []
    for name in ORDER:
        dec, enc = sets[name]
        ident_ = ident(name)
        singles = {c: u for c, u in dec.items() if c < 0x100}
        for b in range(0x80):
            if singles.get(b) != b and not (name == 'SHIFT_JIS' and b in (0x5c, 0x7e)) \
                    and not (name == 'MACROMAN' and b == 0x7f):
                sys.exit('%s: byte 0x%02x is not ASCII' % (name, b))
        high = tuple(singles.get(b, NOCHAR) for b in range(0x80, 0x100))
        if high not in highs:
            highs[high] = 'iconv_high_' + ident_
            emit(highs[high], 'uint16_t', ['0x%x' % v for v in high])
        two = {c: u for c, u in dec.items() if 0x100 <= c < 0x10000}
        three = {c & 0xffff: u for c, u in dec.items() if 0x8f0000 <= c < 0x900000}
        four = {c: u for c, u in dec.items() if c >= 0x1000000}
        refs = []
        astral = []
        for suffix, codes in (('two', two), ('three', three)):
            if codes:
                rows = rows_of(pool, codes, astral)
                emit('iconv_%s_%s' % (suffix, ident_), 'struct iconv_row',
                     ['{0x%x, 0x%x, %d, %d}' % r for r in rows], 4)
                refs.append('iconv_%s_%s, %d' % (suffix, ident_, len(rows)))
            else:
                refs.append('0, 0')
        if astral:
            assert all(c <= 0xffff and v >> 16 == 2 for c, v in astral)
            emit('iconv_astral_' + ident_, 'struct iconv_pair', ['{0x%x, 0x%x}' % (c, v & 0xffff)
                                                                 for c, v in sorted(astral)], 6)
            refs.append('iconv_astral_%s, %d' % (ident_, len(astral)))
        else:
            refs.append('0, 0')
        runs = []
        for c in sorted(four):
            lin, cp = gb_linear(c), four[c]
            if runs and runs[-1][0] + runs[-1][2] == lin and runs[-1][1] + runs[-1][2] == cp:
                runs[-1][2] += 1
            else:
                runs.append([lin, cp, 1])
        if runs:
            emit('iconv_runs_' + ident_, 'struct iconv_run', ['{%d, 0x%x, %d}' % tuple(x) for x in runs], 4)
            refs.append('iconv_runs_%s, %d' % (ident_, len(runs)))
        else:
            refs.append('0, 0')

        rule = RULES.get(name, RULE_NONE)
        inv = inverse_of(dec)
        extra = []
        for cp in sorted(set(enc) | set(inv) | (set(repl) if rule else set())):
            have = inv[cp].to_bytes((inv[cp].bit_length() + 7) // 8 or 1, 'big') if cp in inv \
                else default_code(rule, inv, repl[cp]) if cp in repl else None
            want = enc.get(cp)
            if have != want:
                extra.append((cp, int.from_bytes(want, 'big') if want is not None else 0))
                assert want != b'\0'
        # The characters that differ: not encodable, a code of up to two bytes, or a longer one.
        none = ['0x%x' % cp for cp, v in extra if not v and cp <= 0xffff]
        pairs = ['{0x%x, 0x%x}' % x for x in extra if x[0] <= 0xffff and 0 < x[1] <= 0xffff]
        wide = ['{0x%x, 0x%x}' % x for x in extra if x[1] > 0xffff or x[0] > 0xffff]
        for suffix, ctype, items, per_line in (('none', 'uint16_t', none, 12), ('pairs', 'struct iconv_pair', pairs, 6),
                                              ('wide', 'struct iconv_code', wide, 4)):
            if items:
                emit('iconv_%s_%s' % (suffix, ident_), ctype, items, per_line)
                refs.append('iconv_%s_%s, %d' % (suffix, ident_, len(items)))
            else:
                refs.append('0, 0')
        flags = 1 if name == 'SHIFT_JIS' else 2 if name == 'MACROMAN' else 0
        tables.append('{%s, %s, %d, %d}' % (highs[high], ', '.join(refs), rule, flags))
        sys.stderr.write('%-12s decode %6d encode %6d extra %6d\n' % (name, len(dec), len(enc), len(extra)))

    # JIS X 0208 of 1978, which ISO-2022-JP designates with ESC $ @: where it differs from that of 1990.
    jis90 = [(c, d) for c, d in ((c, CSMAPPER('JISX0208:1990/UCS', c)) for c in JIS_CODES) if d is not None]
    diff = []
    for c in JIS_CODES:
        a, b = CSMAPPER('JISX0208:1978/UCS', c), CSMAPPER('JISX0208:1990/UCS', c)
        if a != b:
            diff.append((c, a or 0))
    emit('iconv_jis78', 'struct iconv_pair', ['{0x%x, 0x%x}' % x for x in diff], 4)
    enc78 = []
    for cp in BMP:
        if CSMAPPER('UCS/JISX0208:1990', cp) is None:
            v = CSMAPPER('UCS/JISX0208:1978', cp)
            if v is not None:
                enc78.append((cp, v))
    emit('iconv_jis78_encode', 'struct iconv_pair', ['{0x%x, 0x%x}' % x for x in enc78], 4)

    print('static const uint16_t iconv_pool[] = {')
    d = pool.data
    for i in range(0, len(d), 24):
        print('  ' + ' '.join('0x%x,' % int.from_bytes(d[j:j + 2], 'big') for j in range(i, min(i + 24, len(d)), 2)))
    print('};')
    print('enum {')
    for name in ORDER:
        print('  T_%s,' % ident(name).upper())
    print('};')
    emit('iconv_tables', 'struct iconv_table', tables, 1)
    sys.stderr.write('pool %d entries\n' % (len(d) // 2))


HEADER = """/* Generated by tools/gen-iconv-tables.py. Do not edit. The code sets of iconv beyond the Unicode forms and ASCII,
   composed from the mapping files of FreeBSD (share/i18n/csmapper of 566fc6d9420), Unicode's KOI8-R.TXT,
   KOI8-U.TXT and BIG5.TXT (Unicode License V3, https://www.unicode.org/license.txt), the Big5 tables of
   musl 1.2.5 (MIT) and the index of macintosh of the WHATWG Encoding Standard (BSD 3-Clause License, as it is
   part of source code).

"""

CSMAPPER = None
JIS_CODES = [r << 8 | c for r in range(0x21, 0x7f) for c in range(0x21, 0x7f)]


def main():
    global CSMAPPER
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    freebsd, unicode_dir, musl, whatwg = sys.argv[1:]
    CSMAPPER = Csmapper(os.path.join(freebsd, 'share/i18n/csmapper'))
    sets = code_sets(CSMAPPER, unicode_dir, musl, whatwg)
    license_text = read(os.path.dirname(os.path.abspath(__file__)), 'gen-iconv-tables.license')
    output(sets, license_text)


if __name__ == '__main__':
    main()
