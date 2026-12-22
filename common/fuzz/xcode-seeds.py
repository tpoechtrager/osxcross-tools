# xcode-seeds.py <pki> <out> <openssl>: writes seeds for the target "xcode"
# (see fuzz-xcode.cpp) to <out>. <pki> is the directory of mkpki.sh. The
# executable is made as in tests/codesign/signature/xcode.cpp: a thin
# Mach-O file with a code signature whose CodeDirectory seals Info.plist and
# CodeResources, signed by a certificate "Software Signing" of the test PKI.
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import time

pki, out, openssl = sys.argv[1:4]
os.makedirs(out, exist_ok=True)


def run(*args, data=None):
    return subprocess.run([openssl] + list(args), input=data, check=True,
                          stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL).stdout


work = tempfile.mkdtemp()
leaf_key = os.path.join(work, "software.key")
run("genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048",
    "-out", leaf_key)
csr = os.path.join(work, "software.csr")
run("req", "-new", "-key", leaf_key, "-subj", "/CN=Software Signing", "-out",
    csr)
ext = os.path.join(work, "software.ext")
open(ext, "w").write("basicConstraints=critical,CA:FALSE\n"
                     "keyUsage=critical,digitalSignature\n"
                     "extendedKeyUsage=critical,codeSigning\n"
                     "1.2.840.113635.100.6.22=ASN1:NULL\n")
leaf = os.path.join(work, "software.pem")
run("x509", "-req", "-in", csr, "-CA", pki + "/devidca.pem", "-CAkey",
    pki + "/devidca.key", "-set_serial", "4", "-days", "30", "-out", leaf,
    "-extfile", ext)
root = run("x509", "-in", pki + "/root.pem", "-outform", "DER")
inter = run("x509", "-in", pki + "/devidca.pem", "-outform", "DER")


def sha1(data):
    return hashlib.sha1(data).digest()


def be32(n):
    return struct.pack(">I", n)


def executable(info, resources, identifier, seal_info=None,
               attributes=False):
    """The seals are those of 'seal_info' (default: 'info') and 'resources'.
    With 'attributes', the signature has signed attributes and SHA-256."""
    seal_info = info if seal_info is None else seal_info
    directory = bytearray(48)
    directory[0:4] = be32(0xfade0c02)
    directory[8:12] = be32(0x20100)
    directory[20:24] = be32(48)
    directory[24:28] = be32(3)
    directory[36] = 20
    directory[37] = 1
    directory += identifier + b"\0"
    directory += sha1(resources) + bytes(20) + sha1(seal_info)
    directory[4:8] = be32(len(directory))
    directory[16:20] = be32(len(directory))
    directory = bytes(directory)
    cms = run("cms", "-sign", "-binary",
              *(["-md", "sha256"] if attributes
                else ["-noattr", "-md", "sha1"]),
              "-outform", "DER", "-signer", leaf, "-inkey", leaf_key,
              "-certfile", pki + "/devidca.pem", data=directory)
    size = 28 + len(directory) + 8 + len(cms)
    macho = bytearray(48)
    macho[0:4] = struct.pack("<I", 0xfeedfacf)
    macho[4:8] = struct.pack("<I", 0x01000007)
    macho[12:16] = struct.pack("<I", 2)
    macho[16:20] = struct.pack("<I", 1)
    macho[20:24] = struct.pack("<I", 16)
    macho[32:36] = struct.pack("<I", 0x1d)
    macho[36:40] = struct.pack("<I", 16)
    macho[40:44] = struct.pack("<I", 48)
    macho[44:48] = struct.pack("<I", size)
    for word in (0xfade0cc0, size, 2, 0, 28, 0x10000, 28 + len(directory)):
        macho += be32(word)
    macho += directory + be32(0xfade0b01) + be32(8 + len(cms)) + cms
    return bytes(macho)


def info(identifier="com.apple.dt.Xcode", version="6.4"):
    return ("<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
            "<string>%s</string><key>CFBundleShortVersionString</key>"
            "<string>%s</string></dict></plist>" % (identifier,
                                                    version)).encode()


def seed(name, mode, exe, plist, resources, root_der, intermediate, now):
    parts = (exe, plist, resources, root_der)
    data = bytes([mode]) + struct.pack(">I", now)
    for part in parts:
        data += struct.pack(">I", len(part))[1:]
    for part in parts:
        data += part
    with open(os.path.join(out, name), "wb") as f:
        f.write(data + intermediate)


now = int(time.time()) + 86400
resources = (b"<plist version=\"1.0\"><dict><key>files2</key><dict>"
             b"<key>SDKs/a</key><data>AAECAwQFBgcICQoLDA0ODxAREhM=</data>"
             b"</dict></dict></plist>")
good = info()
exe = executable(good, resources, b"com.apple.dt.Xcode")
seed("xcode-valid", 1, exe, good, resources, root, inter, now)
seed("xcode-attributes", 1,
     executable(good, resources, b"com.apple.dt.Xcode", attributes=True), good,
     resources, root, inter, now)
seed("xcode-apple-intermediate", 0, exe, good, resources, root, b"", now)
seed("xcode-wrong-intermediate", 1, exe, good, resources, root, root, now)
seed("xcode-no-root", 1, exe, good, resources, b"", inter, now)
seed("xcode-later", 1, exe, good, resources, root, inter, now + 86400 * 400)
seed("xcode-info-mismatch", 1, exe, info(version="7.0"), resources, root,
     inter, now)
seed("xcode-resources-mismatch", 1, exe, good, resources + b" ", root, inter,
     now)
bad_version = info(version="6..4")
seed("xcode-bad-version", 1,
     executable(bad_version, resources, b"com.apple.dt.Xcode"), bad_version,
     resources, root, inter, now)
other = info(identifier="com.example.app")
seed("xcode-other-identifier", 1, executable(other, resources,
     b"com.example.app"), other, resources, root, inter, now)
seed("xcode-no-signature", 1, exe[:48], good, resources, root, inter, now)
