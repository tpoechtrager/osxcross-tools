#!/usr/bin/env python3
"""security-chains.py <empty directory>: the certificate chains of the selftest security-trust, valid from the time of
the run. Writes the DER files, <anchor>.pem for each trust anchor, the files of the test servers (root.pem and
server-*.pem with leaf.key), and the file "manifest" with a line for each chain: name, host name ("-": none), date in
seconds since 1970 ("-": now), anchor, certificates (the leaf first). The openssl program makes the keys and signatures;
the certificates are put together here, since most of them break a rule that openssl keeps."""
import base64
import datetime
import hashlib
import os
import subprocess
import sys

os.chdir(sys.argv[1])
NOW = datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0)
HOST = "www.example.org"


# DER
def tlv(tag, *parts):
    body = b"".join(parts)
    n = len(body)
    size = bytes([n]) if n < 128 else bytes([0x80 | (n.bit_length() + 7) // 8]) + n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([tag]) + size + body


def seq(*parts):
    return tlv(0x30, *parts)


# BER, which DER does not allow: VALUE with a zero byte before its length, or with an indefinite length
def content(value):
    return value[2 + (value[1] & 127 if value[1] & 128 else 0):]


def longer(value):
    size = len(content(value))
    size = size.to_bytes((size.bit_length() + 7) // 8, "big")
    return bytes([value[0], 0x81 + len(size), 0]) + size + content(value)


def indefinite(value):
    return bytes([value[0], 0x80]) + content(value) + bytes(2)


class Raw(bytes):
    """The whole encoding of the value of an extension, not only its contents."""


def integer(n):
    return tlv(0x02, n.to_bytes(n.bit_length() // 8 + 1, "big"))


def oid(text):
    first, second, *rest = map(int, text.split("."))
    out = []
    for n in [first * 40 + second] + rest:
        part = [n & 127]
        while n > 127:
            n >>= 7
            part.insert(0, n & 127 | 128)
        out += part
    return tlv(0x06, bytes(out))


def bits(data, unused=0):
    return tlv(0x03, bytes([unused]), data)


def time(t):
    if t.year < 2050:
        return tlv(0x17, t.strftime("%y%m%d%H%M%SZ").encode())
    return tlv(0x18, t.strftime("%Y%m%d%H%M%SZ").encode())


def date(when):
    """WHEN is a date, or days from now."""
    return when if isinstance(when, datetime.datetime) else NOW + datetime.timedelta(days=when)


def name(text):
    return seq(tlv(0x31, seq(oid("2.5.4.3"), tlv(0x0C, text.encode()))) if text else b"")


# Extensions: (OID, critical, value)
def ext(number, value, critical=False):
    return (number, critical, value)


def basic(ca=True, path=None):
    return ext("2.5.29.19", seq(tlv(0x01, b"\xff") if ca else b"", b"" if path is None else integer(path)), True)


SIGN, CERT_SIGN, CRL_SIGN = 0x80, 0x04, 0x02
SERVER, CLIENT, ANY, SGC = "1.3.6.1.5.5.7.3.1", "1.3.6.1.5.5.7.3.2", "2.5.29.37.0", "2.16.840.1.113730.4.1"


def usage(value):
    return ext("2.5.29.15", bits(bytes([value]), (value & -value).bit_length() - 1), True)


def purposes(*oids):
    return ext("2.5.29.37", seq(*map(oid, oids)))


def dns(text):
    return tlv(0x82, text.encode())


def ip(*octets):
    return tlv(0x87, bytes(octets))


def names(*entries, critical=False):
    return ext("2.5.29.17", seq(*entries), critical)


def constraints(permitted=(), excluded=()):
    lists = [tlv(tag, *map(seq, part)) for tag, part in ((0xA0, permitted), (0xA1, excluded)) if part]
    return ext("2.5.29.30", seq(*lists), True)


UNKNOWN = "1.2.3.4.5"
NULL = b"\x05\x00"
OTHER_NAME = tlv(0xA0, oid(UNKNOWN), tlv(0xA0, tlv(0x0C, b"x")))


# Keys
def openssl(*args, data=None):
    return subprocess.run(("openssl",) + args, input=data, stdout=subprocess.PIPE, check=True).stdout


class Key:
    def __init__(self, file, *options):
        self.file = file + ".key"
        openssl("genpkey", *options, "-out", self.file)
        self.public = openssl("pkey", "-in", self.file, "-pubout", "-outform", "DER")

    def sign(self, digest, data):
        return openssl("dgst", "-" + digest, "-sign", self.file, data=data)


def ec(file, curve="prime256v1"):
    return Key(file, "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:" + curve)


def rsa(file, size):
    return Key(file, "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:%d" % size)


def rsa_public(modulus, exponent, form=bytes):
    return seq(seq(oid("1.2.840.113549.1.1.1"), NULL), bits(form(seq(integer(modulus), integer(exponent)))))


class ExponentOne:
    """An RSA key with the exponent 1: a signature is the padded digest itself, so anyone can make one."""

    def __init__(self, key):
        self.size = 256
        self.algorithm = seq(oid("1.2.840.113549.1.1.11"), NULL)  # sha256WithRSAEncryption
        self.public = rsa_public(int(openssl("rsa", "-in", key.file, "-noout", "-modulus").split(b"=")[1], 16), 1)

    def sign(self, digest, data):
        info = seq(seq(oid("2.16.840.1.101.3.4.2.1"), NULL), tlv(0x04, hashlib.sha256(data).digest()))
        return b"\x00\x01" + b"\xff" * (self.size - 3 - len(info)) + b"\x00" + info


ED25519 = seq(seq(oid("1.3.101.112")), bits(bytes(range(32))))
ROOT, CA, SECOND_CA, OTHER, LEAF = (ec(k) for k in ("root", "ca", "ca2", "other", "leaf"))


def algorithm(digest):
    return seq(oid({"sha1": "1.2.840.10045.4.1", "sha224": "1.2.840.10045.4.3.1", "sha256": "1.2.840.10045.4.3.2"}[digest]))


class Certificate:
    """Signed by ISSUER, or by itself without one. START and END are dates, or days from now. SIGNED rewrites the
    encoding of the signed part, and SIGNATURE that of the signature."""

    count = 1

    def __init__(self, subject, key, issuer=None, exts=(), start=-10, end=80, digest="sha256", public=None, version=3, inner=None,
                 signed=bytes, signature=bytes):
        Certificate.count += 1
        self.name = subject if isinstance(subject, bytes) else name(subject)
        self.key = key
        issuer = issuer or self
        parts = [
            tlv(0xA0, integer(version - 1)) if version > 1 else b"",
            integer(Certificate.count),
            getattr(issuer.key, "algorithm", None) or algorithm(inner or digest),
            issuer.name,
            seq(time(date(start)), time(date(end))),
            self.name,
            public or key.public,
        ]
        if exts:
            # CRITICAL is a bool, or the byte of the BOOLEAN.
            items = [seq(oid(o), tlv(0x01, b"\xff" if critical is True else critical) if critical else b"",
                         value if isinstance(value, Raw) else tlv(0x04, value)) for o, critical, value in exts]
            parts.append(tlv(0xA3, seq(*items)))
        body = signed(seq(*parts))
        self.der = seq(body, getattr(issuer.key, "algorithm", None) or algorithm(digest), bits(signature(issuer.key.sign(digest, body))))


def authority(subject="Test CA", key=CA, issuer=None, drop=(), add=(), ca=True, path=None, use=CERT_SIGN | CRL_SIGN, **more):
    exts = [] if "basic" in drop else [basic(ca, path)]
    if use:
        exts.append(usage(use))
    more.setdefault("start", -500)
    more.setdefault("end", 500)
    return Certificate(subject, key, issuer, exts + list(add), **more)


def leaf(issuer, subject="leaf", san=(dns(HOST),), eku=(SERVER,), use=SIGN, add=(), critical=None, **more):
    exts = [basic(False)]
    if use:
        exts.append(usage(use))
    if eku:
        exts.append(purposes(*eku))
    if san:
        exts.append(names(*san, critical=not subject if critical is None else critical))
    return Certificate(subject, more.pop("key", LEAF), issuer, exts + list(add), **more)


def pem(file, *certificates):
    with open(file, "w") as f:
        for c in certificates:
            f.write("-----BEGIN CERTIFICATE-----\n" + base64.encodebytes(c.der).decode() + "-----END CERTIFICATE-----\n")


manifest = []


def chain(case, certificates, host=HOST, anchor=None, at=None):
    anchor = anchor or root
    for c in list(certificates) + [anchor]:
        der = c if isinstance(c, bytes) else c.der
        if der not in files:
            files[der] = "%d.der" % len(files)
            with open(files[der], "wb") as f:
                f.write(der)
    pem(files[anchor.der][:-3] + "pem", anchor)
    manifest.append(" ".join([case, host or "-", "%d" % at.timestamp() if at else "-", files[anchor.der][:-4]] + [files[c if isinstance(c, bytes) else c.der] for c in certificates]))


files = {}
root = authority("Test Root", ROOT, start=-1000, end=1000)
other = authority("Other Root", OTHER)
ca = authority(issuer=root)
good = leaf(ca)


def through(case, host=HOST, **more):
    """A chain whose CA certificate is special."""
    special = authority("Test CA 2", SECOND_CA, root, **more)
    chain(case, [leaf(special), special], host)


def below(case, host=HOST, subject="Test Root 2", inner=None, **more):
    """A chain whose anchor is special."""
    special = authority(subject, SECOND_CA, **more)
    if inner:
        between = authority("Test CA 3", CA, special)
        chain(case, [leaf(between), between], host, special)
    else:
        chain(case, [leaf(special)], host, special)


# Paths
chain("ok", [good, ca])
chain("ok-no-name", [good, ca], None)
chain("ok-root-sent", [good, ca, root])
chain("ok-other-order", [good, other, root, ca])
chain("no-intermediate", [good])
chain("unknown-root", [good, ca], anchor=other)
chain("unknown-root-sent", [good, ca, root], anchor=other)
alone = Certificate("self", LEAF, None, [basic(False), usage(SIGN), purposes(SERVER), names(dns(HOST))])
chain("self-signed", [alone])
chain("self-signed-is-anchor", [alone], anchor=alone)
chain("intermediate-is-anchor", [good], anchor=ca)
cross = authority("Cross CA", CA, other)
chain("cross-signed", [leaf(cross), cross, authority("Cross CA", CA, root)])
chain("cross-signed-expired", [leaf(cross), authority("Cross CA", CA, root, start=-400, end=-1), authority("Cross CA", CA, root)])
changed = bytearray(good.der)
changed[-3] ^= 1
chain("bad-signature", [bytes(changed), ca])
wrong = authority("Test CA", SECOND_CA, other)
chain("signed-by-other-key", [Certificate("leaf", LEAF, wrong, [purposes(SERVER), names(dns(HOST))]), ca])
fake = authority("Test Root", SECOND_CA)
chain("anchor-name-only", [leaf(fake), fake])
chain("algorithms-differ", [leaf(ca, inner="sha224"), ca])

# Time
chain("expired", [leaf(ca, start=-100, end=-1), ca])
chain("not-yet-valid", [leaf(ca, start=1, end=50), ca])
through("intermediate-expired", start=-400, end=-1)
below("root-expired", start=-1000, end=-1)
chain("days-398", [leaf(ca, start=-1, end=397), ca])
chain("days-825", [leaf(ca, start=-1, end=824), ca])
chain("days-826", [leaf(ca, start=-1, end=825), ca])
chain("days-900", [leaf(ca, start=-1, end=899), ca])

# macOS allows an hour more than 825 days.
second = datetime.timedelta(seconds=1)
most = date(-1) + datetime.timedelta(days=825, hours=1)
chain("days-825-and-an-hour", [leaf(ca, start=-1, end=most), ca])
chain("days-825-and-an-hour-exceeded", [leaf(ca, start=-1, end=most + second), ca])
years = Certificate("self", LEAF, None, [basic(False), usage(SIGN), purposes(SERVER), names(dns(HOST))], start=-1, end=899)
chain("anchor-leaf-days-900", [years], anchor=years)

# From this time on, macOS asks for an extended key usage and allows 825 days.
RULE = datetime.datetime(2019, 6, 30, 23, tzinfo=datetime.timezone.utc)
old_root = authority("Old Root", ROOT, start=RULE - 100 * second, end=1000)
old_ca = authority(issuer=old_root, start=RULE - 100 * second)


def old(case, start=RULE - second, end=80, at=None, **more):
    chain("old-" + case, [leaf(old_ca, start=start, end=end, **more), old_ca], HOST, old_root, at)


old("long")
old("long-after", start=RULE)
soon = RULE + datetime.timedelta(days=100)
old("no-eku", end=soon, at=soon - second, eku=())
old("no-eku-at-that-time", start=RULE, end=soon, at=soon - second, eku=())
old("no-eku-after", start=RULE + second, end=soon, at=soon - second, eku=())
old("no-eku-long", eku=())
old("eku-client", eku=[CLIENT])
old("eku-any", eku=[ANY])
old("eku-sgc", eku=[SGC])
old("cn-only", subject=HOST, san=())
old("sha1", digest="sha1")
old("ed25519", public=ED25519)
old("critical-unknown", add=[ext(UNKNOWN, NULL, True)])

# Names
chain("wrong-host", [good, ca], "www.example.com")
chain("host-uppercase", [good, ca], "WWW.Example.ORG")
chain("host-trailing-dot", [good, ca], HOST + ".")
chain("host-two-dots", [good, ca], HOST + "..")
chain("host-leading-dot", [good, ca], ".example.org")
star = leaf(ca, san=[dns("*.example.org")])
chain("wildcard", [star, ca])
chain("wildcard-two-labels", [star, ca], "a.b.example.org")
chain("wildcard-bare", [star, ca], "example.org")
chain("wildcard-as-host", [star, ca], "*.example.org")
chain("wildcard-partial", [leaf(ca, san=[dns("w*.example.org")]), ca])
chain("wildcard-tld", [leaf(ca, san=[dns("*.org")]), ca], "example.org")
chain("wildcard-public-suffix", [leaf(ca, san=[dns("*.co.uk")]), ca], "example.co.uk")
chain("name-with-nul", [leaf(ca, san=[dns(HOST + "\0.example.com")]), ca])
chain("cn-only", [leaf(ca, HOST, san=()), ca])
chain("empty-subject", [leaf(ca, ""), ca])
chain("empty-subject-names-not-critical", [leaf(ca, "", critical=False), ca])
address = leaf(ca, san=[ip(192, 0, 2, 1)])
chain("empty-subject-wrong-host", [leaf(ca, ""), ca], "www.example.com")
chain("ip", [address, ca], "192.0.2.1")
chain("ip-wrong", [address, ca], "192.0.2.2")
chain("ip-as-dns-name", [leaf(ca, san=[dns("192.0.2.1")]), ca], "192.0.2.1")
chain("dns-name-as-ip", [leaf(ca, san=[tlv(0x87, b"abcd")]), ca], "abcd")
v6 = leaf(ca, san=[ip(0x20, 1, 0x0D, 0xB8, *[0] * 11, 1)])
chain("ipv6", [v6, ca], "2001:db8::1")
chain("ipv6-wrong", [v6, ca], "2001:db8::2")

# Key usage of the leaf
chain("no-eku", [leaf(ca, eku=()), ca])
chain("eku-client", [leaf(ca, eku=[CLIENT]), ca])
chain("eku-any", [leaf(ca, eku=[ANY]), ca])
chain("eku-sgc", [leaf(ca, eku=[SGC]), ca])
chain("leaf-no-ku", [leaf(ca, use=0), ca])
chain("leaf-ku-certsign-only", [leaf(ca, use=CERT_SIGN), ca])
chain("leaf-is-ca", [Certificate("leaf", LEAF, ca, [basic(), usage(CERT_SIGN), purposes(SERVER), names(dns(HOST))]), ca])
client = Certificate("self", LEAF, None, [usage(SIGN), purposes(CLIENT), names(dns(HOST))])
chain("anchor-leaf-eku-client", [client], anchor=client)
sign = Certificate("self", LEAF, None, [usage(CERT_SIGN), purposes(SERVER), names(dns(HOST))])
chain("anchor-leaf-ku-certsign-only", [sign], anchor=sign)

# Certificates of TLS clients
def client(host=HOST):
    return "client=" + (host or "-")


def client_leaf(case, host=HOST, **more):
    more.setdefault("eku", [CLIENT])
    chain("client-" + case, [leaf(ca, **more), ca], client(host))


client_leaf("ok")
client_leaf("no-name", None)
client_leaf("no-san", san=())
client_leaf("email", san=[tlv(0x81, b"user@example.org")])
client_leaf("wrong-host", "www.example.com")
client_leaf("both", eku=[SERVER, CLIENT])
client_leaf("email-only", eku=["1.3.6.1.5.5.7.3.4"])
client_leaf("days-826", start=-1, end=825)
client_leaf("days-900", start=-1, end=899)
client_leaf("ku-agreement", use=0x08)
client_leaf("ku-encipherment", use=0x20)
client_leaf("ku-certsign-only", use=CERT_SIGN)
client_leaf("sha1", digest="sha1")
client_leaf("rsa1024", key=rsa("client1024", 1024))
client_leaf("ed25519", public=ED25519)
client_leaf("expired", start=-100, end=-1)
client_leaf("critical-unknown", add=[ext(UNKNOWN, NULL, True)])
for case, more in (("intermediate-eku-server", {"add": [purposes(SERVER)]}), ("intermediate-eku-client", {"add": [purposes(CLIENT)]})):
    special = authority("Test CA 2", SECOND_CA, root, **more)
    chain("client-" + case, [leaf(special, eku=[CLIENT]), special], client())
for case, eku in (("root-eku-server", SERVER), ("root-eku-client", CLIENT)):
    special = authority("Test Root 2", SECOND_CA, add=[purposes(eku)])
    chain("client-" + case, [leaf(special, eku=[CLIENT])], client(), special)
# Chains that are wrong for every policy, with a leaf that a client may use.
broken = (("intermediate-not-ca", {"ca": False}), ("intermediate-no-bc", {"drop": ["basic"]}),
          ("intermediate-expired", {"start": -400, "end": -1}), ("nc-not-permitted", {"add": [constraints([dns("example.com")])]}),
          ("intermediate-critical-unknown", {"add": [ext(UNKNOWN, NULL, True)]}))
for case, more in broken:
    special = authority("Test CA 2", SECOND_CA, root, **more)
    chain("client-" + case, [leaf(special, eku=[CLIENT]), special], client())
for case, more in (("root-not-ca", {"ca": False}), ("root-pathlen-exceeded", {"path": 0})):
    special = authority("Test Root 2", SECOND_CA, **more)
    between = [authority("Test CA 3", CA, special)] if "path" in more else []
    chain("client-" + case, [leaf((between or [special])[0], eku=[CLIENT])] + between, client(), special)
chain("client-unknown-root", [leaf(ca, eku=[CLIENT]), ca], client(), other)
forged = bytearray(leaf(ca, eku=[CLIENT]).der)
forged[-3] ^= 1
chain("client-bad-signature", [bytes(forged), ca], client())
twice = Certificate("self", LEAF, None, [usage(SIGN), purposes(CLIENT), names(dns(HOST)), ext(UNKNOWN, NULL), ext(UNKNOWN, NULL)])
chain("client-anchor-leaf-extension-twice", [twice], client(), twice)
lone = Certificate("self", LEAF, None, [basic(False), usage(SIGN), purposes(CLIENT), names(dns(HOST))])
chain("client-self-signed-is-anchor", [lone], client(), lone)

# CA certificates
through("intermediate-eku-client", add=[purposes(CLIENT)])
through("intermediate-eku-server", add=[purposes(SERVER)])
through("intermediate-not-ca", ca=False)
through("intermediate-no-bc", drop=["basic"])
through("intermediate-ku-no-certsign", use=CRL_SIGN)
nameless = authority("", SECOND_CA, root)
chain("intermediate-empty-subject", [leaf(nameless), nameless])
nameless = authority("", SECOND_CA, root, add=[names(dns("example.org"), critical=True)])
chain("intermediate-empty-subject-other-name", [leaf(nameless), nameless])
short = authority("Short CA", SECOND_CA, root, path=0)
long = authority("Long CA", CA, short)
chain("pathlen-exceeded", [leaf(long), long, short])
# The subject of the leaf is that of its issuer.
chain("pathlen-exceeded-self-issued", [leaf(long, "Long CA"), long, short])
below("root-no-bc", drop=["basic"])
below("root-not-ca", ca=False)
below("root-v1", drop=["basic"], use=0, version=1)
below("root-ku-no-certsign", use=CRL_SIGN)
below("root-eku-client", add=[purposes(CLIENT)])
below("root-eku-server", add=[purposes(SERVER)])
below("root-pathlen-zero", path=0)
below("root-pathlen-exceeded", path=0, inner=True)
below("root-empty-subject", subject="")

# Name constraints
through("nc-permitted", add=[constraints([dns("example.org")])])
through("nc-not-permitted", add=[constraints([dns("example.com")])])
through("nc-excluded", add=[constraints((), [dns("example.org")])])
through("nc-other-name", add=[constraints([OTHER_NAME])])
through("nc-other-name-excluded", add=[constraints((), [OTHER_NAME])])
below("nc-in-root", add=[constraints([dns("example.com")])])
below("nc-other-name-in-root", add=[constraints([OTHER_NAME])])

# Excluded names that a wildcard name of the leaf stands for (CVE-2025-61727)
def star_under(case, excluded=(), permitted=(), in_root=False):
    add = [constraints([dns(n) for n in permitted], [dns(n) for n in excluded])]
    special = authority("Star CA", SECOND_CA, None if in_root else root, add=add)
    certificates = [leaf(special, san=[dns("*.example.org")])] + ([] if in_root else [special])
    chain("nc-wildcard-" + case, certificates, anchor=special if in_root else None)


star_under("excluded", ["foo.example.org"])
star_under("excluded-other-case", ["FOO.Example.ORG"])
star_under("excluded-in-root", ["foo.example.org"], in_root=True)
star_under("excluded-within-permitted", ["foo.example.org"], ["example.org"])
star_under("excluded-two-labels", ["a.foo.example.org"])
star_under("excluded-below-label", [".foo.example.org"])
star_under("excluded-other-domain", ["foo.example.com"])
star_under("permitted-one-name", permitted=["www.example.org"])

# Extensions
chain("critical-unknown", [leaf(ca, add=[ext(UNKNOWN, NULL, True)]), ca])
chain("noncritical-unknown", [leaf(ca, add=[ext(UNKNOWN, NULL)]), ca])
through("intermediate-critical-unknown", add=[ext(UNKNOWN, NULL, True)])
below("root-critical-unknown", add=[ext(UNKNOWN, NULL, True)])
odd = Certificate("self", LEAF, None, [purposes(SERVER), names(dns(HOST)), ext(UNKNOWN, NULL, True)])
chain("anchor-leaf-critical-unknown", [odd], anchor=odd)
chain("extension-twice", [leaf(ca, add=[names(dns("www.example.com"))]), ca])
chain("unknown-extension-twice", [leaf(ca, add=[ext(UNKNOWN, NULL)] * 2), ca])
through("intermediate-extension-twice", add=[ext(UNKNOWN, NULL)] * 2)


def access(location, method="1.3.6.1.5.5.7.48.2"):
    return ext("1.3.6.1.5.5.7.1.1", seq(seq(oid(method), location)))


def issuer_key(*parts):
    return ext("2.5.29.35", seq(*parts))


URI = tlv(0x86, b"http://example.org/")
ISSUER = tlv(0xA1, tlv(0xA4, name("Test Root")))
SERIAL = tlv(0x82, b"\x02")
chain("aia-uri", [leaf(ca, add=[access(URI)]), ca])
chain("aia-dns-name", [leaf(ca, add=[access(dns("example.org"))]), ca])
chain("aia-directory-name", [leaf(ca, add=[access(tlv(0xA4, name("x")), "1.3.6.1.5.5.7.48.1")]), ca])
through("aki-issuer-and-serial", add=[issuer_key(ISSUER, SERIAL)])
through("aki-issuer-only", add=[issuer_key(ISSUER)])
through("aki-serial-only", add=[issuer_key(SERIAL)])
below("root-aki-issuer-only", add=[issuer_key(tlv(0xA1, tlv(0xA4, name("Test Root 2"))))])

# A CA with the subject of its issuer and a new key does not count for the path length. The key identifiers tell the two
# apart, without them LibreSSL gives up.
KEYS = [tlv(0x04, b"old"), tlv(0x04, b"new")]
one = authority("Test Root 2", OTHER, path=1)
first = authority("Test CA 3", SECOND_CA, one, path=0, add=[ext("2.5.29.14", KEYS[0])])
renewed = authority("Test CA 3", CA, first, add=[ext("2.5.29.14", KEYS[1]), issuer_key(tlv(0x80, b"old"))])
chain("pathlen-self-issued", [leaf(renewed, add=[issuer_key(tlv(0x80, b"new"))]), renewed, first], anchor=one)

chain("bad-aia", [leaf(ca, add=[ext("1.3.6.1.5.5.7.1.1", NULL)]), ca])
chain("bad-aki", [leaf(ca, add=[ext("2.5.29.35", NULL)]), ca])
chain("bad-policies", [leaf(ca, add=[ext("2.5.29.32", NULL)]), ca])
through("intermediate-bad-aia", add=[ext("1.3.6.1.5.5.7.1.1", NULL)])
through("intermediate-bad-constraints", add=[ext("2.5.29.30", NULL, True)])

# Keys and digests
chain("ok-rsa2048", [leaf(ca, key=rsa("rsa2048", 2048)), ca])
chain("leaf-rsa1024", [leaf(ca, key=rsa("rsa1024", 1024)), ca])
chain("leaf-p384", [leaf(ca, key=ec("p384", "secp384r1")), ca])
chain("leaf-p521", [leaf(ca, key=ec("p521", "secp521r1")), ca])
p224 = ec("p224", "secp224r1")
chain("leaf-p224", [leaf(ca, key=p224), ca])
chain("leaf-secp256k1", [leaf(ca, key=ec("k1", "secp256k1")), ca])
chain("leaf-ed25519", [leaf(ca, public=ED25519), ca])
P = 2**256 - 2**224 + 2**192 + 2**96 - 1
B = 0x5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604B
G = "046b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c2964fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5"
N = 0xFFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551
curve = seq(integer(1), seq(oid("1.2.840.10045.1.1"), integer(P)),
            seq(tlv(4, (P - 3).to_bytes(32, "big")), tlv(4, B.to_bytes(32, "big"))), tlv(4, bytes.fromhex(G)), integer(N), integer(1))
explicit = seq(seq(oid("1.2.840.10045.2.1"), curve), bits(LEAF.public[-65:]))
chain("leaf-explicit-curve", [leaf(ca, public=explicit), ca])
dsa = seq(seq(oid("1.2.840.10040.4.1"), seq(integer(2**2047 + 1), integer(2**255 + 95), integer(3))), bits(integer(5)))
chain("leaf-dsa", [leaf(ca, public=dsa), ca])
weak = authority("Weak CA", p224, root)
chain("intermediate-p224", [leaf(weak), weak])
weak = authority("Weak Root", p224)
chain("root-p224", [leaf(weak)], anchor=weak)
chain("leaf-sha1", [leaf(ca, digest="sha1"), ca])
chain("leaf-sha224", [leaf(ca, digest="sha224"), ca])
through("intermediate-sha1", digest="sha1")
below("root-sha1", digest="sha1")

# The outer length in a longer form than DER allows
chain("not-der", [b"\x30\x83\x00" + good.der[2:], ca])

# An RSA key with the exponent 1 lets anyone sign. macOS takes it in a leaf.
forged = ExponentOne(rsa("exponent1", 2048))
through_forged = authority("Forged CA", forged, root)
chain("intermediate-rsa-exponent-1", [leaf(through_forged), through_forged])
forged_root = authority("Forged Root", forged)
chain("root-rsa-exponent-1", [leaf(forged_root)], anchor=forged_root)
chain("leaf-rsa-exponent-1", [leaf(ca, key=forged), ca])

# BER inside the certificate, which its issuer signed like this.
def changed_leaf(case, **more):
    chain("ber-" + case, [leaf(ca, **more), ca])


SAN, KU, EKU, BC = "2.5.29.17", "2.5.29.15", "2.5.29.37", "2.5.29.19"
changed_leaf("length", signed=longer)
changed_leaf("indefinite-length", signed=indefinite)
changed_leaf("boolean-critical", add=[ext(UNKNOWN, NULL, b"\x01")])
changed_leaf("boolean-two-bytes", add=[ext(UNKNOWN, NULL, b"\xff\xff")])
changed_leaf("constructed-value", add=[ext(UNKNOWN, Raw(tlv(0x24, tlv(0x04, NULL))))])
changed_leaf("value-length", add=[ext(UNKNOWN, Raw(longer(tlv(0x04, NULL))))])
chain("ber-constructed-name", [leaf(ca, seq(tlv(0x31, seq(oid("2.5.4.3"), tlv(0x2C, tlv(0x0C, b"leaf")))))), ca])
chain("ber-name-length", [leaf(ca, seq(longer(tlv(0x31, seq(oid("2.5.4.3"), tlv(0x0C, b"leaf")))))), ca])
chain("ber-san", [leaf(ca, san=(), add=[ext(SAN, longer(seq(dns(HOST))))]), ca])
chain("ber-san-indefinite", [leaf(ca, san=(), add=[ext(SAN, indefinite(seq(dns(HOST))))]), ca])
chain("ber-san-constructed", [leaf(ca, san=[tlv(0xA2, tlv(0x16, HOST.encode()))]), ca])
chain("ber-san-trailing", [leaf(ca, san=(), add=[ext(SAN, seq(dns(HOST)) + NULL)]), ca])
chain("ber-key-usage", [leaf(ca, use=0, add=[ext(KU, longer(bits(bytes([SIGN]), 7)), True)]), ca])
chain("ber-key-usage-constructed", [leaf(ca, use=0, add=[ext(KU, tlv(0x23, bits(bytes([SIGN]), 7)), True)]), ca])
chain("ber-eku", [leaf(ca, eku=(), add=[ext(EKU, longer(seq(oid(SERVER))))]), ca])
odd_ca = Certificate("Test CA", CA, root, [ext(BC, seq(tlv(0x01, b"\x01")), True), usage(CERT_SIGN)], start=-500, end=500)
chain("ber-ca-boolean", [good, odd_ca])
odd_ca = Certificate("Test CA", CA, root, [ext(BC, longer(seq(tlv(0x01, b"\xff"))), True), usage(CERT_SIGN)], start=-500, end=500)
chain("ber-basic-constraints", [good, odd_ca])
through("ber-name-constraints", add=[ext("2.5.29.30", longer(seq(tlv(0xA0, seq(dns("example.org"))))), True)])
chain("ber-aki", [leaf(ca, add=[ext("2.5.29.35", longer(seq(tlv(0x80, b"x"))))]), ca])
chain("ber-ski", [leaf(ca, add=[ext("2.5.29.14", longer(tlv(0x04, b"x")))]), ca])
chain("ber-aia", [leaf(ca, add=[ext("1.3.6.1.5.5.7.1.1", longer(access(tlv(0x86, b"http://example.org/"))[2]))]), ca])
POLICY = seq(seq(oid("2.23.140.1.2.1")))
chain("ber-policies", [leaf(ca, add=[ext("2.5.29.32", longer(POLICY))]), ca])
chain("ber-crl-points", [leaf(ca, add=[ext("2.5.29.31", longer(seq(seq(tlv(0xA0, tlv(0xA0, tlv(0x86, b"http://example.org/")))))))]), ca])
changed_leaf("unknown-value", add=[ext(UNKNOWN, longer(seq()))])
changed_leaf("unknown-value-garbage", add=[ext(UNKNOWN, b"\xff\x80garbage")])
changed_leaf("public-key", public=rsa_public(2**2047 + 12345, 65537, longer))
changed_leaf("signature", signature=longer)
changed_leaf("algorithm", signed=lambda body: seq(content(body).replace(algorithm("sha256"), longer(algorithm("sha256")), 1)))

# What macOS does not look into: a Name in another name, the value of an otherName and a policy qualifier. The length
# of a Name itself it does check.
NAME_IN_BER = seq(tlv(0x31, seq(oid("2.5.4.3"), tlv(0x2C, tlv(0x0C, b"x")))))
chain("ber-name-outer-length", [leaf(ca, longer(name("leaf"))), ca])
changed_leaf("san-directory-name", san=[dns(HOST), tlv(0xA4, NAME_IN_BER)])
changed_leaf("san-other-name", san=[dns(HOST), tlv(0xA0, oid(UNKNOWN), indefinite(tlv(0xA0, tlv(0x0C, b"x"))))])
QUALIFIER = longer(seq(oid("1.3.6.1.5.5.7.2.1"), tlv(0x16, b"http://example.org/")))
changed_leaf("policy-qualifier", add=[ext("2.5.29.32", seq(seq(oid("2.23.140.1.2.1"), seq(QUALIFIER))))])
chain("ber-san-ip-constructed", [leaf(ca, san=[dns(HOST), tlv(0xA7, tlv(0x04, b"abcd"))]), ca])

# The security-calls test sets the anchor of this chain.
own_ca = authority("Own CA", SECOND_CA, other)
chain("own-anchor", [leaf(own_ca), own_ca], anchor=other)
twice = Certificate("self", LEAF, None, [usage(SIGN), purposes(SERVER), names(dns(HOST)), ext(UNKNOWN, NULL), ext(UNKNOWN, NULL)])
chain("anchor-leaf-extension-twice", [twice], anchor=twice)


def under(policy, *cases, prefix=None):
    """The chains of CASES once more, for POLICY."""
    for case in cases:
        fields = next(line for line in manifest if line.startswith(case + " ")).split(" ")
        manifest.append(" ".join([(prefix or policy.split("=")[0]) + ":" + case, policy] + fields[2:]))


# The basic policy has no rules for names, key usage of the leaf or its lifetime.
under("basic", "ok", "wrong-host", "cn-only", "no-eku", "eku-client", "eku-sgc", "leaf-ku-certsign-only", "days-900",
      "intermediate-eku-client", "self-signed-is-anchor", "intermediate-is-anchor", "client-email-only")
under("basic", "no-intermediate", "unknown-root", "self-signed", "bad-signature", "expired", "intermediate-expired",
      "root-expired", "intermediate-not-ca", "intermediate-no-bc", "intermediate-ku-no-certsign", "pathlen-exceeded",
      "root-not-ca", "root-no-bc", "root-v1", "root-ku-no-certsign", "root-pathlen-exceeded", "nc-not-permitted",
      "nc-in-root", "critical-unknown", "intermediate-critical-unknown", "anchor-leaf-critical-unknown",
      "extension-twice", "anchor-leaf-extension-twice", "bad-aia", "bad-policies", "intermediate-bad-constraints",
      "empty-subject-names-not-critical", "leaf-sha1", "leaf-rsa1024", "leaf-ed25519", "leaf-p224", "intermediate-sha1",
      "not-der", "nc-wildcard-excluded")
# A client: the usage and the name. The other checks are those of the basic policy.
under(client(None), "ok", "no-eku", "eku-any", "leaf-is-ca", "leaf-ku-certsign-only")

# Every policy of a list has to hold.
both = "server+client=" + HOST
under(both, "ok", "client-ok", "client-both", "client-days-900")
under("server+client=www.example.com", "client-both", prefix="other-name")
under("basic+server=www.example.com", "ok", prefix="other-name")
under("basic+server=" + HOST, "ok", "days-900", "eku-client")
under("revocation", "ok")

# The chains of the TLS servers on 127.0.0.1, whose anchor is root.pem.
LOCAL = [ip(127, 0, 0, 1)]
unknown_ca = authority("Unknown CA", SECOND_CA, other)
pem("root.pem", root)
pem("server-good.pem", leaf(ca, san=LOCAL), ca)
pem("server-wrong-host.pem", leaf(ca), ca)
pem("server-expired.pem", leaf(ca, san=LOCAL, start=-50, end=-1), ca)
pem("server-unknown.pem", leaf(unknown_ca, san=LOCAL), unknown_ca, other)

with open("manifest", "w") as f:
    f.write("\n".join(manifest) + "\n")
