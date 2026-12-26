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
#
#   tsa.py serve <dir> <openssl> <mode>
#       answers HTTP POST requests on 127.0.0.1 with the authority in <dir>
#       until it is killed. It writes its port to <dir>/port, and each
#       request to <dir>/request-<n>.txt (request line and headers) and
#       <dir>/request-<n>.der (body). <mode> is one of:
#         reply         the reply of openssl ts -reply, with Content-Length
#         chunked       the same in chunks
#         badimprint    the reply to the request with a byte of the message
#                       imprint changed
#         badnonce      the same with a byte of the nonce changed
#         status:<n>    a TimeStampResp with PKIStatus <n> and no token
#         http:<n>      the HTTP status <n> with an HTML page
#         garbage       200 with bytes that are not DER
#         close         closes the connection without an answer
#         sleep         waits 60 seconds, then closes the connection

import http.server
import os
import subprocess
import sys
import time


def run(openssl, *args):
    subprocess.run([openssl] + list(args), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def setup(directory, openssl, dates):
    os.makedirs(directory, exist_ok=True)
    path = lambda name: os.path.join(directory, name)
    with open(path("ext.cnf"), "w") as f:
        # LibreSSL wants a [req] section with a distinguished_name.
        f.write("[req]\ndistinguished_name=dn\n[dn]\n"
                "[ext]\n"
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


# The offsets of a byte of the message imprint and of the last one of the
# nonce in the requests. The policy between them can be missing, so that of the
# nonce counts from the end, where the three bytes of certReq follow.
IMPRINT_OFFSET = 30
NONCE_OFFSET = -4


def serve(directory, openssl, mode):
    path = lambda name: os.path.join(directory, name)
    count = [0]

    def reply(query):
        with open(path("query.tsq"), "wb") as f:
            f.write(query)
        run(openssl, "ts", "-reply", "-queryfile", path("query.tsq"),
            "-config", path("tsa.cnf"), "-out", path("reply.tsr"))
        with open(path("reply.tsr"), "rb") as f:
            return f.read()

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def do_POST(self):
            count[0] += 1
            body = self.rfile.read(int(self.headers.get("Content-Length",
                                                        "0")))
            with open(path("request-%d.txt" % count[0]), "w") as f:
                f.write(self.requestline + "\n" + str(self.headers))
            with open(path("request-%d.der" % count[0]), "wb") as f:
                f.write(body)

            if mode in ("reply", "chunked"):
                self.answer(200, reply(body), mode == "chunked")
            elif mode in ("badimprint", "badnonce"):
                at = IMPRINT_OFFSET if mode == "badimprint" else NONCE_OFFSET
                changed = bytearray(body)
                changed[at] ^= 1
                self.answer(200, reply(changed))
            elif mode.startswith("status:"):
                self.answer(200, bytes([0x30, 0x05, 0x30, 0x03, 0x02, 0x01,
                                        int(mode[7:])]))
            elif mode.startswith("http:"):
                self.answer(int(mode[5:]), b"<!DOCTYPE html><html></html>",
                            kind="text/html")
            elif mode == "garbage":
                self.answer(200, b"\x30\x82garbage")
            elif mode == "close":
                self.close_connection = True
            elif mode == "sleep":
                time.sleep(60)
                self.close_connection = True

        def answer(self, status, data, chunked=False,
                   kind="application/timestamp-reply"):
            self.send_response(status)
            self.send_header("Content-Type", kind)
            if chunked:
                self.send_header("Transfer-Encoding", "chunked")
                self.end_headers()
                for start in range(0, len(data), 1000):
                    piece = data[start:start + 1000]
                    self.wfile.write(b"%x\r\n%s\r\n" % (len(piece), piece))
                self.wfile.write(b"0\r\n\r\n")
            else:
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

        def log_message(self, *args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    with open(path("port.tmp"), "w") as f:
        f.write("%d\n" % server.server_address[1])
    os.rename(path("port.tmp"), path("port"))
    server.serve_forever()


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "setup":
        setup(sys.argv[2], sys.argv[3], sys.argv[4:6])
    elif len(sys.argv) == 5 and sys.argv[1] == "serve":
        serve(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit("usage: tsa.py setup <dir> <openssl> [<notBefore> "
                 "<notAfter>]\n"
                 "       tsa.py serve <dir> <openssl> <mode>")


if __name__ == "__main__":
    main()
