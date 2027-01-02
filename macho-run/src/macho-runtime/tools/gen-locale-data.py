#!/usr/bin/env python3
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: MIT

"""Generates libc/locale/locale-data.h: the locale names of the emulator and the data of their LC_NUMERIC, LC_MONETARY,
LC_TIME and LC_MESSAGES categories, which the C library serves through localeconv and nl_langinfo.

usage: gen-locale-data.py <share> <common> > libc/locale/locale-data.h

<share> is the directory share/ of FreeBSD releng/13.5 (monetdef, numericdef, timedef, msgdef):
  git clone --filter=blob:none --no-checkout --depth 1 --branch releng/13.5 https://github.com/freebsd/freebsd-src
  git -C freebsd-src sparse-checkout set share/monetdef share/numericdef share/timedef share/msgdef
  git -C freebsd-src checkout
<common> is the directory common/ of cldr-common-49.zip (https://unicode.org/Public/cldr/49/).

The data of a name come from the FreeBSD file of the name, found as the Makefiles of FreeBSD install and link
them, or from the file of the same language and country in another code set. What FreeBSD has no file for
comes from CLDR, converted to the forms of the FreeBSD files; the yes and no expressions as GeneratePOSIX of
the CLDR tools (release 34) makes them. The single-byte code sets get their tables from Python's codecs."""
import os
import re
import sys
import unicodedata
import xml.etree.ElementTree as ET

# The supported names: a language and country, then its code sets; "-" is the name without a code set.
NAMES = """
af_ZA - ISO8859-1 ISO8859-15 UTF-8
am_ET - UTF-8
ar_AE - UTF-8
ar_EG - UTF-8
ar_JO - UTF-8
ar_MA - UTF-8
ar_QA - UTF-8
ar_SA - UTF-8
be_BY - CP1131 CP1251 ISO8859-5 UTF-8
bg_BG - CP1251 UTF-8
ca_AD - ISO8859-1 ISO8859-15 UTF-8
ca_ES - ISO8859-1 ISO8859-15 UTF-8
ca_FR - ISO8859-1 ISO8859-15 UTF-8
ca_IT - ISO8859-1 ISO8859-15 UTF-8
cs_CZ - ISO8859-2 UTF-8
da_DK - ISO8859-1 ISO8859-15 UTF-8
de_AT - ISO8859-1 ISO8859-15 UTF-8
de_CH - ISO8859-1 ISO8859-15 UTF-8
de_DE - ISO8859-1 ISO8859-15 UTF-8
el_GR - ISO8859-7 UTF-8
en_AU - ISO8859-1 ISO8859-15 US-ASCII UTF-8
en_CA - ISO8859-1 ISO8859-15 US-ASCII UTF-8
en_GB - ISO8859-1 ISO8859-15 US-ASCII UTF-8
en_HK - ISO8859-1 UTF-8
en_IE - ISO8859-1 ISO8859-15 UTF-8
en_IN - UTF-8
en_NZ - ISO8859-1 ISO8859-15 US-ASCII UTF-8
en_PH - UTF-8
en_SG - ISO8859-1 UTF-8
en_US - ISO8859-1 ISO8859-15 US-ASCII UTF-8
en_ZA - ISO8859-1 ISO8859-15 US-ASCII UTF-8
es_AR - ISO8859-1 UTF-8
es_CR - UTF-8
es_ES - ISO8859-1 ISO8859-15 UTF-8
es_MX - ISO8859-1 UTF-8
et_EE - ISO8859-1 ISO8859-15 UTF-8
eu_ES - ISO8859-1 ISO8859-15 UTF-8
fa_AF - UTF-8
fa_IR - UTF-8
fi_FI - ISO8859-1 ISO8859-15 UTF-8
fr_BE - ISO8859-1 ISO8859-15 UTF-8
fr_CA - ISO8859-1 ISO8859-15 UTF-8
fr_CH - ISO8859-1 ISO8859-15 UTF-8
fr_FR - ISO8859-1 ISO8859-15 UTF-8
ga_IE - UTF-8
he_IL - UTF-8
hi_IN - ISCII-DEV UTF-8
hr_HR - ISO8859-2 UTF-8
hu_HU - ISO8859-2 UTF-8
hy_AM - ARMSCII-8 UTF-8
is_IS - ISO8859-1 ISO8859-15 UTF-8
it_CH - ISO8859-1 ISO8859-15 UTF-8
it_IT - ISO8859-1 ISO8859-15 UTF-8
ja_JP - SJIS UTF-8 eucJP
kk_KZ - PT154 UTF-8
ko_KR - CP949 UTF-8 eucKR
la_LN ISO8859-1 ISO8859-15 ISO8859-2 ISO8859-4 US-ASCII
lt_LT - ISO8859-13 ISO8859-4 UTF-8
lv_LV - ISO8859-13 UTF-8
mn_MN - UTF-8
nb_NO - ISO8859-1 ISO8859-15 UTF-8
nl_BE - ISO8859-1 ISO8859-15 UTF-8
nl_NL - ISO8859-1 ISO8859-15 UTF-8
nn_NO - ISO8859-1 ISO8859-15 UTF-8
no_NO - ISO8859-1 ISO8859-15 UTF-8
pl_PL - ISO8859-2 UTF-8
pt_BR - ISO8859-1 UTF-8
pt_PT - ISO8859-1 ISO8859-15 UTF-8
ro_RO - ISO8859-2 UTF-8
ru_RU - CP1251 CP866 ISO8859-5 KOI8-R UTF-8
se_FI - UTF-8
se_NO - UTF-8
sk_SK - ISO8859-2 UTF-8
sl_SI - ISO8859-2 UTF-8
sr_RS - ISO8859-2 ISO8859-5 UTF-8 UTF-8@latin
sr_YU - ISO8859-2 ISO8859-5 UTF-8
sv_FI - ISO8859-1 ISO8859-15 UTF-8
sv_SE - ISO8859-1 ISO8859-15 UTF-8
tr_TR - ISO8859-9 UTF-8
uk_UA - CP1251 ISO8859-5 KOI8-U UTF-8
zh_CN - GB18030 GB2312 GBK UTF-8 eucCN
zh_HK - Big5HKSCS UTF-8
zh_TW - Big5 UTF-8
"""
# Names that have the characters of a code set only (LC_CTYPE).
CTYPE_ONLY = ["C.UTF-8", "UTF-8"]

