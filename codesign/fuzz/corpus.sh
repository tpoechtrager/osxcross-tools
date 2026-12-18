#!/usr/bin/env bash
#
# corpus.sh <obj> <codesign-root> <target>...: writes the start corpus of
# the fuzz targets to <obj>/corpus/<target>/. The files come from the test
# fixtures (tests/scripts/gen-fixtures.py), the test PKI (tests/scripts/
# mkpki.sh, needs the openssl tool) and the signatures that the test build
# of codesign writes for them. Called by "make corpus".

set -eu

obj=$1
root=$2
shift 2
targets=("$@")
python=${PYTHON:-python3}
work=$obj/corpus-src
out=$obj/corpus
codesign=$root/tests/obj/codesign

rm -rf "$work" "$out"
mkdir -p "$work" "$out"

for target in "${targets[@]}"; do
  mkdir -p "$out/$target"
done

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

if [ ! -x "$codesign" ]; then
  make -C "$root/tests" obj/codesign > /dev/null
fi

havePKI=
if "$root/../common/tests/scripts/mkpki.sh" "$work/pki" > /dev/null 2>&1; then
  havePKI=1
fi

# add <target> <file>: copies the file under a name that is unique in the
# corpus.
add() {
  cp "$2" "$out/$1/$(basename "$(dirname "$2")")-$(basename "$2")"
}

