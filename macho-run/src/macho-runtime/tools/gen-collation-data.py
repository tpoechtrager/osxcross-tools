#!/usr/bin/env python3
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

"""Generates libc/locale/collation-data.h, the tables of libc/locale/collate.c.
usage: gen-collation-data.py <allkeys.txt> <directory of CLDR's common/collation> > libc/locale/collation-data.h

The inputs are public data of Unicode: the DUCET (https://www.unicode.org/Public/UCA/latest/allkeys.txt, the
tables were made with 18.0.0) and the tailorings of CLDR (sv.xml, da.xml and so on). Neither is part of the
repository. What macOS 26 does with them was measured with strcoll: the characters each locale sorts at all (the
repertoires below), and a few places where its order differs (EXTRA and OWN). Characters outside the repertoire of
a locale only count when everything else is equal, then by their code point. No Apple file is read."""
import re
import sys
import unicodedata
import xml.etree.ElementTree as ET


def load_ducet(path):
    t = {}
    for line in open(path, encoding='utf-8'):
        m = re.match(r'([0-9A-F ]+?)\s*;\s*((?:\[[.*][0-9A-F.]+\])+)', line)
        if m:
            k = tuple(int(x, 16) for x in m.group(1).split())
            t[k] = [tuple(int(x, 16) for x in ce.split('.')) for ce in re.findall(r'\[[.*]([0-9A-F.]+)\]', m.group(2))]
    return t


# A collation element is (primary, secondary, tertiary). Primaries and secondaries are (weight of the DUCET, offset
# of a tailoring), tertiaries (upper case, weight of the DUCET, offset): lower case sorts before upper case.
UPPER = set(range(8, 14)) | {0x1d}


def ducet_ces(c):
    return [((p, 0), (s, 0), ((ter in UPPER), ter, 0)) for p, s, ter in DUCET[(c,)]]


def rules(lang):
    r = ET.parse('%s/%s.xml' % (CLDR, lang)).getroot()
    for c in r.iter('collation'):
        if c.get('type') == 'standard' and c.get('alt') is None:
            text = ' '.join(l.split('#')[0].strip() for l in c.find('cr').text.split('\n'))
            # macOS 26 keeps U+06DF and U+06E1 where the DUCET has them, and has marks of newer versions in the chain
            text = text.replace('<<<\\u06DF<<<\\u06E1', '')
            text = text.replace('<<<\\u065F', '<<<\\u089E<<<\\u089F<<<\\u065F')
            return text.replace('<<<\\u065E', '<<<\\u065E<<<\\u08E3')
    raise KeyError(lang)


def unescape(s):
    return re.sub(r'\\u([0-9A-Fa-f]{4})', lambda m: chr(int(m.group(1), 16)), s)

def tokens(text):
    text = text.replace('\u200e', '').replace('&[last secondary ignorable]', '&\x01')
    text = re.sub(r'\[(?!before)[^]]*(\[[^]]*\])?[^]]*\]', ' ', text)
    for m in re.finditer(r"\[before ([123])\]|&|<<<\*?|<<\*?|<\*?|=\*?|/|'[^']*'|[^\s&<=/\[\]']+", text):
        yield m.group(0)