# Names without a category: setlocale fails for it. Latin has a time and date format only.
NOT_SUPPORTED = {name: ["monetdef", "numericdef", "msgdef"] for name in
                 ["la_LN.ISO8859-1", "la_LN.ISO8859-15", "la_LN.ISO8859-2", "la_LN.ISO8859-4", "la_LN.US-ASCII"]}
NOT_SUPPORTED["sr_RS.ISO8859-2"] = ["msgdef"]
# The bit of each category in ldef.have (collate and ctype are bits 0 and 1).
BITS = {"monetdef": 2, "numericdef": 3, "timedef": 4, "msgdef": 5}
CODECS = {"UTF-8": "utf-8", "UTF-8@latin": "utf-8", "US-ASCII": "ascii", "ISO8859-1": "iso8859-1", "ISO8859-2": "iso8859-2",
          "ISO8859-4": "iso8859-4", "ISO8859-5": "iso8859-5", "ISO8859-7": "iso8859-7", "ISO8859-9": "iso8859-9",
          "ISO8859-13": "iso8859-13", "ISO8859-15": "iso8859-15", "KOI8-R": "koi8-r", "KOI8-U": "koi8-u",
          "CP1251": "cp1251", "CP866": "cp866", "CP949": "cp949", "CP1131": "cp1125", "PT154": "ptcp154",
          "eucCN": "gb2312", "eucJP": "euc_jp", "eucKR": "euc_kr", "GB2312": "gb2312", "GBK": "gbk",
          "GB18030": "gb18030", "Big5": "big5", "Big5HKSCS": "big5hkscs", "SJIS": "shift_jis"}