for f in "$work"/data/macho/* "$work"/data/dmg/*; do
  [ -f "$f" ] && [ "$(basename "$f")" != manifest.txt ] || continue
  case $f in
    *.dmg) add dmg "$f" ;;
    *) add macho "$f" ;;
  esac
done

# Signed copies: ad hoc, with entitlements and requirements, and with the
# certificates of the test PKI. The signature blobs go to the targets that
# read them.
cat > "$work/ent.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>com.apple.security.app-sandbox</key><true/>
<key>com.apple.security.application-groups</key>
<array><string>group.example</string></array>
<key>get-task-allow</key><true/>
<key>n</key><integer>42</integer>
</dict></plist>
PLIST
cp "$work/ent.plist" "$out/entitlements/ent.plist"
printf '%s' 'designated => identifier "a" and anchor apple generic and certificate leaf[subject.OU] = "TEAM123456"' \
  > "$out/requirements/designated.txt"
printf '%s' 'identifier "com.example" and info[CFBundleVersion] >= "2" or entitlement["a"] exists and !(anchor apple)' \
  > "$out/requirements/expression.txt"
printf '%s\n' 'host => anchor apple' 'library => cdhash H"0000000000000000000000000000000000000000"' \
  > "$out/requirements/set.txt"

# signature <file>: the SuperBlob of the code signature of a Mach-O file.
signature() {
  "$python" -I - "$1" "$2" <<'PY'
import struct, sys
data = open(sys.argv[1], 'rb').read()
if data[:4] == b'\xca\xfe\xba\xbe':
    off = struct.unpack('>I', data[16:20])[0]
    data = data[off:]
ncmds = struct.unpack('<I', data[16:20])[0]
pos = 32
for _ in range(ncmds):
    cmd, size = struct.unpack('<II', data[pos:pos + 8])
    if cmd == 0x1d:
        dataoff, datasize = struct.unpack('<II', data[pos + 8:pos + 16])
        sig = data[dataoff:dataoff + datasize]
        blobsize = struct.unpack('>I', sig[4:8])[0]
        open(sys.argv[2], 'wb').write(sig[:blobsize])
        sys.exit(0)
    pos += size
sys.exit(1)
PY
}

# split <signature> <name>: the CodeDirectory, the requirements, the DER
# entitlements and the CMS signature of a SuperBlob.
split() {
  "$python" -I - "$1" "$out" "$2" <<'PY'
import struct, sys
sig = open(sys.argv[1], 'rb').read()
out, name = sys.argv[2], sys.argv[3]
count = struct.unpack('>I', sig[8:12])[0]
dirs = {0: 'codedirectory', 2: 'requirements', 7: 'entitlements',
        0x10000: 'cms'}
for i in range(count):
    slot, off = struct.unpack('>II', sig[12 + 8 * i:20 + 8 * i])
    size = struct.unpack('>I', sig[off + 4:off + 8])[0]
    blob = sig[off:off + size]
    if slot == 0x10000:
        # the CMS blob wrapper without its header
        blob = blob[8:]
        targets = ['cms', 'der']
    elif slot == 7:
        blob = blob[8:]
        targets = ['entitlements', 'der']
    elif slot == 2:
        targets = ['requirements']
    elif slot == 0:
        targets = ['codedirectory']
    else:
        continue
    for t in targets:
        try:
            open('%s/%s/%s-%d' % (out, t, name, slot), 'wb').write(blob)
        except IOError:
            pass
PY
}

n=0
for f in arm64-exe x86_64-exe universal3 arm64-infoplist; do
  src=$work/data/macho/$f
  [ -f "$src" ] || continue
  n=$((n + 1))
  cp "$src" "$work/s$n"
  "$codesign" -s - -f --entitlements "$work/ent.plist" \
    -r="designated => anchor apple generic" "$work/s$n" > /dev/null 2>&1 || true
  signature "$work/s$n" "$work/s$n.sig" 2> /dev/null || continue
  cp "$work/s$n" "$out/macho/signed$n"
  cp "$work/s$n.sig" "$out/superblob/adhoc$n"
  split "$work/s$n.sig" "adhoc$n"
done

for dmg in "$work"/data/dmg/small.dmg; do
  [ -f "$dmg" ] || continue
  cp "$dmg" "$work/signed.dmg"
  "$codesign" -s - -f "$work/signed.dmg" > /dev/null 2>&1 &&
    cp "$work/signed.dmg" "$out/dmg/signed.dmg"
done

if [ -n "$havePKI" ]; then
  for pem in "$work"/pki/*.pem; do
    base=$(basename "$pem" .pem)
    cp "$pem" "$out/x509/$base.pem"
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
  printf 'fuzz' > "$work/content"
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -certfile "$work/pki/chain.pem" -outform der -nodetach \
    > "$out/cms/openssl-attached.der" 2> /dev/null || true
  openssl cms -sign -binary -in "$work/content" \
    -signer "$work/pki/development.pem" -inkey "$work/pki/development.key" \
    -outform der > "$out/cms/openssl-detached.der" 2> /dev/null || true
  # Signed with a certificate.
  for kind in development developer-id; do
    [ -f "$work/pki/$kind-identity.pem" ] || continue
    cp "$work/data/macho/arm64-exe" "$work/c-$kind"
    "$codesign" -s "$work/pki/$kind-identity.pem" -f \
      --entitlements "$work/ent.plist" "$work/c-$kind" > /dev/null 2>&1 ||
      continue
    cp "$work/c-$kind" "$out/macho/signed-$kind"
    signature "$work/c-$kind" "$work/c-$kind.sig" 2> /dev/null || continue
    cp "$work/c-$kind.sig" "$out/superblob/$kind"
    split "$work/c-$kind.sig" "$kind"
  done
fi

# Timestamp responses (a status without a token) and URLs.
printf '\x30\x05\x30\x03\x02\x01\x02' > "$out/cms/tsresp-rejected"
printf '%s\n' 'http://timestamp.example.com/ts' 'http://[::1]:8080/a?b#c' \
  'HTTP://host:80' > "$out/http/urls"

# CodeResources of a bundle.
cat > "$out/resources/CodeResources" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>files</key><dict/>
<key>files2</key><dict>
<key>Resources/a.txt</key><dict><key>hash2</key><data>AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=</data></dict>
<key>Frameworks/F.framework</key><dict><key>cdhash</key><data>AAAAAAAAAAAAAAAAAAAAAAAAAAA=</data><key>requirement</key><string>anchor apple</string></dict>
<key>Resources/l</key><dict><key>symlink</key><string>a.txt</string></dict>
</dict>
<key>rules</key><dict><key>^Resources/</key><true/></dict>
<key>rules2</key><dict>
<key>^.*</key><true/>
<key>^Resources/</key><dict><key>weight</key><real>20</real></dict>
<key>^Resources/.*\.lproj/</key><dict><key>optional</key><true/><key>weight</key><real>1000</real></dict>
<key>^(Frameworks|PlugIns)/</key><dict><key>nested</key><true/><key>weight</key><real>10</real></dict>
<key>^Info\.plist$</key><dict><key>omit</key><true/><key>weight</key><real>20</real></dict>
</dict>
</dict></plist>
PLIST

# Patterns of the CodeResources rules, each with a text to search.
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
