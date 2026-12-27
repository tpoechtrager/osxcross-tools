#!/usr/bin/env bash
#
# mkpki.sh <dir>: writes a test PKI shaped like Apple's developer
# certificates with the openssl tool, for the tests and for
# macos-check.sh. Nothing in it comes from Apple: the names say "Test",
# and the root is a CA of its own, so Apple's tools never trust it.
#
# The certificates follow the layout of Apple's: a root, an intermediate
# with the marker of Apple's Worldwide Developer Relations CA
# (1.2.840.113635.100.6.2.1) and one with the marker of the Developer ID
# CA (1.2.840.113635.100.6.2.6); leaves with UID, CN "<kind>: <name>
# (<ID>)", the team ID as OU, the organization, C, the extended key usage
# codeSigning, Apple's certificate policy and the markers of their kind:
#
#   development           "Apple Development", markers .6.1.2 and .6.1.12
#   development-ec        the same with a P-256 key
#   distribution          "Apple Distribution", markers .6.1.4 and .6.1.7
#   iphone-distribution   "iPhone Distribution", marker .6.1.4
#   developer-id          "Developer ID Application", marker .6.1.13
#   developer-id-installer  "Developer ID Installer", marker .6.1.14
#   mac-installer         "3rd Party Mac Developer Installer", marker .6.1.10
#   odd-installer         the usage of a Developer ID installer under another
#                         name
#   profile-signing       the signer of provisioning profiles
#   ios-profile-signing, mac-profile-signing
#                         signers in the two forms that Apple's trust
#                         policies accept for provisioning profiles: the
#                         names of the iOS signer and of its CA, and the
#                         marker of the macOS signer below the WWDR CA
#   overlap-profile-signing
#                         the macOS form with the name of the iOS signer
#
# For each leaf <kind>: <kind>.key, <kind>.pem, <kind>-identity.pem (the
# key and the chain), <kind>-chain.pem (the issuers) and <kind>.p12 with
# the password "test" in the scheme of macOS (RC2 and triple DES), for
# "security import" on macOS 26, which rejects the files of openssl
# without a password and those in the default scheme of OpenSSL 3.
# chain.pem has the intermediates and the root.

set -eu

dir=${1:?usage: mkpki.sh <dir>}
# The files with private keys are for this user only.
umask 077
mkdir -p "$dir"
cd "$dir"

team=TEAM123456
apple=1.2.840.113635.100

cat > ext.cnf <<EXT
[ca]
basicConstraints=critical,CA:TRUE,pathlen:0
keyUsage=critical,keyCertSign,cRLSign
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
[wwdr]
basicConstraints=critical,CA:TRUE,pathlen:0
keyUsage=critical,keyCertSign,cRLSign
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
$apple.6.2.1=ASN1:NULL
[devidca]
basicConstraints=critical,CA:TRUE,pathlen:0
keyUsage=critical,keyCertSign,cRLSign
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
$apple.6.2.6=ASN1:NULL
[leaf]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
[development]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.2=critical,ASN1:NULL
$apple.6.1.12=critical,ASN1:NULL
[distribution]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.4=critical,ASN1:NULL
$apple.6.1.7=critical,ASN1:NULL
[iphone]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.4=critical,ASN1:NULL
[mac-profile]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
$apple.4.11=critical,ASN1:NULL
[devid-installer]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,$apple.4.13
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.14=critical,ASN1:NULL
[mac-installer]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,$apple.4.9
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.10=critical,ASN1:NULL
[devid]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid
certificatePolicies=$apple.5.1
$apple.6.1.13=critical,ASN1:NULL
EXT

# LibreSSL, the openssl of macOS, has no -legacy: its default is that scheme.
legacy=-legacy
openssl pkcs12 -help 2>&1 | grep -q -- -legacy || legacy=

serial=1

key() {
  if [ "$2" = ec ]; then
    openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 \
      -pkeyopt ec_param_enc:named_curve \
      -out "$1.key"
  else
    openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 \
      -out "$1.key"
  fi
}

