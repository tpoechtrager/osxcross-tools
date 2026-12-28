#!/usr/bin/env python3
#
# An HTTP server on 127.0.0.1 for the tests of the HTTP client and of TLS, and
# a small PKI for it.
#
# Usage: web.py setup <dir> <openssl>
#          Writes the PKI into the directory: ca.pem and other-ca.pem, two
#          roots, and with the key in the same file
#            good.pem     for localhost
#            wrong.pem    for other.example
#            expired.pem  for localhost, valid in 2020
#          all three issued by the first root.
#        web.py serve <dir> <mode> [<certificate> [<TLS version>]]
#          Serves connections one after the other, with TLS if a certificate
#          is given. The TLS version (1.1, 1.2 or 1.3) is the only one that it
#          accepts. Writes the port to <dir>/port when it is ready, and for
#          each request <dir>/request-<n>.txt (its head) and
#          <dir>/body-<n>.txt (the size and the SHA-256 of its body).
#
# Modes:
#   file:<path>      sends the bytes of the file as the response
#   pieces:<path>    the same, one byte at a time
#   large:<size>     sends a body of this size in chunks
#   endless          sends a body one byte at a time, for 10 seconds
#   cut:<path>       sends the bytes of the file and closes the connection
#                    without the end of TLS
#   refuse           sends the status 403 after the head of the request, reads
#                    nothing more and closes the connection
#   sleep            reads the request and does not answer
#   silent           accepts connections and does nothing
#   proxy            a proxy: connects CONNECT requests to the port of the
#                    request on 127.0.0.1, whatever their host is, and
#                    forwards other requests to the port of their URL
#   proxy:<status>   a proxy that answers with this status
#   tsa:<dir>:<openssl>
#                    a time-stamp authority made by tsa.py

import hashlib
import os
import socket
import ssl
import subprocess
import sys
import threading
import time

# The hosts of the certificates.
NAMES = {"good": ["localhost"], "wrong": ["other.example"],
         "expired": ["localhost"]}


def run(*command, **options):
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.PIPE, **options)


def setup(directory, openssl, names=NAMES):
    os.makedirs(directory)
    # The names are in files of their own: -subj does not replace them in every
    # version of LibreSSL.
    subject = "[req]\nprompt = no\ndistinguished_name = name\n[name]\nCN = "
    config = ("[root]\nbasicConstraints = critical,CA:TRUE\n"
              "keyUsage = critical,keyCertSign,cRLSign\n"
              "subjectKeyIdentifier = hash\n"
              "[ca]\ndefault_ca = issuer\n[issuer]\n"
              "database = index.txt\nserial = serial\nnew_certs_dir = .\n"
              "default_md = sha256\npolicy = policy\nunique_subject = no\n"
              "[policy]\nCN = supplied\n")

    for name, hosts in names.items():
        config += ("[%s]\nbasicConstraints = critical,CA:FALSE\n"
                   "extendedKeyUsage = serverAuth\n"
                   "subjectAltName = %s\n"
                   % (name, ",".join("DNS:" + host for host in hosts)))

    def write(name, text):
        with open(os.path.join(directory, name), "w") as f:
            f.write(text)

    for name in ("ca", "other-ca"):
        write(name + ".cnf", subject + "Test root " + name + "\n" + config)

    for name, hosts in names.items():
        write(name + ".cnf", subject + hosts[0] + "\n" + config)

    write("index.txt", "")
    write("serial", "1000\n")

    def tool(*args):
        run(openssl, *args, cwd=directory)

    for name in ("ca", "other-ca"):
        tool("req", "-x509", "-new", "-newkey", "rsa:2048", "-nodes",
             "-keyout", name + ".key", "-out", name + ".pem", "-days", "3650",
             "-config", name + ".cnf", "-extensions", "root")

    for name in names:
        tool("req", "-new", "-newkey", "rsa:2048", "-nodes", "-keyout",
             name + ".key", "-out", name + ".csr", "-config",
             name + ".cnf")
        # "openssl x509" sets no dates before OpenSSL 3.4.
        dates = (["-startdate", "20200101000000Z", "-enddate",
                  "20201231000000Z"]
                 if name == "expired" else ["-days", "3000"])
        tool("ca", "-batch", "-notext", "-config", name + ".cnf", "-cert",
             "ca.pem", "-keyfile", "ca.key", "-in", name + ".csr", "-out",
             name + ".crt", "-extensions", name, *dates)

        with open(os.path.join(directory, name + ".pem"), "w") as f:
            for part in (name + ".crt", name + ".key"):
                with open(os.path.join(directory, part)) as source:
                    f.write(source.read())


def readHead(connection):
    head = b""

    while not head.endswith(b"\r\n\r\n"):
        byte = connection.recv(1)
        if not byte:
            raise EOFError
        head += byte

    return head.decode("latin-1")


def getLength(head):
    for line in head.split("\r\n"):
        name, _, value = line.partition(":")
        if name.lower() == "content-length":
            return int(value)

    return 0


def readBody(connection, size, keep=False):
    digest = hashlib.sha256()
    kept = []
    left = size

    while left:
        data = connection.recv(min(left, 65536))
        if not data:
            raise EOFError
        digest.update(data)
        left -= len(data)
        if keep:
            kept.append(data)

    return digest.hexdigest(), b"".join(kept)


def pump(source, target):
    try:
        while True:
            data = source.recv(65536)
            if not data:
                break
            target.sendall(data)
        target.shutdown(socket.SHUT_WR)
    except OSError:
        pass