# Norway has one set of files, under Bokmal; Serbia replaced Yugoslavia.
SUCCESSOR = {"no_NO": "nb_NO", "sr_YU": "sr_RS"}
# No codec: such a name gets only what is ASCII, unless FreeBSD has a file for it.
NO_CODEC = {"ARMSCII-8", "ISCII-DEV"}

MONTHS = ["1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"]
DAYS = ["sun", "mon", "tue", "wed", "thu", "fri", "sat"]


def codec(cs):
    return "ascii" if cs in NO_CODEC else CODECS[cs]


def names():
    out = [(n, None, "UTF-8") for n in CTYPE_ONLY]
    for line in NAMES.split("\n"):
        f = line.split()
        if f:
            out += [(f[0] if c == "-" else f[0] + "." + c, f[0], "" if c == "-" else c) for c in f[1:]]
    return out


# ---- the FreeBSD files ----

def freebsd_map(share, cat):
    """name "ll_CC.CODESET" -> source file, as the Makefile installs and links them (LOCALES, SAME)"""
    d = os.path.join(share, cat)
    files = {}
    same = []
    for line in open(os.path.join(d, "Makefile"), encoding="ascii"):
        f = line.split()
        if f[:1] == ["LOCALES+="]:
            files[f[1]] = os.path.join(d, f[1] + ".src")
        elif f[:1] == ["SAME+="]:
            same.append((f[1], f[2]))
    for src, dst in same:
        files.setdefault(dst, files[src])
    for n in files:
        if not os.path.exists(files[n]):
            raise SystemExit("missing %s" % files[n])
    return files


def freebsd_lines(path):
    d = open(path, "rb").read().split(b"\n")
    if d and d[-1] == b"":
        d.pop()
    # Comments are "#" alone or "# text", as the Makefiles of FreeBSD filter them.
    return [x for x in d if x != b"#" and not x.startswith(b"# ")]


def freebsd_data(files, locale, cs):
    """The lines of a category in the code set cs, or None."""
    want = cs or "UTF-8"
    if locale not in {n.split(".", 1)[0] for n in files}:
        locale = SUCCESSOR.get(locale, locale)
    path = files.get("%s.%s" % (locale, want))
    if path:
        return freebsd_lines(path)
    if want.endswith("@latin"):
        return None
    # The file of another code set of the same language and country.
    have = sorted((n.split(".", 1)[1] for n in files if n.split(".", 1)[0] == locale),
                  key=lambda c: (c != "UTF-8", c != "ISO8859-15", c))
    for other in have:
        try:
            return [x.decode(codec(other)).encode(codec(want)) for x in freebsd_lines(files["%s.%s" % (locale, other)])]
        except (UnicodeError, KeyError):
            pass
    return None


# ---- CLDR ----

