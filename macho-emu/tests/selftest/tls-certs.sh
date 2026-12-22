#!/usr/bin/env bash
# tls-certs.sh <empty directory>: the certificates of the optlib-curl TLS selftest. ca.pem signs good (127.0.0.1),
# wrong-host (another name) and expired (127.0.0.1, ended in 2001); unknown (127.0.0.1) has a CA of its own. certs/ is
# a CA directory with ca.pem.
set -e
cd "$1"
new_ca() {
  openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj "/CN=$1" -keyout "$1.key" -out "$1.pem" \
    -addext basicConstraints=critical,CA:TRUE -addext keyUsage=critical,keyCertSign,cRLSign
}
printf '%s\n' '[ca]' 'default_ca = d' '[d]' 'database = index' 'new_certs_dir = .' 'default_md = sha256' \
  'policy = p' 'unique_subject = no' 'rand_serial = yes' '[p]' 'commonName = supplied' >ca.cnf
: >index
# sign <name> <CA> <subjectAltName> <start date> <end date>
sign() {
  openssl req -newkey rsa:2048 -nodes -subj "/CN=$1" -keyout "$1.key" -out "$1.csr"
  printf '%s\n' "subjectAltName=$3" extendedKeyUsage=serverAuth basicConstraints=CA:FALSE >"$1.ext"
  openssl ca -batch -notext -config ca.cnf -cert "$2.pem" -keyfile "$2.key" -extfile "$1.ext" -startdate "$4" \
    -enddate "$5" -in "$1.csr" -out "$1.pem"
}
new_ca ca
new_ca other-ca
now=$(date -u +%y%m%d%H%M%SZ)
sign good ca IP:127.0.0.1 "$now" 491231235959Z
sign wrong-host ca DNS:other.example.invalid "$now" 491231235959Z
sign expired ca IP:127.0.0.1 000101000000Z 010101000000Z
sign unknown other-ca IP:127.0.0.1 "$now" 491231235959Z
mkdir certs
cp ca.pem certs
openssl rehash certs