class Tailoring:
    def __init__(self):
        self.map = {}   # tuple of code points -> CEs
        self.forms = False
        self.n = 0

    def ces(self, s):
        """CEs of a string with the rules so far. The keys of the map are in NFD."""
        d = [ord(x) for x in unicodedata.normalize('NFD', ''.join(map(chr, s)))]
        out = []
        while d:
            for k in range(len(d), 0, -1):
                if tuple(d[:k]) in self.map:
                    out += self.map[tuple(d[:k])]
                    del d[:k]
                    break
            else:
                # a combining mark that follows other marks of a lower class belongs to the base as well
                j = next((j for j in range(2, len(d)) if (d[0], d[j]) in self.map and
                          all(0 < unicodedata.combining(chr(x)) < unicodedata.combining(chr(d[j])) for x in d[1:j])), 0)
                if j:
                    out += self.map[(d[0], d[j])]
                    del d[j], d[0]
                    continue
                c = d.pop(0)
                if (c,) in DUCET:
                    out += ducet_ces(c)
        return out

    def get(self, c):
        """CEs of one character (or contraction) of the repertoire."""
        if c == 0x1ffd:  # GREEK OXIA sorts before the tonos, not as the acute accent
            p, s, ter = self.ces((0x384,))[0]
            return [(p, s, (ter[0], ter[1], ter[2] - 1))]
        if self.forms and c in HARAKAT_FORMS:  # secondary ignorable, before the harakat
            return [((0, 0), (0, 0), (True, 98, HARAKAT_FORMS.index(c)))]
        if c == 0x212a:  # KELVIN SIGN sorts after the subscript k, not as K
            p, s, ter = self.ces((0x2096,))[0]
            return [(p, s, (ter[0], ter[1], ter[2] + 1))]
        if (c,) not in DUCET or self.hit((c,)):
            return self.ces((c,))
        return ducet_ces(c)

    def hit(self, s):
        d = tuple(ord(x) for x in unicodedata.normalize('NFD', ''.join(map(chr, s))))
        return any(d[:k] in self.map for k in range(1, len(d) + 1)) or any((d[0], x) in self.map for x in d[1:])

    def apply(self, text):
        base, before, level, ext, single = None, 0, 0, None, False
        tok = list(tokens(text))
        i = 0
        while i < len(tok):
            t = tok[i]
            if t == '&':
                i += 1
                before = 0
                if tok[i].startswith('[before'):
                    before = int(tok[i][8])
                    i += 1
                if tok[i] == '\x01':
                    base = [((0, 0), (0, 0), (True, 99, 0))]
                else:
                    base = self.ces(tuple(map(ord, unescape(tok[i].strip("'")))))
                w = unescape(tok[i].strip("'"))
                single = len(w) == 1 and (unicodedata.combining(w) > 0 or len(unicodedata.normalize('NFD', w)) > 1)
                i += 1
                continue
            op = t.rstrip('*') if t[0] in '<=' else None
            assert op, (t, text)
            i += 1
            word = unescape(tok[i].strip("'"))
            items = list(word) if t.endswith('*') else [word]
            i += 1
            extension = []
            if i < len(tok) and tok[i] == '/':
                extension = self.ces(tuple(map(ord, unescape(tok[i+1]))))
                i += 2
            for item in items:
                level = {'<': 1, '<<': 2, '<<<': 3, '=': 4}[op]
                head, tail = list(base[:-1]), base[-1]
                p, s, ter = tail
                self.n += 1
                if op == '=' and single and 0x623 <= ord(w) <= 0x626:  # the presentation forms sort before the composed letter
                    self.map[tuple(ord(x) for x in item)] = base[:-1] + [(base[-1][0], base[-1][1], (base[-1][2][0], base[-1][2][1], base[-1][2][2] - 1))]
                    continue
                if before == 1 and level == 1:
                    head, p, s, ter = [], (p[0], p[1] - 1000), (0x20, 0), (False, 2, 0)
                    before = 0
                elif before == 2 and level == 2:
                    s = (s[0], s[1] - 1000)
                    before = 0
                elif level == 1:
                    head, p, s, ter = [], (p[0], p[1] + 1), (0x20, 0), (False, 2, 0)
                elif level == 2:
                    s, ter = (s[0], s[1] + 1), (False, 2, 0)
                elif level == 3:
                    ter = (ter[0], ter[1], ter[2] + 1)
                base = head + [(p, s, ter)]
                self.map[tuple(ord(x) for x in unicodedata.normalize('NFD', item))] = base + extension

HARAKAT_FORMS = [0xfe70, 0xfe71, 0xfe72, 0xfc5e, 0xfe74, 0xfc5f, 0xfe76, 0xfe77, 0xfc60, 0xfcf2, 0xfe78, 0xfe79, 0xfc61,
                 0xfcf3, 0xfe7a, 0xfe7b, 0xfc62, 0xfcf4, 0xfe7c, 0xfe7d, 0xfc63, 0xfe7e, 0xfe7f]