# issue <name> <subject> <extensions> <issuer> [rsa|ec]
issue() {
  key "$1" "${5:-rsa}"
  openssl req -new -key "$1.key" -subj "$2" -out "$1.csr"
  serial=$((serial + 1))
  openssl x509 -req -in "$1.csr" -CA "$4.pem" -CAkey "$4.key" \
    -set_serial "$serial" -days 3650 -extfile ext.cnf -extensions "$3" \
    -out "$1.pem" 2> /dev/null
  rm -f "$1.csr"
}

key root rsa
openssl req -x509 -new -key root.key -days 7300 -out root.pem \
  -subj "/C=US/O=Test CA/OU=Test Certification Authority/CN=Test Root CA" \
  -addext basicConstraints=critical,CA:TRUE \
  -addext keyUsage=critical,keyCertSign,cRLSign
issue wwdr "/CN=Test Worldwide Developer Relations CA/OU=G3/O=Test CA/C=US" \
  wwdr root
issue devidca "/CN=Test Developer ID CA/OU=G2/O=Test CA/C=US" devidca root

org="/OU=$team/O=Test Org/C=US"
issue development \
  "/UID=PERSON1234/CN=Apple Development: Test Person (PERSON1234)$org" \
  development wwdr
issue development-ec \
  "/UID=PERSON5678/CN=Apple Development: EC Person (PERSON5678)$org" \
  development wwdr ec
issue distribution \
  "/UID=$team/CN=Apple Distribution: Test Org ($team)$org" distribution wwdr
issue iphone-distribution \
  "/UID=$team/CN=iPhone Distribution: Test Org ($team)$org" iphone wwdr
issue developer-id \
  "/UID=$team/CN=Developer ID Application: Test Org ($team)$org" devid \
  devidca
issue developer-id-installer \
  "/UID=$team/CN=Developer ID Installer: Test Org ($team)$org" \
  devid-installer devidca
issue odd-installer "/UID=$team/CN=Test Org Installer$org" devid-installer \
  devidca
issue mac-installer \
  "/UID=$team/CN=3rd Party Mac Developer Installer: Test Org ($team)$org" \
  mac-installer wwdr
issue profile-signing \
  "/CN=Test iPhone OS Provisioning Profile Signing/O=Test CA/C=US" leaf root

issue iphone-ca \
  "/CN=Apple iPhone Certification Authority/O=Test CA/C=US" ca root
issue ios-profile-signing \
  "/CN=Apple iPhone OS Provisioning Profile Signing/O=Test CA/C=US" leaf \
  iphone-ca
issue mac-profile-signing \
  "/CN=Test Mac Provisioning Profile Signing/O=Test CA/C=US" mac-profile wwdr
issue overlap-profile-signing \
  "/CN=Apple iPhone OS Provisioning Profile Signing/O=Test CA/C=US" \
  mac-profile wwdr

cat wwdr.pem devidca.pem root.pem > chain.pem

for kind in development development-ec distribution iphone-distribution \
            developer-id developer-id-installer mac-installer profile-signing \
            odd-installer \
            ios-profile-signing mac-profile-signing overlap-profile-signing; do
  case $kind in
    developer-id|developer-id-installer|odd-installer) intermediate=devidca.pem ;;
    profile-signing) intermediate= ;;
    ios-profile-signing) intermediate=iphone-ca.pem ;;
    *) intermediate=wwdr.pem ;;
  esac
  # shellcheck disable=SC2086
  cat "$kind.key" "$kind.pem" $intermediate root.pem > "$kind-identity.pem"
  # shellcheck disable=SC2086
  cat $intermediate root.pem > "$kind-chain.pem"
  # shellcheck disable=SC2086
  openssl pkcs12 -export $legacy -inkey "$kind.key" -in "$kind.pem" \
    -certfile "$kind-chain.pem" -out "$kind.p12" -passout pass:test
done
