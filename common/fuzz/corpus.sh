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

"$python" -I - "$work/data" "$out" "$root/tests/scripts" "${targets[@]}" \
  <<'PYTHON'
import os
import sys

data, out = sys.argv[1], sys.argv[2]
sys.path.insert(0, sys.argv[3])
targets = sys.argv[4:]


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

# The cases of the tests of other readers that take the same input: XAR
# members in every encoding, odd tables and the metadata of signatures; pbz
# streams of the other compressions; AEA files with LZFSE; disks with an HFS
# volume.
for directory, target in (("xardata", "xar"), ("xarodd", "xar"),
                          ("xarmeta", "xar"), ("pbzkinds", "pbzx"),
                          ("aealzfse", "aea"), ("hfsdisk", "udif")):
    if target in targets:
        for name, fmt, raw in cases(directory, 400000):
            with open(os.path.join(out, target, directory + "-" + name),
                      "wb") as f:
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

if "streams" in targets:
    # The first byte selects the decoder (0 zlib, 1 bzip2, 2 xz, 3 .lzma) and
    # the size of the pieces. The streams come from Python's encoders and
    # from the xz and zlib cases of the tests.
    import bz2
    import lzma
    import zlib

    def stream(name, codec, raw, pieces_list=(0, 7)):
        for pieces in pieces_list:
            with open(os.path.join(out, "streams", "%s-%d" % (name, pieces)),
                      "wb") as f:
                f.write(bytes([codec | pieces << 2]) + raw)

    text = b"The quick brown fox jumps over the lazy dog. " * 60
    for level in (1, 9):
        stream("zlib-%d" % level, 0, zlib.compress(text, level))
        stream("bzip2-%d" % level, 1, bz2.compress(text, level))
        stream("xz-%d" % level, 2, lzma.compress(text, preset=level))
        stream("lzma-%d" % level, 3,
               lzma.compress(text, format=lzma.FORMAT_ALONE, preset=level))
    stream("bzip2-two", 1, bz2.compress(b"a" * 100) + bz2.compress(text))
    stream("bzip2-junk", 1, bz2.compress(text) + b"junk")
    stream("xz-padded", 2, lzma.compress(b"") + bytes(4) + lzma.compress(text))
    stream("xz-sha256", 2, lzma.compress(text, check=lzma.CHECK_SHA256))
    stream("zlib-empty", 0, zlib.compress(b""))
    for name, fmt, raw in cases("inflate", 3000):
        if fmt == "zlib":
            stream(name, 0, raw, (7,))
    for name, fmt, raw in cases("xz", 3000):
        stream(name, 2, raw, (7,))

if "hfsplus" in targets:
    # The small volumes (the HFSX one and the one without permissions).
    for name, fmt, raw in cases("hfsplus", 300000):
        with open(os.path.join(out, "hfsplus", name), "wb") as f:
            f.write(raw)
    # The volume of the tests is too large; a small one with a file of each
    # kind of HFS compression (decmpfs types 3, 4, 7, 8, 11, 12 and 9), the
    # files in the resource fork with two blocks.
    from fixtures import common, hfsplus
    b = hfsplus.Builder()
    for kind in hfsplus.ATTR_KINDS + hfsplus.RSRC_KINDS:
        if kind in hfsplus.RSRC_KINDS:
            content = common.text_bytes(kind, 70000)
        elif kind.endswith("-stored"):
            content = common.random_bytes(kind, 300)
        else:
            content = common.text_bytes(kind, 3000)
        b.add(kind, "file", content=content, compress=kind)
    b.add("link", "symlink", target="attr")
    with open(os.path.join(out, "hfsplus", "compressed"), "wb") as f:
        f.write(b.build())