# Where the order of macOS 26 differs from the CLDR rules (measured).
EXTRA = {
    'sv': '&\u00d0<<<\u1d9e<<\ua77a<<<\ua779',
    # macOS 26 puts the small letters of "a with ring" and "aa" before the capital ones
    'da': '&\u00d0<<<\u1d9e<<\ua77a<<<\ua779 &\u00e5<<<aa<<<Aa<<<\u00c5<<<AA',
    'no': '&\u00d0<<<\u1d9e<<\ua77a<<<\ua779',
    'am': '&$<\u1372<\u1373<\u1374<\u1375<\u1376<\u1377<\u1378<\u1379<\u137a<\u137b<\u137c',
    'af': '&\uff4e<<<\u0149',
    'tr': '&\u1d62<<<\u0130',
    'uk': '&\u0406<<<\ua676',
    'sr': '&\u040d<<\u0439<<<\u0419',
    'fa': '&\u060b<\ufdfc',
    'ps': '&\u060b<\ufdfc',
    'ar': '&\ufd3d<<\u06fd',
}

# Rules used instead of the file of CLDR.
OWN = {
    # Catalan in the single-byte code sets still has the letters ch and ll, unlike with UTF-8.
    'ca.ISO8859': '&C<ch<<<cH<<<Ch<<<CH &L<ll<<<lL<<<Ll<<<LL',
    # macOS 26 sorts these as the base letter followed by a letter between u and v.
    'fi': '&[before 1]v<\ue000 &d<<<\u0111/\ue000<<<\u0110/\ue000 &g<<<\u01e5/\ue000<<<\u01e4/\ue000 '
          '&n<<<\u014b/\ue000<<<\u014a/\ue000 &t<<<\u0167/\ue000<<<\u0166/\ue000 &z<<<\u0292/\ue000<<<\u01b7/\ue000 '
          '&Y<<\u00fc<<<\u00dc &[before 1]\u01c0<\u00e5<<<\u00c5<\u00e4<<<\u00c4<<\u00e6<<<\u00c6<\u00f6<<<\u00d6<<\u00f8<<<\u00d8',
    'is': '&[before 1]b<\u00e1<<<\u00c1 &\u1e0f<<\u0111<<<\u0110 &d<\u00f0<<<\u00d0 &[before 1]f<\u00e9<<<\u00c9 &[before 1]j<\u00ed<<<\u00cd '
          '&[before 1]p<\u00f3<<<\u00d3 &[before 1]v<\u00fa<<<\u00da &[before 1]z<\u00fd<<<\u00dd '
          '&[before 1]\u01c0<\u00e6<<<\u00c6<<\u00e4<<<\u00c4<\u00f6<<<\u00d6<<\u00f8<<<\u00d8<\u00e5<<<\u00c5',
    'lv': '&[before 1]d<\u010d<<<\u010c &[before 1]h<\u0123<<<\u0122 &I<<y<<<Y &[before 1]l<\u0137<<<\u0136 '
          '&[before 1]m<\u013c<<<\u013b &[before 1]o<\u0146<<<\u0145 &[before 1]s<\u0157<<<\u0156 &[before 1]t<\u0161<<<\u0160 '
          '&[before 1]\u0292<\u017e<<<\u017d',
}

def tailoring(cov, lang):
    t = Tailoring()
    t.forms = lang == 'ar'
    if 0x2180 in cov:
        t.apply(COMMON)
    if lang in OWN:
        t.apply(OWN[lang])
    elif lang and lang != 'af':
        r = rules(lang)
        if lang == 'hu':  # no letter dzs on macOS 26
            r = re.sub(r'&[Dd][Zz]<[Dd][Zz][Ss]<<<[Dd][Zz][Ss]<<<[Dd][Zz][Ss]|&[Dd][Zz][Ss]<<<[Dd][Dd][Zz][Ss]/[Dd][Zz][Ss]', '', r)
        t.apply(r)
    t.apply(EXTRA.get(lang, ''))
    return t