class Cldr:
    def __init__(self, common):
        self.main = os.path.join(common, "main")
        self.docs = {}
        sup = ET.parse(os.path.join(common, "supplemental", "supplementalData.xml")).getroot()
        self.parents = {}
        for group in sup.findall("parentLocales"):
            if group.get("component") is None:
                for p in group.findall("parentLocale"):
                    for c in p.get("locales").split():
                        self.parents[c] = p.get("parent")
        self.currency = {}
        for region in sup.find("currencyData").findall("region"):
            cur = [c for c in region.findall("currency") if c.get("to") is None and c.get("tender") != "false"]
            if cur:
                self.currency[region.get("iso3166")] = max(cur, key=lambda c: c.get("from", "")).get("iso4217")
        self.digits = {i.get("iso4217"): int(i.get("digits")) for i in sup.find("currencyData/fractions")}

    def doc(self, name):
        if name not in self.docs:
            p = os.path.join(self.main, name + ".xml")
            self.docs[name] = ET.parse(p).getroot() if os.path.exists(p) else None
        return self.docs[name]

    def chain(self, locale, latin):
        lang, cc = locale.split("_")
        script = {"zh_CN": "Hans", "zh_TW": "Hant", "zh_HK": "Hant", "sr_RS": "Cyrl", "sr_YU": "Cyrl"}.get(locale)
        if latin:
            script = "Latn"
        if lang == "no":
            lang = "nb"
        cc = {"YU": "RS"}.get(cc, cc)
        cur = "%s_%s_%s" % (lang, script, cc) if script else "%s_%s" % (lang, cc)
        if self.doc(lang) is None:
            cur = "en"  # Latin: CLDR has no data for it
        out = []
        while cur != "root":
            out.append(cur)
            cur = self.parents.get(cur) or (cur.rsplit("_", 1)[0] if "_" in cur else "root")
        out.append("root")
        return [self.doc(n) for n in out if self.doc(n) is not None]

    def get(self, chain, path):
        """The text of a path of (tag, attributes) through the locales of chain, following the aliases of root."""
        for _ in range(20):
            for doc in chain:
                e = doc
                for tag, attr in path:
                    for c in e.findall(tag):
                        if c.get("alt") is None and all(c.get(k) == v for k, v in attr.items()):
                            e = c
                            break
                    else:
                        e = None
                        break
                if e is not None and e.text is not None:
                    return e.text
            path = self.alias(chain[-1], path)
            if path is None:
                return None
        return None

    def alias(self, root, path):
        e = root
        for i, (tag, attr) in enumerate(path):
            for c in e.findall(tag):
                if all(c.get(k) == v for k, v in attr.items()):
                    e = c
                    break
            else:
                return None
            a = e.find("alias")
            if a is not None:
                new = list(path[:i + 1])
                for step in a.get("path").split("/"):
                    if step == "..":
                        new.pop()
                    else:
                        m = re.match(r"(\w+)(?:\[@(\w+)='([^']*)'\])?", step)
                        new.append((m.group(1), {m.group(2): m.group(3)} if m.group(2) else {}))
                return new + list(path[i + 1:])
        return None


def p(spec):
    out = []
    for step in spec.split("/"):
        tag, *attr = step.split(":")
        out.append((tag, dict(a.split("=") for a in attr)))
    return out


def clean(s):
    return re.sub("[\u200e\u200f\u061c]", "", s)


def date_format(pattern):
    """A short date pattern of CLDR as a strftime format with a four digit year and two digit day and month."""
    out = ""
    for m in re.finditer(r"'([^']*)'|(d+|M+|L+|y+)|(.)", pattern):
        if m.group(1) is not None:
            out += m.group(1) or "'"
        elif m.group(2):
            f = m.group(2)
            out += "%d" if f[0] == "d" else "%Y" if f[0] == "y" else "%m" if len(f) < 3 else "%b"
        else:
            out += m.group(3)
    return out


def cldr_time(cldr, chain):
    cal = "dates/calendars/calendar:type=gregorian/"
    out = []
    for width in ("abbreviated", "wide"):
        out += [cldr.get(chain, p(cal + "months/monthContext:type=format/monthWidth:type=%s/month:type=%s" % (width, m)))
                for m in MONTHS]
    for width in ("abbreviated", "wide"):
        out += [cldr.get(chain, p(cal + "days/dayContext:type=format/dayWidth:type=%s/day:type=%s" % (width, d)))
                for d in DAYS]
    date = date_format(clean(cldr.get(chain, p(cal + "dateFormats/dateFormatLength:type=short/dateFormat/pattern"))))
    day_first = date.index("%d") < date.index("%m" if "%m" in date else "%b")
    ampm = [cldr.get(chain, p(cal + "dayPeriods/dayPeriodContext:type=format/dayPeriodWidth:type=abbreviated/"
                              "dayPeriod:type=" + t)) for t in ("am", "pm")]
    out += ["%H:%M:%S", date, "%a %e %b %X %Y" if day_first else "%a %b %e %X %Y"] + ampm
    out += ["dm" if day_first else "md", "%I:%M:%S %p"]
    return [clean(x) for x in out]


def symbol(cldr, chain, what):
    return cldr.get(chain, p("numbers/symbols:numberSystem=latn/" + what))