if "cpio" in targets:
    # The first byte is the size of the pieces (odd: start at 0).
    for name, fmt, raw in (cases("cpio", 20000) +
                           [("links-" + n, f, r)
                            for n, f, r in cases("cpiolinks", 20000)]):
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

  # XAR archives signed by a made-up PKI; the xar target takes their
  # certificates as the anchors.
  if [ -d "$out/xar" ]; then
    "$python" -I "$root/fuzz/signed-xar.py" "$out/xar" "$work/signed-xar" ||
      echo "signed-xar.py failed: the xar corpus has no signed archives" 1>&2
  fi

  printf 'fuzz' > "$work/content"
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -certfile "$work/pki/chain.pem" -outform der -nodetach \
    > "$out/cms/openssl-attached.der" 2> /dev/null || true
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -outform der > "$out/cms/openssl-detached.der" 2> /dev/null || true
fi

# The crypto target (see fuzz-crypto.cpp): RSA and ECDSA signatures that
# verify, made with the openssl tool, and inputs of the ciphers and hashes,
# which need none.
if [ -d "$out/crypto" ]; then
  "$python" -I - "$work/crypto" "$out/crypto" <<'PYTHON'
import hashlib
import os
import subprocess
import sys

work, out = sys.argv[1], sys.argv[2]
os.makedirs(work, exist_ok=True)


def seed(name, data):
    with open(os.path.join(out, name), "wb") as f:
        f.write(data)


def openssl(*args):
    return subprocess.run(("openssl",) + args, check=True,
                          stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL).stdout


def integer(der):
    """The value of a DER INTEGER at the start of 'der', and the rest."""
    size = der[1]
    return der[2:2 + size].lstrip(b"\0"), der[2 + size:]


message = os.path.join(work, "message")
with open(message, "wb") as f:
    f.write(b"fuzz")

try:
    for algorithm, (selector, name) in enumerate(((0, "sha1"),
                                                  (1, "sha256"),
                                                  (2, "sha384"))):
        digest = hashlib.new(name, b"fuzz").digest()
        for bits in (1024, 2048):
            key = os.path.join(work, "rsa%d.key" % bits)
            if not os.path.exists(key):
                openssl("genpkey", "-algorithm", "RSA", "-pkeyopt",
                        "rsa_keygen_bits:%d" % bits, "-out", key)
            modulus = bytes.fromhex(openssl(
                "rsa", "-in", key, "-noout", "-modulus").decode()
                .strip().split("=")[1])
            signature = openssl("dgst", "-" + name, "-sign", key, message)
            seed("rsa%d-%s" % (bits, name),
                 bytes([0, selector]) + len(modulus).to_bytes(2, "big") +
                 modulus + b"\3\1\0\1" + digest + signature)
        key = os.path.join(work, "ec.key")
        if not os.path.exists(key):
            openssl("genpkey", "-algorithm", "EC", "-pkeyopt",
                    "ec_paramgen_curve:P-256", "-out", key)
        point = openssl("pkey", "-in", key, "-pubout", "-outform",
                        "DER")[-64:]
        der = openssl("dgst", "-" + name, "-sign", key, message)
        r, rest = integer(der[2:])
        s, _ = integer(rest)
        seed("ecdsa-" + name, bytes([1, selector]) + point + digest +
             r.rjust(32, b"\0") + s.rjust(32, b"\0"))
except (OSError, subprocess.CalledProcessError):
    print("openssl failed: no RSA and ECDSA seeds", file=sys.stderr)

# CBC: AES with each key size, 3DES, RC2 with a 5-byte key.
for name, selector, key, block in (("aes128", 0, 16, 16),
                                   ("aes256", 3, 32, 16),
                                   ("3des", 1, 24, 8),
                                   ("rc2", 2, 5, 8)):
    seed("cbc-" + name, bytes([2, selector, key]) + bytes(range(key)) +
         bytes(block) + hashlib.sha256(name.encode()).digest() * 3)
seed("hash-empty", bytes([3, 0]))
seed("hash-blocks", bytes([3, 63]) + bytes(range(256)) * 3)
PYTHON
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
