#!/usr/bin/env bash
#
# corpus.sh <obj> <codesign-root> <target>...: writes the start corpus of
# the fuzz targets to <obj>/corpus/<target>/. The files come from the test
# fixtures (tests/scripts/gen-fixtures.py), the test PKI (common/tests/
# scripts/mkpki.sh, needs the openssl tool) and the signatures that the test
# build of codesign writes for them. The signed files and the pieces of the
# signatures that the targets of common/fuzz read (DER, CMS, requirements,
# blob, signature, macho) go to <obj>/corpus/for-common/<target>/; copy them
# into the corpus of the same target of common/fuzz. Called by "make
# corpus".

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

for target in der cms requirements blob signature macho; do
  mkdir -p "$out/for-common/$target"
done

"$python" -I "$root/tests/scripts/gen-fixtures.py" --out "$work/data" \
  > /dev/null

if [ ! -x "$codesign" ]; then
  # The rule in tests/Makefile names the program by its absolute path.
  make -C "$root/tests" "$codesign" > /dev/null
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
    *) add machosigning "$f" ;;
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
        targets = ['for-common/cms', 'for-common/der']
    elif slot == 7:
        blob = blob[8:]
        targets = ['entitlements', 'for-common/der', 'for-common/signature']
    elif slot == 2:
        targets = ['for-common/requirements']
    elif slot == 0:
        targets = ['codedirectory', 'for-common/signature']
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
  cp "$work/s$n" "$out/machosigning/signed$n"
  cp "$work/s$n" "$out/for-common/macho/signed$n"
  cp "$work/s$n.sig" "$out/superblob/adhoc$n"
  cp "$work/s$n.sig" "$out/for-common/blob/adhoc$n"
  cp "$work/s$n.sig" "$out/for-common/signature/adhoc$n"
  split "$work/s$n.sig" "adhoc$n"
done

for name in small encrypted; do
  [ -f "$work/data/dmg/$name.dmg" ] || continue
  cp "$work/data/dmg/$name.dmg" "$work/signed.dmg"
  "$codesign" -s - -f "$work/signed.dmg" > /dev/null 2>&1 &&
    cp "$work/signed.dmg" "$out/dmg/signed-$name.dmg"
done

if [ -n "$havePKI" ]; then
  # Signed with a certificate.
  for kind in development developer-id; do
    [ -f "$work/pki/$kind-identity.pem" ] || continue
    cp "$work/data/macho/arm64-exe" "$work/c-$kind"
    "$codesign" -s "$work/pki/$kind-identity.pem" -f \
      --entitlements "$work/ent.plist" "$work/c-$kind" > /dev/null 2>&1 ||
      continue
    cp "$work/c-$kind" "$out/machosigning/signed-$kind"
    cp "$work/c-$kind" "$out/for-common/macho/signed-$kind"
    signature "$work/c-$kind" "$work/c-$kind.sig" 2> /dev/null || continue
    cp "$work/c-$kind.sig" "$out/superblob/$kind"
    cp "$work/c-$kind.sig" "$out/for-common/blob/$kind"
    cp "$work/c-$kind.sig" "$out/for-common/signature/$kind"
    split "$work/c-$kind.sig" "$kind"
  done
fi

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

for target in "${targets[@]}"; do
  echo "  $target: $(ls "$out/$target" | wc -l) files"
done