def grouping_of(pattern):
    """POSIXGrouping of the CLDR tools: the sizes of the groups of a number pattern, from the right."""
    end = pattern.find(".")
    if end < 0:
        end = len(pattern)
    groups = []
    while True:
        j = pattern.rfind(",", 0, end)
        if j <= 0:
            break
        groups.append(str(end - j - 1))
        end = j
    return ";".join(groups) or "-1"


def cldr_numeric(cldr, chain):
    pattern = cldr.get(chain, p("numbers/decimalFormats:numberSystem=latn/decimalFormatLength/decimalFormat/pattern"))
    return [clean(symbol(cldr, chain, "decimal")), clean(symbol(cldr, chain, "group")), grouping_of(pattern)]


def cldr_monetary(cldr, chain, locale, cs):
    code = cldr.currency[locale.split("_")[1].replace("YU", "RS")]
    sym = clean(cldr.get(chain, p("numbers/currencies/currency:type=%s/symbol" % code)) or code)
    try:
        sym.encode(codec(cs or "UTF-8"))
    except UnicodeError:
        sym = code
    pattern = clean(cldr.get(chain, p("numbers/currencyFormats:numberSystem=latn/currencyFormatLength/"
                                      "currencyFormat:type=standard/pattern"))).split(";")[0]
    before = pattern.index("\u00a4") < min(i for i in (pattern.find("#"), pattern.find("0")) if i >= 0)
    space = bool(re.search("[\\s\u00a0\u202f]\u00a4|\u00a4[\\s\u00a0\u202f]", pattern))
    mdp = cldr.get(chain, p("numbers/symbols:numberSystem=latn/currencyDecimal")) or symbol(cldr, chain, "decimal")
    mts = cldr.get(chain, p("numbers/symbols:numberSystem=latn/currencyGroup")) or symbol(cldr, chain, "group")
    digits = str(cldr.digits.get(code, cldr.digits["DEFAULT"]))
    return [code + " ", sym, clean(mdp), clean(mts), grouping_of(pattern), "", "-", digits, digits,
            "1" if before else "0", "1" if space else "0", "1" if before else "0", "1" if space else "0", "1", "1"]


def yes_no_expr(words):
    """POSIXYesNoExpr of the CLDR tools: the words that are in lower case, the letters after the first one optional."""
    out = []
    for w in words.split(":"):
        if not w or w.lower() != w:
            continue
        s = ""
        for i, c in enumerate(w):
            if c != c.upper() and len(c.upper()) == 1:
                s += ("(" if i == 1 else "") + "[" + c + c.upper() + "]"
            else:
                s += c
        if len(w) > 1 and "(" in s:
            s += ")?"
        out.append(s)
    return "^((" + ")|(".join(out) + "))"


def cldr_messages(cldr, chain, cs):
    lists = []
    for key, english in (("yesstr", "yes:y:YES:Y"), ("nostr", "no:n:NO:N")):
        s = cldr.get(chain, p("posix/messages/" + key))
        words = english if s is None else s
        if s is not None:
            if s != s.upper():
                words += ":" + s.upper()
            if not s.startswith(english.split(":")[0] + ":"):
                words += ":" + english
        keep = []
        for w in clean(words).split(":"):
            try:
                w.encode(codec(cs or "UTF-8"))
                keep.append(w)
            except UnicodeError:
                pass
        lists.append(":".join(keep))
    return [yes_no_expr(lists[0]), yes_no_expr(lists[1]), lists[0], lists[1]]


def encode(values, cs, name):
    """The strings in the code set. What it lacks is replaced: the narrow no-break space by the no-break space,
    that by a space, accented letters by the plain ones."""
    want = codec(cs or "UTF-8")
    out = []
    for v in values:
        for f in (lambda s: s, lambda s: s.replace("\u202f", "\u00a0"),
                  lambda s: s.replace("\u202f", " ").replace("\u00a0", " ").replace("\u2019", "'"),
                  lambda s: "".join(c for c in unicodedata.normalize("NFKD", s.replace("\u2019", "'"))
                                    if not unicodedata.combining(c))):
            try:
                out.append(f(v).encode(want))
                break
            except UnicodeError:
                pass
        else:
            raise SystemExit("%s: %r is not in the code set" % (name, v))
    return out


