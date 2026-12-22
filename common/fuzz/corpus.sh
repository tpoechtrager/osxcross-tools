#!/usr/bin/env bash
#
# corpus.sh <obj> <common> <target>...: writes the start corpus of the fuzz
# targets to <obj>/corpus/<target>/. The files come from the test fixtures
# (tests/scripts/gen-fixtures.py) and the test PKI (tests/scripts/mkpki.sh,
# needs the openssl tool; without it the crypto targets get only the small
# files below). The DER, CMS and requirement blobs of signed Mach-O files are
# written by "make corpus" in codesign/fuzz, into obj/corpus/for-common/; the
# project files, property lists, schemes and workspaces of xcodebuild by "make
# corpus" in xcodebuild/fuzz.
# Called by "make corpus".

set -eu

obj=$1
root=$2
shift 2
targets=("$@")
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus

rm -rf "$work" "$out"
mkdir -p "$work" "$out"

for target in "${targets[@]}"; do
  mkdir -p "$out/$target"
done

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

"$python" -I - "$work/data" "$out" "${targets[@]}" <<'PYTHON'
import os
import struct
import sys

data, out = sys.argv[1], sys.argv[2]
targets = sys.argv[3:]


def cases(directory, limit):
    """(name, format, input) of the cases, the small ones first."""
    base = os.path.join(data, directory)
    result = []
    for line in open(os.path.join(base, "manifest.txt")):
        name, fmt, _ = line.rstrip("\n").split("\t")
        raw = open(os.path.join(base, name + ".in"), "rb").read()
        if len(raw) <= limit:
            result.append((name, fmt, raw))
    return result


