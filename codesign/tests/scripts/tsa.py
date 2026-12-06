#!/usr/bin/env python3
#
# A time-stamp authority (RFC 3161) for the tests, with the openssl tool:
#
#   tsa.py setup <dir> <openssl> [<notBefore> <notAfter>]
#       writes a self-signed certificate "Test TSA" with the extended key
#       usage timeStamping, its key and a configuration for openssl ts into
#       <dir>. The dates are in openssl's format (20200101000000Z) and need
#       OpenSSL 3.4 or later; without them, the certificate is valid for
#       ten years from now.

import os
import subprocess
import sys


def run(openssl, *args):
    subprocess.run([openssl] + list(args), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def setup(directory, openssl, dates):
    os.makedirs(directory, exist_ok=True)
    path = lambda name: os.path.join(directory, name)
    with open(path("ext.cnf"), "w") as f:
        f.write("[ext]\n"
                "basicConstraints=critical,CA:FALSE\n"
                "keyUsage=critical,digitalSignature\n"
                "extendedKeyUsage=critical,timeStamping\n")
    run(openssl, "genpkey", "-algorithm", "RSA", "-pkeyopt",
        "rsa_keygen_bits:2048", "-out", path("tsa.key"))
    validity = (["-not_before", dates[0], "-not_after", dates[1]]
                if dates else ["-days", "3650"])
    run(openssl, "req", "-x509", "-new", "-key", path("tsa.key"), "-subj",
        "/CN=Test TSA/O=Test", "-set_serial", "5", "-config",
        path("ext.cnf"), "-extensions", "ext", "-out", path("tsa.pem"),
        *validity)
    with open(path("serial"), "w") as f:
        f.write("01\n")
    # Apple's codesign asks for the policy 1.2.3.4.5.6.
    with open(path("tsa.cnf"), "w") as f:
        f.write("[tsa]\ndefault_tsa = config\n[config]\n"
                "serial = %s\nsigner_cert = %s\nsigner_key = %s\n"
                "signer_digest = sha256\ndefault_policy = 1.2.3.4.5.6\n"
                "digests = sha1, sha256, sha384\naccuracy = secs:1\n"
                "ess_cert_id_alg = sha256\n"
                % (path("serial"), path("tsa.pem"), path("tsa.key")))


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "setup":
        setup(sys.argv[2], sys.argv[3], sys.argv[4:6])
    else:
        sys.exit("usage: tsa.py setup <dir> <openssl> [<notBefore> "
                 "<notAfter>]")


if __name__ == "__main__":
    main()