# ---- the tables ----

pool = bytearray()
pool_at = {}
strs = []  # string id -> offset in pool
str_id = {}


def sid(b):
    if b not in str_id:
        if b not in pool_at:
            pool_at[b] = len(pool)
            pool.extend(b + b"\0")
        str_id[b] = len(strs)
        strs.append(pool_at[b])
    return str_id[b]


def grouping(b):
    out = bytearray()
    for n in b.split(b";"):
        if n.strip() == b"":
            continue
        v = int(n)
        out.append(127 if v < 0 else v)
    return bytes(out)


def record(cat, d):
    if cat == "numericdef":
        return (sid(d[0]), sid(d[1]), sid(grouping(d[2])))
    if cat == "monetdef":
        nums = tuple(127 if int(x) < 0 else int(x) for x in d[7:15])
        return (sid(d[0]), sid(d[1]), sid(d[2]), sid(d[3]), sid(grouping(d[4])), sid(d[5]), sid(d[6]), nums)
    if cat == "timedef":
        # 12 short and 12 long month names, 7 short and 7 long day names, the time, date, date and time
        # formats, am and pm (43 lines), then the date order and the 12 hour time format (the last two).
        return tuple(sid(x) for x in d[:43]) + (sid(d[-2]), sid(d[-1]))
    return tuple(sid(x) for x in (d + [b"", b""])[:4])


CATS = ["monetdef", "numericdef", "timedef", "msgdef"]
SINGLE = ["ISO8859-1", "ISO8859-2", "ISO8859-4", "ISO8859-5", "ISO8859-7", "ISO8859-9", "ISO8859-13",
          "ISO8859-15", "KOI8-R", "KOI8-U", "CP1251", "CP866", "PT154"]


def main(share, common):
    cldr = Cldr(common)
    files = {c: freebsd_map(share, c) for c in CATS}
    recs = {c: [] for c in CATS}
    rec_at = {c: {} for c in CATS}
    codesets = []
    defs = []
    for name, locale, cs in sorted(names(), key=lambda n: n[0].encode()):
        suffix = name.split(".", 1)[1] if "." in name else ("UTF-8" if name == "UTF-8" else "")
        code = suffix or "UTF-8" if locale is None else cs or "UTF-8"
        if code not in codesets:
            codesets.append(code)
        idx = {c: 0xFFFF for c in CATS}
        if locale is not None:
            latin = cs == "UTF-8@latin" or (locale.startswith("sr_") and cs == "ISO8859-2")
            data_cs = "UTF-8" if cs == "UTF-8@latin" else cs
            chain = cldr.chain(locale, latin)
            for cat in CATS:
                if cat in NOT_SUPPORTED.get(name, []):
                    continue
                data = freebsd_data(files[cat], locale, cs)
                if data is None:
                    if cat == "timedef":
                        v = cldr_time(cldr, chain)
                    elif cat == "numericdef":
                        v = cldr_numeric(cldr, chain)
                    elif cat == "monetdef":
                        v = cldr_monetary(cldr, chain, locale, data_cs)
                    else:
                        v = cldr_messages(cldr, chain, data_cs)
                    data = encode(v, data_cs, name)
                r = record(cat, data)
                if r not in rec_at[cat]:
                    rec_at[cat][r] = len(recs[cat])
                    recs[cat].append(r)
                idx[cat] = rec_at[cat][r]
        have = 0x2 if locale is None else 0x3f
        for cat in NOT_SUPPORTED.get(name, []):
            have &= ~(1 << BITS[cat])
        defs.append((name, have, codesets.index(code), idx, sid(suffix.encode()), sid(name.encode())))
    write(recs, defs, codesets)


def esc(b):
    s = []
    for ch in b:
        if ch == 0x22 or ch == 0x5C:
            s.append("\\" + chr(ch))
        elif 32 <= ch < 127 and chr(ch) != "?":
            s.append(chr(ch))
        else:
            s.append("\\%03o" % ch)
    return "".join(s)