# The Roman numerals of thousands sort with the punctuation.
COMMON = '&$<\u2180<\u2181<\u2182<\u2186<\u2187<\u2188'

REPERTOIRES = [
    '1-7f aa ba c0-d6 d8-f6 f8-2b8 2e0-2e4 1d00-1d25 1d2c-1d5c 1d62-1d65 1d6b-1d77 1d79-1dbe 1e00-1eff 2071 207f 2090-209c 212a-212b 2132 214e 2160-2188 2c60-2c7f a722-a787 a78b-a7ca a7d0-a7d1 a7d3 a7d5-a7d9 a7f2-a7ff ab30-ab5a ab5c-ab64 ab66-ab69 fb00-fb06 ff21-ff3a ff41-ff59',
    '1-7f aa ba c0-d6 d8-f6 f8-ff',
    '1-7f aa ba c0-d6 d8-f6 f8-ff 152-153 160-161 178 17d-17e',
    '1-7f 1200-1248 124a-124d 1250-1256 1258 125a-125d 1260-1288 128a-128d 1290-12b0 12b2-12b5 12b8-12be 12c0 12c2-12c5 12c8-12d6 12d8-1310 1312-1315 1318-135a 135d-137c 1380-1399 2d80-2d96 2da0-2da6 2da8-2dae 2db0-2db6 2db8-2dbe 2dc0-2dc6 2dc8-2dce 2dd0-2dd6 2dd8-2dde ab01-ab06 ab09-ab0e ab11-ab16 ab20-ab26 ab28-ab2d',
    '1-7f 600-604 606-60b 60d-61a 61c-61e 620-63f 641-652 656-6dc 6de-6ff 750-77f 870-88e 890-891 898-8e1 8e3-8ff fb50-fbc2 fbd3-fd3d fd40-fd8f fd92-fdc7 fdcf fdf0-fdff fe70-fe74 fe76-fefb',
    '1-7f 400-484 487-52f 1c80-1c88 1d2b 1d78 2de0-2dff a640-a69f fe2e',
    '1-7f a4 401 404 406-407 410-44f 451 454 456-457 490-491 2116',
    '1-7f 401-40c 40e-44f 451-45c 45e-45f 490-491',
    '1-7f 401-40c 40e-44f 451-45c 45e-45f',
    '1-7f aa b7 ba c0-d6 d8-f6 f8-2b8 2e0-2e4 1d00-1d25 1d2c-1d5c 1d62-1d65 1d6b-1d77 1d79-1dbe 1e00-1eff 2071 207f 2090-209c 212a-212b 2132 214e 2160-2188 2c60-2c7f a722-a787 a78b-a7ca a7d0-a7d1 a7d3 a7d5-a7d9 a7f2-a7ff ab30-ab5a ab5c-ab64 ab66-ab69 fb00-fb06 ff21-ff3a ff41-ff59',
    '1-7f aa b7 ba c0-d6 d8-f6 f8-ff',
    '1-7f aa b7 ba c0-d6 d8-f6 f8-ff 152-153 160-161 178 17d-17e',
    '9-d 20-7e 85 a0 a4 a7-a8 b0 b4 b8 c1-c2 c4 c7 c9 cb cd-ce d3-d4 d6-d7 da dc-dd df e1-e2 e4 e7 e9 eb ed-ee f3-f4 f6-f7 fa fc-fd 102-107 10c-111 118-11b 139-13a 13d-13e 141-144 147-148 150-151 154-155 158-15b 15e-165 16e-171 179-17e 2c7 2d8-2d9 2db 2dd',
    '9-d 20-7e 85 a0-ac ae-ff',
    '9-d 20-7e 85 a0-a3 a5 a7 a9-ac ae-b3 b5-b7 b9-bb bf-ff 152-153 160-161 178 17d-17e 20ac',
    '1-7f b5 345 370-373 375-377 37a-37d 37f 384 386 388-38a 38c 38e-3a1 3a3-3e1 3f0-3ff 1d26-1d2a 1d5d-1d61 1d66-1d6a 1dbf 1f00-1f15 1f18-1f1d 1f20-1f45 1f48-1f4d 1f50-1f57 1f59 1f5b 1f5d 1f5f-1f7d 1f80-1fb4 1fb6-1fc4 1fc6-1fd3 1fd6-1fdb 1fdd-1fef 1ff2-1ff4 1ff6-1ffe 2126',
    '1-7f 37a 384 386 388-38a 38c 38e-3a1 3a3-3ce',
    '9-d 20-7e',
    '1-7f 600-604 606-60b 60d-61a 61c-61e 620-63f 641-64d 64f-651 654 656-66f 671-6dc 6de-6ff 750-77f 870-88e 890-891 898-8e1 8e3-8ff 200c-200d fb50-fbc2 fbd3-fd3d fd40-fd8f fd92-fdc7 fdcf fdf0-fdff fe70-fe74 fe76-fefb',
    '1-7f 600-604 606-60b 60d-61a 61c-61e 620-63f 641-64d 64f-651 654 656-66f 671-6dc 6de-6ff 750-77f 870-88e 890-891 898-8e1 8e3-8ff fb50-fbc2 fbd3-fd3d fd40-fd8f fd92-fdc7 fdcf fdf0-fdff fe70-fe74 fe76-fefb',
    '1-7f 591-5c7 5d0-5ea 5ef-5f4 fb1d-fb36 fb38-fb3c fb3e fb40-fb41 fb43-fb44 fb46-fb4e',
    '1-7f 900-950 955-963 966-97f a8e0-a8fe',
    '1-7f',
    '1-7f 531-556 559-58a 58d-58f fb13-fb16',
    '1-7f c4-c6 c9 d3 d5-d6 d8 dc df e4-e6 e9 f3 f5-f6 f8 fc 100-101 104-107 10c-10d 112-113 116-119 122-123 12a-12b 12e-12f 136-137 13b-13c 141-146 14c-14d 156-157 15a-15b 160-161 16a-16b 172-173 179-17e',
    '1-7f c1-c6 c9 cb cd-ce d4-d6 d8 da-dc df e1-e6 e9 eb ed-ee f4-f6 f8 fa-fc 100-101 104-105 10c-10d 110-113 116-119 122-123 128-12b 12e-12f 136-138 13b-13c 145-146 14a-14d 156-157 160-161 166-16b 172-173 17d-17e',
    '1-7f c1-c2 c4 c7 c9 cb cd-ce d3-d4 d6 da dc-dd df e1-e2 e4 e7 e9 eb ed-ee f3-f4 f6 fa fc-fd 102-107 10c-111 118-11b 139-13a 13d-13e 141-144 147-148 150-151 154-155 158-15b 15e-165 16e-171 179-17e',
    '1-7f 401 404 407 40e 410-44f 451 454 457 45e',
    '1-7f 401 410-44f 451',
    '9-d 20-7e 85 a0 a7 401-40c 40e-44f 451-45c 45e-45f 2116',
    '1-7f aa ba c0-cf d1-d6 d8-dc df-ef f1-f6 f8-fc ff 11e-11f 130-131 15e-15f',
    '1-7f 2bc 400-484 487-52f 1c80-1c88 1d2b 1d78 2de0-2dff a640-a69f fe2e',
    '1-7f 401 404 406-407 410-44f 451 454 456-457 490-491',
]
# the tailoring of French in Canada has no rules, only [backwards 2]: the accents are compared from the end
BACKWARDS = 'fr_CA'
LOCALES = {
    'af': (0, 'af'),
    'af.ISO8859-1': (1, 'af'),
    'af.ISO8859-15': (2, 'af'),
    'am': (3, 'am'),
    'ar': (4, 'ar'),
    'be': (5, 'be'),
    'be.CP1131': (6, 'be'),
    'be.CP1251': (7, 'be'),
    'be.ISO8859-5': (8, 'be'),
    'bg': (5, 'bg'),
    'bg.CP1251': (7, 'bg'),
    'ca': (9, None),
    'ca.ISO8859-1': (10, 'ca.ISO8859'),
    'ca.ISO8859-15': (11, 'ca.ISO8859'),
    'cs': (0, 'cs'),
    'cs.ISO8859-2': (12, 'cs'),
    'da': (0, 'da'),
    'da.ISO8859-1': (13, 'da'),
    'da.ISO8859-15': (14, 'da'),
    'de': (0, None),
    'de.ISO8859-1': (1, None),
    'de.ISO8859-15': (2, None),
    'el': (15, 'el'),
    'el.ISO8859-7': (16, 'el'),
    'en': (0, None),
    'en.ISO8859-1': (1, None),
    'en.ISO8859-15': (2, None),
    'en.US-ASCII': (17, None),
    'es': (0, 'es'),
    'es.ISO8859-1': (1, 'es'),
    'es.ISO8859-15': (2, 'es'),
    'et': (0, 'et'),
    'et.ISO8859-1': (1, 'et'),
    'et.ISO8859-15': (2, 'et'),
    'eu': (0, None),
    'eu.ISO8859-1': (1, None),
    'eu.ISO8859-15': (2, None),
    'fa': (18, 'ps'),
    'fa_IR': (19, 'fa'),
    'fi': (0, 'fi'),
    'fi.ISO8859-1': (1, 'fi'),
    'fi.ISO8859-15': (2, 'fi'),
    'fr': (0, None),
    'fr_CA': (0, 'fr_CA'),
    'fr.ISO8859-1': (1, None),
    'fr_CA.ISO8859-1': (1, 'fr_CA'),
    'fr.ISO8859-15': (2, None),
    'fr_CA.ISO8859-15': (2, 'fr_CA'),
    'ga': (0, None),
    'he': (20, 'he'),
    'hi': (21, 'hi'),
    'hr': (22, None),
    'hr.ISO8859-2': (12, 'hr'),
    'hu': (0, 'hu'),
    'hu.ISO8859-2': (12, 'hu'),
    'hy': (23, 'hy'),
    'is': (0, 'is'),
    'is.ISO8859-1': (1, 'is'),
    'is.ISO8859-15': (2, 'is'),
    'it': (0, None),
    'it.ISO8859-1': (1, None),
    'it.ISO8859-15': (2, None),
    'ja': (22, None),
    'ja.SJIS': (22, None),
    'ja.eucJP': (22, None),
    'kk': (5, 'kk'),
    'ko': (22, None),
    'ko.CP949': (22, None),
    'ko.eucKR': (22, None),
    'lt': (0, 'lt'),
    'lt.ISO8859-13': (24, 'lt'),
    'lt.ISO8859-4': (25, 'lt'),
    'lv': (0, 'lv'),
    'lv.ISO8859-13': (24, 'lv'),
    'mn': (5, None),
    'nb': (0, 'no'),
    'nb.ISO8859-1': (13, 'no'),
    'nb.ISO8859-15': (14, 'no'),
    'nl': (0, None),
    'nl.ISO8859-1': (1, None),
    'nl.ISO8859-15': (2, None),
    'nn': (0, 'no'),
    'nn.ISO8859-1': (13, 'no'),
    'nn.ISO8859-15': (14, 'no'),
    'no': (1, None),
    'no.ISO8859-1': (1, None),
    'no.ISO8859-15': (2, None),
    'pl': (0, 'pl'),
    'pl.ISO8859-2': (26, 'pl'),
    'pt': (0, None),
    'pt.ISO8859-1': (1, None),
    'pt.ISO8859-15': (2, None),
    'ro': (0, 'ro'),
    'ro.ISO8859-2': (26, 'ro'),
    'ru': (5, None),
    'ru.CP1251': (7, None),
    'ru.CP866': (27, None),
    'ru.ISO8859-5': (8, None),
    'ru.KOI8-R': (28, None),
    'se': (0, 'se'),
    'sk': (0, 'sk'),
    'sk.ISO8859-2': (12, 'sk'),
    'sl': (0, 'sl'),
    'sl.ISO8859-2': (26, 'sl'),
    'sr': (5, 'sr'),
    'sr.ISO8859-2': (26, None),
    'sr.ISO8859-5': (29, 'sr'),
    'sr@latin': (0, 'hr'),
    'sr_YU': (22, None),
    'sv': (0, 'sv'),
    'sv.ISO8859-1': (1, 'sv'),
    'sv.ISO8859-15': (2, 'sv'),
    'tr': (0, 'tr'),
    'tr.ISO8859-9': (30, 'tr'),
    'uk': (31, 'uk'),
    'uk.CP1251': (7, 'uk'),
    'uk.ISO8859-5': (8, 'uk'),
    'uk.KOI8-U': (32, 'uk'),
    'zh': (22, None),
    'zh.Big5': (22, None),
    'zh.Big5HKSCS': (22, None),
    'zh.GB18030': (22, None),
    'zh.GB2312': (22, None),
    'zh.GBK': (22, None),
    'zh.eucCN': (22, None),
}