class Server:
    def __init__(self, directory, mode, certificate, version):
        self.directory = directory
        self.mode, _, self.argument = mode.partition(":")
        self.count = 0
        self.context = None

        if certificate:
            self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.context.load_cert_chain(certificate)

            if version:
                number = getattr(ssl.TLSVersion,
                                 "TLSv" + version.replace(".", "_"))
                # LibreSSL has no security levels.
                if version == "1.1" and "LibreSSL" not in ssl.OPENSSL_VERSION:
                    self.context.set_ciphers("ALL:@SECLEVEL=0")
                self.context.minimum_version = number
                self.context.maximum_version = number

    def write(self, name, text):
        # Under another name first, so that a test never sees a part of it.
        path = os.path.join(self.directory, name)
        with open(path + ".tmp", "w") as f:
            f.write(text)
        os.rename(path + ".tmp", path)

    def getFile(self):
        with open(self.argument, "rb") as f:
            return f.read()

    def serve(self, connection):
        if self.mode == "silent":
            time.sleep(60)
            return

        head = readHead(connection)
        self.count += 1
        self.write("request-%d.txt" % self.count, head.replace("\r\n", "\n"))

        if self.mode == "refuse":
            connection.sendall(b"HTTP/1.1 403 Forbidden\r\n"
                               b"Content-Length: 7\r\n\r\nrefused")
            time.sleep(0.3)
            return

        if self.mode == "proxy":
            self.tunnel(connection, head)
            return

        size = getLength(head)
        digest, body = readBody(connection, size, self.mode == "tsa")
        self.write("body-%d.txt" % self.count, "%d %s\n" % (size, digest))

        if self.mode == "file":
            connection.sendall(self.getFile())
        elif self.mode == "pieces":
            for byte in self.getFile():
                connection.sendall(bytes([byte]))
        elif self.mode == "endless":
            connection.sendall(b"HTTP/1.1 200 OK\r\n\r\n")
            end = time.monotonic() + 10
            while time.monotonic() < end:
                connection.sendall(b"x")
        elif self.mode == "large":
            connection.sendall(b"HTTP/1.1 200 OK\r\n"
                               b"Transfer-Encoding: chunked\r\n\r\n")
            left = int(self.argument)
            block = bytes(range(251)) * 200
            while left:
                part = block[:left]
                connection.sendall(b"%x\r\n%s\r\n" % (len(part), part))
                left -= len(part)
            connection.sendall(b"0\r\n\r\n")
        elif self.mode == "cut":
            connection.sendall(self.getFile())
        elif self.mode == "sleep":
            time.sleep(60)
        elif self.mode == "tsa":
            self.answerTimestamp(connection, body)

    def answerTimestamp(self, connection, query):
        directory, _, openssl = self.argument.partition(":")
        path = lambda name: os.path.join(directory, name)
        with open(path("query.tsq"), "wb") as f:
            f.write(query)
        run(openssl, "ts", "-reply", "-queryfile", path("query.tsq"),
            "-config", path("tsa.cnf"), "-out", path("reply.tsr"))
        with open(path("reply.tsr"), "rb") as f:
            reply = f.read()
        connection.sendall(b"HTTP/1.1 200 OK\r\n"
                           b"Content-Type: application/timestamp-reply\r\n"
                           b"Content-Length: %d\r\n\r\n%s"
                           % (len(reply), reply))

    def tunnel(self, connection, head):
        if self.argument:
            connection.sendall(b"HTTP/1.1 %s Refused\r\n"
                               b"Content-Length: 0\r\n\r\n"
                               % self.argument.encode())
            return

        method, target = head.split(" ")[:2]
        if method != "CONNECT":
            target = target.split("/")[2]
        port = int(target.rpartition(":")[2])
        with socket.create_connection(("127.0.0.1", port)) as other:
            if method == "CONNECT":
                # A length that belongs to nothing: it has no meaning here.
                connection.sendall(b"HTTP/1.1 200 Connected\r\n"
                                   b"Content-Length: 5\r\n\r\n")
            else:
                other.sendall(head.encode("latin-1"))
            thread = threading.Thread(target=pump, args=(other, connection))
            thread.start()
            pump(connection, other)
            thread.join()

    def handle(self, raw):
        with raw:
            raw.settimeout(60)
            if not self.context:
                self.serve(raw)
                if self.mode == "cut":
                    raw.shutdown(socket.SHUT_WR)
                    time.sleep(0.2)
                return

            if self.mode == "silent":
                time.sleep(60)
                return

            with self.context.wrap_socket(raw, server_side=True) as secure:
                self.serve(secure)
                if self.mode == "cut":
                    # Only the end of TCP.
                    socket.socket.shutdown(secure, socket.SHUT_WR)
                    time.sleep(0.2)
                elif self.mode != "refuse":
                    try:
                        secure.unwrap()
                    except (OSError, ValueError):
                        pass

    def run(self):
        # Python 3.7 has no socket.create_server().
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen(16)
        self.write("port", "%d\n" % listener.getsockname()[1])

        while True:
            raw, _ = listener.accept()
            try:
                self.handle(raw)
            except (EOFError, OSError, ValueError):
                pass


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "setup":
        setup(sys.argv[2], sys.argv[3])
    elif 4 <= len(sys.argv) <= 6 and sys.argv[1] == "serve":
        Server(sys.argv[2], sys.argv[3], *(sys.argv[4:] + ["", ""])[:2]).run()
    else:
        sys.exit("usage: web.py setup <dir> <openssl>\n"
                 "       web.py serve <dir> <mode> [<certificate> "
                 "[<TLS version>]]")


if __name__ == "__main__":
    main()