def write(recs, defs, codesets):
    # Kinds of the character conversion: 0 bytes pass through, 1 UTF-8, 2 ASCII, 3 single byte table, 4 a code
    # set that is not implemented here (the names exist, the characters are treated as bytes).
    kinds = []
    sb_names = []
    for c in codesets:
        if c in ("UTF-8", "UTF-8@latin"):
            kinds.append((1, 0))
        elif c == "US-ASCII":
            kinds.append((2, 0))
        elif c in SINGLE:
            sb_names.append(c)
            kinds.append((3, len(sb_names) - 1))
        else:
            kinds.append((4, 0))

    o = []
    w = o.append
    w(NOTICE)
    w("static const char lpool[] =\n")
    for b, at in sorted(pool_at.items(), key=lambda x: x[1]):
        w('  "%s\\0"\n' % esc(b))
    w(";\n")
    w("static const unsigned short lstr[%d] = {" % len(strs))
    for i, a in enumerate(strs):
        w(("\n  " if i % 16 == 0 else " ") + "%d," % a)
    w("\n};\n")
    w("struct lnum { unsigned short dp, ts, grp; };\n")
    w("static const struct lnum lnum[%d] = {\n" % len(recs["numericdef"]))
    for r in recs["numericdef"]:
        w("  {%d, %d, %d},\n" % r)
    w("};\n")
    w("struct lmon { unsigned short ics, cs, mdp, mts, mgrp, ps, ns; signed char n[8]; };\n")
    w("static const struct lmon lmon[%d] = {\n" % len(recs["monetdef"]))
    for r in recs["monetdef"]:
        w("  {%d, %d, %d, %d, %d, %d, %d, {%s}},\n" % (r[:7] + (", ".join(str(x) for x in r[7]),)))
    w("};\n")
    w("static const unsigned short ltime[%d][45] = {\n" % len(recs["timedef"]))
    for r in recs["timedef"]:
        w("  {%s},\n" % ",".join(str(x) for x in r))
    w("};\n")
    w("static const unsigned short lmsg[%d][4] = {\n" % len(recs["msgdef"]))
    for r in recs["msgdef"]:
        w("  {%d, %d, %d, %d},\n" % r)
    w("};\n")
    w("struct ldef { unsigned short name, have, coll, mon, num, time, msg, codeset, suffix; };\n")
    w("static const struct ldef ldefs[%d] = {\n" % len(defs))
    for name, have, cs, idx, suf, nid in defs:
        w("  {%d, 0x%x, 0, %d, %d, %d, %d, %d, %d}, /* %s */\n"
          % (nid, have, idx["monetdef"], idx["numericdef"], idx["timedef"], idx["msgdef"], cs, suf, name))
    w("};\n")
    w("#define LNDEFS %d\n" % len(defs))
    w("static const unsigned char lkind[%d][2] = {" % len(kinds))
    for k in kinds:
        w("{%d, %d}," % k)
    w("};\n")
    w("static const unsigned short lsb[%d][128] = {\n" % len(sb_names))
    for c in sb_names:
        t = []
        for b in range(128, 256):
            try:
                t.append(ord(bytes([b]).decode(CODECS[c])))
            except UnicodeDecodeError:
                t.append(0xFFFF)
        w("  {%s}, /* %s */\n" % (",".join("0x%x" % x for x in t), c))
    w("};\n")
    sys.stdout.write("".join(o))


UNICODE_LICENSE = """UNICODE LICENSE V3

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


NOTICE = """/* Generated by tools/gen-locale-data.py from the locale sources of FreeBSD releng/13.5 (share/) and from
   CLDR 49. Do not edit.

FreeBSD:

Copyright (c) 1992-2021 The FreeBSD Project.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that
the following conditions are met:
1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
   following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
   following disclaimer in the documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY
WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

CLDR:

""" + UNICODE_LICENSE + """*/
"""

if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
