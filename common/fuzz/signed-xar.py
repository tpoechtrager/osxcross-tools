#!/usr/bin/env python3
#
# signed-xar.py <out> <work> [<openssl>]: writes XAR archives signed in the
# layout of Apple's (see formats/archive/xar-signature.h) into <out>, as
# seeds of the xar fuzz target. A made-up PKI signs them: a root, an
# intermediate and a signer with the extensions of Apple's software update
# signer, and a time-stamp authority under the root. The <KeyInfo> of each
# archive has the signer first and then the intermediate and the root, which
# the target takes as anchors. <work> holds the keys and the temporary files.
#
# The archives: an RSA signature alone; with a CMS signature from openssl
# cms; with a CMS signature that carries a time-stamp token of the
# authority as an unsigned attribute (added here, openssl cms cannot); and
# with such a CMS signature alone. Each has a stored and a zlib member with
# checksums.
#
# Needs the openssl tool, 3.0 or later. Called by corpus.sh.

import base64
import hashlib
import os
import subprocess
import sys
import zlib


def run(*args):
    subprocess.run([OPENSSL] + list(args), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def path(name):
    return os.path.join(WORK, name)


def read(name):
    with open(path(name), "rb") as f:
        return f.read()


def write(name, data):
    with open(path(name), "wb") as f:
        f.write(data)


ROOT_EXT = ("basicConstraints=critical,CA:TRUE\n"
            "keyUsage=critical,keyCertSign,cRLSign\n")
INT_EXT = ROOT_EXT + ("extendedKeyUsage=1.2.840.113635.100.4.1\n"
                      "1.2.840.113635.100.6.2.19=ASN1:NULL\n")
SIGNER_EXT = ("basicConstraints=critical,CA:FALSE\n"
              "keyUsage=critical,digitalSignature\n"
              "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n"
              "subjectKeyIdentifier=hash\n"
              "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n")
TSA_EXT = ("basicConstraints=critical,CA:FALSE\n"
           "keyUsage=critical,digitalSignature\n"
           "extendedKeyUsage=critical,timeStamping\n")


def certificate(name, issuer, ext):
    """A certificate with a new RSA key, as <name>.pem, .key and .der."""
    run("genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048",
        "-out", path(name + ".key"))
    write(name + ".ext", ext.encode())
    run("req", "-new", "-key", path(name + ".key"), "-out",
        path(name + ".csr"), "-subj", "/CN=Fuzz " + name + "/O=Fuzz")
    command = ["x509", "-req", "-in", path(name + ".csr"), "-days", "3650",
               "-extfile", path(name + ".ext"), "-out", path(name + ".pem")]
    if issuer:
        command += ["-CA", path(issuer + ".pem"), "-CAkey",
                    path(issuer + ".key"), "-set_serial", "7"]
    else:
        command += ["-signkey", path(name + ".key")]
    run(*command)
    run("x509", "-in", path(name + ".pem"), "-outform", "DER", "-out",
        path(name + ".der"))


# DER, as far as the CMS signature needs it: (tag, content) pairs.

def der_length(size):
    if size < 0x80:
        return bytes([size])
    data = size.to_bytes((size.bit_length() + 7) // 8, "big")
    return bytes([0x80 | len(data)]) + data


def der(tag, content):
    return bytes([tag]) + der_length(len(content)) + content


def der_items(data):
    """The elements of a constructed content: (tag, content) pairs."""
    items = []
    at = 0
    while at < len(data):
        tag = data[at]
        size = data[at + 1]
        at += 2
        if size & 0x80:
            count = size & 0x7f
            size = int.from_bytes(data[at:at + count], "big")
            at += count
        items.append((tag, data[at:at + size]))
        at += size
    return items


def add_token(cms, token):
    """The CMS signature with 'token' as the unsigned attribute
    id-aa-timeStampToken of its only signer (RFC 3161, appendix A)."""
    (tag, info), = der_items(cms)                  # ContentInfo
    oid, explicit = der_items(info)
    (_, signed_data), = der_items(explicit[1])     # [0] EXPLICIT SignedData
    fields = der_items(signed_data)
    (_, signer), = der_items(fields[-1][1])        # SET OF SignerInfo
    attribute = der(0x30, der(0x06, bytes.fromhex("2a864886f70d010910020e")) +
                    der(0x31, token))
    signer_fields = der_items(signer) + [(0xa1, attribute)]
    signer = der(0x30, b"".join(der(t, c) for t, c in signer_fields))
    fields[-1] = (fields[-1][0], signer)
    signed_data = der(0x30, b"".join(der(t, c) for t, c in fields))
    return der(tag, der(oid[0], oid[1]) + der(explicit[0], signed_data))


def signature_value(cms):
    """The signature of the only signer of a CMS signature."""
    (_, info), = der_items(cms)
    (_, signed_data), = der_items(der_items(info)[1][1])
    (_, signer), = der_items(der_items(signed_data)[-1][1])
    return [c for t, c in der_items(signer) if t == 0x04][-1]


def timestamp_token(data):
    write("stamped", data)
    run("ts", "-query", "-data", path("stamped"), "-sha256", "-cert", "-out",
        path("stamped.tsq"))
    run("ts", "-reply", "-queryfile", path("stamped.tsq"), "-config",
        path("tsa.cnf"), "-token_out", "-out", path("stamped.tst"))
    return read("stamped.tst")


def archive(cms_kind, with_rsa=True):
    """A signed archive: header, table, heap (the table digest at 0, the
    RSA signature at 20, the members, then the CMS signature). Without
    'with_rsa' the table does not name the RSA signature."""
    stored = b"the stored member\n"
    plain = b"the zlib member " * 40
    packed = zlib.compress(plain, 9)
    members = [("stored", stored, stored, "application/octet-stream"),
               ("packed", packed, plain, "application/x-gzip")]
    key_info = "".join(
        "<X509Certificate>%s</X509Certificate>" %
        base64.b64encode(read(n + ".der")).decode()
        for n in ("signer", "int", "root"))
    key_info = ('<KeyInfo xmlns="http://www.w3.org/2000/09/xmldsig#">'
                '<X509Data>' + key_info + '</X509Data></KeyInfo>')
    toc = ('<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc>'
           '<checksum style="sha1"><offset>0</offset><size>20</size>'
           '</checksum>')
    if with_rsa:
        toc += ('<signature style="RSA"><offset>20</offset>'
                '<size>256</size>' + key_info + '</signature>')
    heap = b""
    cms_slot = 8192
    if cms_kind:
        toc += ('<x-signature style="CMS"><offset>%d</offset><size>%d</size>'
                '%s</x-signature>' %
                (276 + sum(len(m[1]) for m in members), cms_slot,
                 "" if with_rsa else key_info))
    offset = 276
    for number, (name, data, original, style) in enumerate(members):
        toc += ('<file id="%d"><name>%s</name><type>file</type><data>'
                '<offset>%d</offset><length>%d</length><size>%d</size>'
                '<encoding style="%s"/>'
                '<archived-checksum style="sha1">%s</archived-checksum>'
                '<extracted-checksum style="sha1">%s</extracted-checksum>'
                '</data></file>' %
                (number + 1, name, offset, len(data), len(original), style,
                 hashlib.sha1(data).hexdigest(),
                 hashlib.sha1(original).hexdigest()))
        offset += len(data)
        heap += data
    toc = (toc + "</toc></xar>\n").encode()

    compressed = zlib.compress(toc, 9)
    digest = hashlib.sha1(compressed).digest()
    write("toc.sha1", digest)
    run("pkeyutl", "-sign", "-inkey", path("signer.key"), "-in",
        path("toc.sha1"), "-pkeyopt", "digest:sha1", "-out", path("toc.sig"))
    rsa = read("toc.sig")
    assert len(rsa) == 256

    cms = b""
    if cms_kind:
        # A signer identified by its key identifier, as in Apple's.
        run("cms", "-sign", "-binary", "-nosmimecap", "-keyid", "-md",
            "sha256", "-in", path("toc.sha1"), "-signer", path("signer.pem"),
            "-inkey", path("signer.key"), "-certfile", path("int.pem"),
            "-outform", "DER", "-out", path("toc.cms"))
        cms = read("toc.cms")
        if cms_kind == "token":
            cms = add_token(cms, timestamp_token(signature_value(cms)))
        assert len(cms) + 16 <= cms_slot
        cms = cms.ljust(cms_slot, b"\0")

    header = (b"xar!" + (28).to_bytes(2, "big") + (1).to_bytes(2, "big") +
              len(compressed).to_bytes(8, "big") +
              len(toc).to_bytes(8, "big") + (1).to_bytes(4, "big"))
    return header + compressed + digest + rsa + heap + cms


def main():
    global OPENSSL, WORK
    out, WORK = sys.argv[1], sys.argv[2]
    OPENSSL = sys.argv[3] if len(sys.argv) > 3 else "openssl"
    os.makedirs(WORK, exist_ok=True)
    os.makedirs(out, exist_ok=True)

    certificate("root", "", ROOT_EXT)
    certificate("int", "root", INT_EXT)
    certificate("signer", "int", SIGNER_EXT)
    certificate("tsa", "root", TSA_EXT)
    write("serial", b"01\n")
    write("tsa.cnf", (
        "[tsa]\ndefault_tsa = config\n[config]\n"
        "serial = %s\nsigner_cert = %s\nsigner_key = %s\n"
        "signer_digest = sha256\ndefault_policy = 1.2.3.4.5.6\n"
        "digests = sha1, sha256, sha384\naccuracy = secs:1\n"
        "ess_cert_id_alg = sha256\n" %
        (path("serial"), path("tsa.pem"), path("tsa.key"))).encode())

    for kind in ("", "cms", "token"):
        with open(os.path.join(out, "signed-" + (kind or "rsa")), "wb") as f:
            f.write(archive(kind))
    with open(os.path.join(out, "signed-cms-only"), "wb") as f:
        f.write(archive("token", with_rsa=False))


OPENSSL = "openssl"
WORK = "."
main()