for target in ("xz", "adc", "lzvn"):
    if target in targets:
        for name, fmt, raw in cases(target, 20000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

for target in ("xar", "pbzx", "udif"):
    if target in targets:
        for name, fmt, raw in cases(target, 400000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

if "gzip" in targets:
    # The first byte is the size of the pieces.
    for name, fmt, raw in cases("inflate", 3000):
        if fmt == "gzip":
            with open(os.path.join(out, "gzip", name), "wb") as f:
                f.write(b"\x20" + raw)
    # Recipes for valid streams (see fuzz-gzip.cpp): 0, level, blocks,
    # flags, data. Small blocks give many members, odd flags a tail of
    # junk.
    text = b"The quick brown fox jumps over the lazy dog. " * 40
    for level in (1, 6, 12):
        for blocks, flags in ((255, 0), (0, 0), (1, 1), (0, 6)):
            name = "recipe-l%d-b%d-f%d" % (level, blocks, flags)
            with open(os.path.join(out, "gzip", name), "wb") as f:
                f.write(b"\x20\x00" + bytes([level, blocks, flags]) + text)

if "hfsplus" in targets:
    # The small volumes (the HFSX one and the one without permissions).
    for name, fmt, raw in cases("hfsplus", 300000):
        with open(os.path.join(out, "hfsplus", name), "wb") as f:
            f.write(raw)

if "cpio" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in cases("cpio", 20000):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "cpio", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

for target in ("aea", "xml"):
    if target in targets:
        for name, fmt, raw in cases(target,
                                    400000 if target == "aea" else 100000):
            with open(os.path.join(out, target, name), "wb") as f:
                f.write(raw)

if "plist" in targets:
    # The property lists of the tests that the sizes allow.
    cases_dir = os.path.join(data, "plist", "cases")
    for name in sorted(os.listdir(cases_dir)):
        if not name.endswith(".plist"):
            continue
        raw = open(os.path.join(cases_dir, name), "rb").read()
        if len(raw) <= 20000:
            with open(os.path.join(out, "plist", name), "wb") as f:
                f.write(raw)

if "macho" in targets:
    # The synthetic Mach-O files of the tests (no signatures: see the
    # note at the start of the file).
    macho_dir = os.path.join(data, "macho")
    for name in sorted(os.listdir(macho_dir)):
        path = os.path.join(macho_dir, name)
        if name != "manifest.txt" and os.path.isfile(path):
            with open(os.path.join(out, "macho", name), "wb") as f:
                f.write(open(path, "rb").read())

if "aar" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in cases("aar", 20000):
        for first in (1, 0x81, 0x10):
            with open(os.path.join(out, "aar", "%s-%d" % (name, first)),
                      "wb") as f:
                f.write(bytes([first]) + raw)

if "partitions" in targets:
    # The tables are in the first sectors of a disk of 4 MiB.
    for name, fmt, raw in cases("partitions", 1 << 30):
        with open(os.path.join(out, "partitions", name), "wb") as f:
            f.write(raw[:70000])


def crc16(header):
    crc = 0
    for byte in header[:124]:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xffff
    return crc


def macbinary(data, resource=b"", version=130, name=b"Xcode.dmg"):
    """A MacBinary II or III file: the header, then each fork padded to a
    multiple of 128 bytes."""
    header = bytearray(128)
    header[1] = len(name)
    header[2:2 + len(name)] = name
    header[65:69] = b"devi"
    header[69:73] = b"ddsk"
    header[83:87] = struct.pack(">I", len(data))
    header[87:91] = struct.pack(">I", len(resource))
    header[91:99] = struct.pack(">II", 3000000000, 3000000001)
    header[102:106] = b"mBIN" if version == 130 else b"\0\0\0\0"
    header[122] = version
    header[123] = 129
    header[124:126] = struct.pack(">H", crc16(header))
    pad = lambda part: part + bytes(-len(part) % 128)
    return bytes(header) + pad(data) + pad(resource)


# The files that the target "known" starts from: a disk image, a XAR archive
# and text, as they are and in a MacBinary file, each with the modes that
# select the hash, the decoys and the verdict.
pieces = {}
for case_dir in ("udif", "xar"):
    for name, fmt, raw in cases(case_dir, 3000):
        pieces[case_dir + "-" + name] = raw
        break
pieces["text"] = b"Xcode 4.3.3 for Lion\n" * 3
pieces["empty"] = b""

for name, raw in sorted(pieces.items()):
    wrapped = {
        "plain": raw,
        "macbinary": macbinary(raw),
        "macbinary-ii": macbinary(raw, b"resource fork", 129),
        "macbinary-cut": macbinary(raw)[:128 + len(raw)],
    }
    for kind, content in wrapped.items():
        if "macbinary" in targets and kind != "plain":
            with open(os.path.join(out, "macbinary", name + "-" + kind),
                      "wb") as f:
                f.write(content)
        if "known" in targets:
            for mode in (0, 1, 3, 8, 15, 16 + 6):
                with open(os.path.join(out, "known",
                                       "%s-%s-%d" % (name, kind, mode)),
                          "wb") as f:
                    f.write(bytes([mode]) + content)

if "macbinary" in targets:
    # A header without a data fork, with the checksum wrong, and a fork
    # that is longer than the file.
    good = macbinary(b"data")
    broken = bytearray(good)
    broken[124] ^= 1
    long_fork = bytearray(good)
    long_fork[83:87] = struct.pack(">I", 1 << 20)
    long_fork[124:126] = struct.pack(">H", crc16(long_fork))
    for name, content in (("empty-fork", macbinary(b"")),
                          ("bad-crc", bytes(broken)),
                          ("long-fork", bytes(long_fork))):
        with open(os.path.join(out, "macbinary", name), "wb") as f:
            f.write(content)

# CodeResources lists (resources.cpp, through the target "plist").
if "plist" in targets:
    sha1 = "AAECAwQFBgcICQoLDA0ODxAREhM="
    sha256 = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8="
    head = ('<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0">'
            "<dict>")
    rules = ("<key>rules2</key><dict><key>^Resources/</key><true/>"
             "<key>^.*</key><dict><key>weight</key><real>10</real></dict>"
             "</dict>")
    cases_text = {
        "resources-files2": "<key>files2</key><dict>"
        "<key>SDKs/a</key><data>%s</data>"
        "<key>SDKs/b</key><dict><key>hash2</key><data>%s</data>"
        "<key>hash</key><data>%s</data><key>optional</key><true/></dict>"
        "<key>SDKs/c</key><dict><key>symlink</key><string>../A&amp;B"
        "</string></dict>"
        "<key>Frameworks/F.framework</key><dict><key>cdhash</key>"
        "<data>%s</data><key>requirement</key><string>anchor apple"
        "</string></dict></dict>" % (sha1, sha256, sha1, sha1),
        "resources-legacy": "<key>files</key><dict><key>a</key>"
        "<data>%s</data></dict><key>files2</key><dict><key>a</key>"
        "<dict><key>hash2</key><data>%s</data></dict></dict>" % (sha1,
                                                                 sha256),
        "resources-duplicate": "<key>files2</key><dict><key>a</key>"
        "<data>%s</data><key>a</key><data>%s</data></dict>" % (sha1, sha1),
        "resources-bad-path": "<key>files2</key><dict><key>a/../b</key>"
        "<data>%s</data></dict>" % sha1,
        "resources-ambiguous": "<key>files2</key><dict><key>a</key><dict>"
        "<key>hash2</key><data>%s</data><key>symlink</key><string>x"
        "</string></dict></dict>" % sha256,
        "resources-empty": "<key>files2</key><dict/>",
        "resources-short-digest": "<key>files2</key><dict><key>a</key>"
        "<data>AAEC</data></dict>",
    }
    for name, body in cases_text.items():
        with open(os.path.join(out, "plist", name + ".plist"), "w") as f:
            f.write(head + body + rules + "</dict></plist>\n")
PYTHON

if "$root/tests/scripts/mkpki.sh" "$work/pki" > /dev/null 2>&1; then
  for pem in "$work"/pki/*.pem; do
    cp "$pem" "$out/x509/$(basename "$pem")"
  done

  for key in "$work"/pki/*.key; do
    cp "$key" "$out/x509/$(basename "$key").pem"
    openssl pkey -in "$key" -outform der \
      > "$out/x509/$(basename "$key").der" 2> /dev/null || true
  done

  for crt in "$work"/pki/development.pem "$work"/pki/developer-id.pem \
             "$work"/pki/development-ec.pem; do
    [ -f "$crt" ] || continue
    openssl x509 -in "$crt" -outform der \
      > "$out/x509/$(basename "$crt" .pem).der"
    cp "$out/x509/$(basename "$crt" .pem).der" "$out/der/"
  done

  for p12 in "$work"/pki/*.p12; do
    cp "$p12" "$out/pkcs12/$(basename "$p12")"
    cp "$p12" "$out/x509/$(basename "$p12")"
  done

  # PKCS#12 files with other schemes and an empty password.
  for kind in development developer-id; do
    [ -f "$work/pki/$kind-identity.pem" ] || continue
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass: \
      -out "$out/pkcs12/$kind-empty.p12" > /dev/null 2>&1 || true
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass:fuzz -legacy \
      -out "$out/pkcs12/$kind-legacy.p12" > /dev/null 2>&1 || true
    openssl pkcs12 -export -in "$work/pki/$kind.pem" \
      -inkey "$work/pki/$kind.key" -passout pass: -nomac -keypbe AES-256-CBC \
      -out "$out/pkcs12/$kind-nomac.p12" > /dev/null 2>&1 || true
  done

  # The Xcode.app signatures of the disk images of Xcode 4.3 to 7.3.1.
  "$python" -I "$root/fuzz/xcode-seeds.py" "$work/pki" "$out/xcode" \
    "$(command -v openssl)" > /dev/null 2>&1 || true

  printf 'fuzz' > "$work/content"
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -certfile "$work/pki/chain.pem" -outform der -nodetach \
    > "$out/cms/openssl-attached.der" 2> /dev/null || true
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -outform der > "$out/cms/openssl-detached.der" 2> /dev/null || true
fi

# Signed AEA files of profile 0 with a chain of their own (the target "aea"
# takes the trust anchor from the file).
if openssl=$(command -v openssl) && mkdir -p "$work/aea"; then
  (cd "$work/aea" && "$python" -I "$root/tests/scripts/signed-aea.py" \
     "$openssl" > /dev/null 2>&1) || true
  for aea in "$work"/aea/*.aea; do
    [ -f "$aea" ] && cp "$aea" "$out/aea/signed-$(basename "$aea")"
  done
fi

# Installer packages, unsigned and signed with the test PKI (pkg-seeds.sh), for
# the targets that read them.
if [[ " ${targets[*]} " == *" pkg "* || " ${targets[*]} " == *" xar "* ]]; then
  "$root/fuzz/pkg-seeds.sh" "$work/pkgs" "$work/pkgs-src" > /dev/null 2>&1 ||
    true
  for pkg in "$work"/pkgs/*.pkg; do
    [ -f "$pkg" ] || continue
    for target in pkg xar; do
      [ -d "$out/$target" ] && cp "$pkg" "$out/$target/"
    done
  done
fi

# Small files for the targets that need no tool: a time-stamp response (a
# status without a token), URLs, requirements and patterns of the rules of
# CodeResources, each with a text to search.
printf '\x30\x05\x30\x03\x02\x01\x02' > "$out/cms/tsresp-rejected"
printf '%s\n' 'http://timestamp.example.com/ts' 'http://[::1]:8080/a?b#c' \
  'HTTP://host:80' > "$out/http/urls"
printf '%s' 'designated => identifier "a" and anchor apple generic and certificate leaf[subject.OU] = "TEAM123456"' \
  > "$out/requirements/designated.txt"
printf '%s' 'identifier "com.example" and info[CFBundleVersion] >= "2" or entitlement["a"] exists and !(anchor apple)' \
  > "$out/requirements/expression.txt"
printf '%s\n' 'host => anchor apple' 'library => cdhash H"0000000000000000000000000000000000000000"' \
  > "$out/requirements/set.txt"
printf '%s\n' '// !$*UTF8*$!' '{ a = b; c = (d, "e f"); g = { h = 1; }; }' \
  > "$out/openstep/project"
printf '%s\n' '{ "a b" = <00ff>; c = ( 1, 2, ); /* x */ d = "\\U00e9\\n"; }' \
  > "$out/openstep/escapes"
printf '%s\n' '(a, b = c)' > "$out/openstep/invalid"
printf '%s\n' '^(Frameworks|PlugIns)/.+\.(png|jpg)$' 'PlugIns/a/b.png' \
  > "$out/regex/default"
printf '%s\n' '^[0-9a-f]{40}$' '0123456789abcdef0123456789abcdef01234567' \
  > "$out/regex/interval"
printf '%s\n' '^(a*)*(a|aa)+[[:alpha:][.hyphen.]]x{0,2}$' 'aaaaaaaaaaaaaaaaaaaaaaaaa' \
  > "$out/regex/nested"
printf '%s\n' '(^$|[[:<:]]b)?\{[^]a-c]' 'a b{x' > "$out/regex/assertions"

for target in "${targets[@]}"; do
  echo "  $target: $(ls "$out/$target" | wc -l) files"
done