def ranges(s):
    r = []
    for c in sorted(s):
        if r and c <= r[-1][1] + 1:
            r[-1][1] = c
        else:
            r.append([c, c])
    return r


def parse_ranges(text):
    out = []
    for w in text.split():
        a, _, b = w.partition('-')
        out += range(int(a, 16), int(b or a, 16) + 1)
    return out


def tailored(cov, lang):
    """The CEs of the characters of a repertoire and of its contractions."""
    t = tailoring(cov, None if lang == BACKWARDS else lang)
    chars = {c: t.get(c) for c in cov}
    contr = {k: v for k, v in t.map.items() if len(k) > 1 and not unicodedata.combining(chr(k[1]))}
    # the last letter of a contraction of the rules can have a precomposed form, such as z with caron in "d z-caron"
    for k, ces in list(contr.items()):
        if len(k) == 3 and unicodedata.combining(chr(k[2])):
            c = unicodedata.normalize('NFC', chr(k[1]) + chr(k[2]))
            if len(c) == 1 and ord(c) in cov:
                contr[(k[0], ord(c))] = ces
    # a contraction also takes an accented last letter: "a" and "a with diaeresis" are the "aa" of Danish
    for k, ces in list(contr.items()):
        for c in cov:
            d = [ord(x) for x in unicodedata.normalize('NFD', chr(c))]
            if len(d) > 1 and d[0] == k[-1] and all(unicodedata.combining(chr(x)) for x in d[1:]):
                contr[k[:-1] + (c,)] = ces + [ce for x in d[1:] for ce in t.ces((x,))]
    return chars, contr


def main():
    reps = [parse_ranges(r) for r in REPERTOIRES]
    keys = []  # (repertoire, tailoring) of each table
    for v in LOCALES.values():
        if v not in keys:
            keys.append(v)
    keys.sort(key=lambda k: (k[0], k[1] or ''))
    union = sorted(set().union(*reps))
    base = tailored(union, None)[0]
    tables = [tailored(reps[r], lang) for r, lang in keys]

    used = [ce for ces in base.values() for ce in ces]
    for chars, contr in tables:
        used += [ce for ces in list(chars.values()) + list(contr.values()) for ce in ces]
    zero = ((0, 0), (0, 0), (False, 0, 0))
    ranks = [{w: i + 1 for i, w in enumerate(sorted({ce[n] for ce in used} - {zero[n]}))} for n in range(3)]
    ranks[0][zero[0]] = ranks[1][zero[1]] = ranks[2][zero[2]] = 0
    assert max(ranks[0].values()) < 1 << 16 and max(ranks[1].values()) < 1 << 9 and max(ranks[2].values()) < 1 << 7, \
        [max(r.values()) for r in ranks]

    pool, at = [], {}

    def ref(ces):
        """Offset and count of a sequence of CEs in the pool."""
        k = tuple(ranks[0][p] << 16 | ranks[1][s] << 7 | ranks[2][t] for p, s, t in ces)
        if k not in at:
            at[k] = len(pool)
            pool.extend(k)
        assert len(k) < 256 and at[k] < 1 << 24
        return at[k] << 8 | len(k)

    base_ref = {c: ref(base[c]) for c in union}
    ovr_cp, ovr_val, contr_rows, rows, rng = [], [], [], [], []
    rep_at = []
    for r in reps:
        first = len(rng)
        rng += ranges(r)
        rep_at.append((first, len(rng) - first))
    for (r, lang), (chars, contr) in zip(keys, tables):
        o = len(ovr_cp)
        for c in sorted(chars):
            v = ref(chars[c])
            if v != base_ref[c]:
                ovr_cp.append(c)
                ovr_val.append(v)
        k = len(contr_rows)
        for s in sorted(contr):
            assert 2 <= len(s) <= 3 and max(s) < 0x10000
            contr_rows.append((s + (0,) * (3 - len(s)), ref(contr[s])))
        rows.append((rep_at[r][0], rep_at[r][1], o, len(ovr_cp) - o, k, len(contr_rows) - k, lang == BACKWARDS))
    assert max(union) < 0x10000

    w = sys.stdout.write

    def array(decl, values, per=8, fmt='0x%x'):
        w('static const %s = {\n' % decl)
        for i in range(0, len(values), per):
            w('  ' + ', '.join(fmt % v for v in values[i:i + per]) + ',\n')
        w('};\n')

    w('/* Generated by tools/gen-collation-data.py from the DUCET and the collation rules of CLDR. Do not edit.\n\n')
    w(LICENSE)
    w('*/\n')
    array('unsigned coll_ces[]', pool)
    array('unsigned short coll_cp[]', union, 12)
    array('unsigned coll_val[]', [base_ref[c] for c in union])
    array('unsigned short coll_ovr_cp[]', ovr_cp, 12)
    array('unsigned coll_ovr_val[]', ovr_val)
    w('static const unsigned short coll_range[][2] = {\n')
    for a, b in rng:
        w('  {0x%x, 0x%x},\n' % (a, b))
    w('};\n')
    w('struct coll_contr { unsigned short c[3]; unsigned val; };\n')
    w('static const struct coll_contr coll_contr[] = {\n')
    for s, v in contr_rows:
        w('  {{0x%x, 0x%x, 0x%x}, 0x%x},\n' % (s + (v,)))
    w('};\n')
    w('struct coll_table { unsigned short range, nranges, ovr, novr, contr, ncontr, backwards; };\n')
    w('static const struct coll_table coll_tables[] = {\n')
    for row, (r, lang) in zip(rows, keys):
        w('  {%d, %d, %d, %d, %d, %d, %d}, /* repertoire %d, %s */\n' % (row + (r, lang or 'no tailoring')))
    w('};\n')
    w('static const struct { const char* name; unsigned char table; } coll_names[] = {\n')
    for name, v in sorted(LOCALES.items()):
        w('  {"%s", %d},\n' % (name, keys.index(v)))
    w('};\n')


LICENSE = """UNICODE LICENSE V3

Copyright (c) 1991-2026 Unicode, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy of data files and any associated
documentation (the "Data Files") or software and any associated documentation (the "Software") to deal in the Data
Files or Software without restriction, including without limitation the rights to use, copy, modify, merge,
publish, distribute, and/or sell copies of the Data Files or Software, and to permit persons to whom the Data Files
or Software are furnished to do so, provided that either (a) this copyright and permission notice appear with all
copies of the Data Files or Software, or (b) this copyright and permission notice appear in associated
Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF THIRD
PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL
INDIRECT OR CONSEQUENTIAL DAMAGES, OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER
IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
PERFORMANCE OF THE DATA FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall not be used in advertising or otherwise to
promote the sale, use or other dealings in these Data Files or Software without prior written authorization of the
copyright holder.
"""

DUCET = load_ducet(sys.argv[1])
CLDR = sys.argv[2]
main()
