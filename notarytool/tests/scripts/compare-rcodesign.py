#!/usr/bin/env python3
#
# Runs rcodesign (https://github.com/indygreg/apple-platform-rs), a client of
# Apple's notary service of its own, and notarytool against notary-server.py
# and says how their requests differ.
#
# Usage: compare-rcodesign.py [--keep] <rcodesign> [<notarytool>]
#          <notarytool> is ../../notarytool from the directory of this script
#          unless given. --keep does not remove the temporary directory, which
#          has the records of all requests.
#
# It needs Linux, unshare (util-linux), ip (iproute2) and openssl. It does not
# download or build rcodesign.
#
# Nothing may reach Apple or Amazon. So the script starts itself again in a
# network namespace of its own, with only the loopback interface, and does
# nothing if it cannot.
#
# rcodesign follows https_proxy and SSL_CERT_FILE for Apple's host. Its SDK for
# S3 does not, so /etc/hosts of the namespace sends the hosts of S3 to this
# script, which passes the connections on to the server. rcodesign runs with
# the server option --other-client, notarytool without it.
#
# The exit status is 0 if all commands ended as expected and the server found
# no problem. Differences between the requests are not an error. It is 1 if
# not, and 2 if the script did not run.

import base64
import errno
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.join(HERE, "notary-server.py")
INSIDE = "--inside-namespace"
KEY_ID = "2X9R4HXF34"
ISSUER = "57246542-96fe-1a63-e053-0824d011072a"
ID = "2efe2717-52ef-43a5-96dc-0797e4ca1041"
S3_ADDRESSES = [
    ("127.0.0.2", "notary-submissions-prod.s3.us-west-2.amazonaws.com"),
    ("127.0.0.3", "notary-submissions-prod.s3-accelerate.amazonaws.com")]

# Name, answers of the server, arguments of rcodesign and of notarytool, and
# whether the command succeeds. "{file}" is the file to submit.
SCENARIOS = [
    ("submit", [], ["notary-submit", "{file}"], ["submit", "{file}"], True),
    ("submit --wait, accepted", ["status=pending,ok"],
     ["notary-submit", "--wait", "{file}"], ["submit", "--wait", "{file}"],
     True),
    ("submit --wait, invalid", ["status=pending,invalid"],
     ["notary-submit", "--wait", "{file}"], ["submit", "--wait", "{file}"],
     False),
    ("wait", [], ["notary-wait", ID], ["wait", ID], True),
    ("log", [], ["notary-log", ID], ["log", ID], True),
    ("history", [], ["notary-list"], ["history"], True)]


def fail(text):
    sys.stderr.write("compare-rcodesign.py: " + text + "\n")
    sys.exit(2)


def checkIsolation():
    with open("/proc/self/net/dev") as f:
        interfaces = [line.split(":")[0].strip() for line in f if ":" in line]
    if interfaces != ["lo"]:
        fail("not alone in a network namespace: " + " ".join(interfaces))
    with open("/proc/self/net/route") as f:
        if len(f.readlines()) > 1:
            fail("the network namespace has routes")
    # An address for documentation (RFC 5737), which nobody has.
    with socket.socket() as probe:
        probe.settimeout(3)
        if probe.connect_ex(("192.0.2.1", 443)) != errno.ENETUNREACH:
            fail("the network namespace has a way out")


def setupNamespace(directory):
    subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
    hosts = os.path.join(directory, "hosts")
    with open(hosts, "w") as f:
        f.write("127.0.0.1 localhost\n")
        for address, host in S3_ADDRESSES:
            f.write("%s %s\n" % (address, host))
    subprocess.run(["mount", "--bind", hosts, "/etc/hosts"], check=True)
    for address, host in S3_ADDRESSES:
        if socket.gethostbyname(host) != address:
            fail("/etc/hosts has no effect on " + host)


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


class Forwarder:
    """Passes the connections to the hosts of S3 on to the server."""

    def __init__(self):
        self.port = None
        for address, host in S3_ADDRESSES:
            listener = socket.socket()
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            listener.bind((address, 443))
            listener.listen(16)
            threading.Thread(target=self.accept, args=(listener, host),
                             daemon=True).start()

    def accept(self, listener, host):
        while True:
            connection, _ = listener.accept()
            threading.Thread(target=self.forward, args=(connection, host),
                             daemon=True).start()

    def forward(self, connection, host):
        with connection, socket.create_connection(
                ("127.0.0.1", self.port)) as server:
            server.sendall(("CONNECT %s:443 HTTP/1.1\r\n\r\n" % host).encode())
            head = b""
            while not head.endswith(b"\r\n\r\n"):
                byte = server.recv(1)
                if not byte:
                    return
                head += byte
            thread = threading.Thread(target=pump, args=(server, connection))
            thread.start()
            pump(connection, server)
            thread.join()


def readText(path):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return ""


def runClient(directory, forwarder, command, answers, otherClient, publicKey):
    """Runs one command against a server of its own. Returns the exit status,
    the output, the recorded requests and the problems of the server."""
    openssl = shutil.which("openssl")
    subprocess.run([sys.executable, "-I", SERVER, "setup", directory, openssl],
                   check=True)
    options = ["--record"] + (["--other-client"] if otherClient else [])
    server = subprocess.Popen(
        [sys.executable, "-I", SERVER, "serve"] + options +
        [directory, openssl, publicKey, KEY_ID, ISSUER] + answers)
    try:
        portFile = os.path.join(directory, "port")
        for _ in range(500):
            if readText(portFile).endswith("\n"):
                break
            time.sleep(0.02)
        else:
            fail("the server did not start")
        forwarder.port = int(readText(portFile))
        environment = {
            "PATH": "/usr/bin:/bin", "HOME": directory,
            "https_proxy": "http://127.0.0.1:%d" % forwarder.port,
            "SSL_CERT_FILE": os.path.join(directory, "ca.pem"),
            "AWS_EC2_METADATA_DISABLED": "true"}
        try:
            result = subprocess.run(
                command, env=environment, cwd=directory, timeout=120,
                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT)
            status, output = result.returncode, result.stdout
        except subprocess.TimeoutExpired as expired:
            status, output = None, expired.stdout or b""
        # The server writes the record before it answers, so it is complete.
        records = [json.loads(line) for line in
                   readText(os.path.join(directory,
                                         "record.jsonl")).splitlines()]
        return (status, output.decode("utf-8", "replace"), records,
                readText(os.path.join(directory, "problems.txt")))
    finally:
        server.kill()
        server.wait()


def decodePart(text):
    return json.loads(base64.urlsafe_b64decode(text + "=" * (-len(text) % 4)))


def describe(record):
    """The parts of a request that can be compared, as name -> text. Times,
    signatures and keys are left out."""
    parts = {"method": record["method"], "host": record["host"]}
    target = record["target"]
    if target.startswith("https://"):
        parts["form of the target"] = "the whole address"
        target = "/" + target.split("/", 3)[3]
    else:
        parts["form of the target"] = "the path"
    path, _, query = target.partition("?")
    # The query of the log has a random signature.
    if record["endpoint"] == "logfile":
        query = query.split("=")[0]
    parts["path"], parts["query"] = path, query

    for name, value in record["headers"]:
        name = name.lower()
        if name == "authorization" and value.startswith("Bearer "):
            header, claims = map(decodePart, value[7:].split(".")[:2])
            claims["exp"] = "iat+%d" % (claims.pop("exp") - claims["iat"])
            del claims["iat"]
            parts["token header"] = json.dumps(header, sort_keys=True)
            parts["token claims"] = json.dumps(claims, sort_keys=True)
            continue
        if name == "authorization":
            fields = dict(field.strip().split("=", 1) for field in
                          value.split(" ", 1)[1].split(","))
            parts["S3 algorithm"] = value.split(" ")[0]
            parts["S3 scope"] = fields["Credential"].split("/", 2)[2]
            parts["S3 signed headers"] = fields["SignedHeaders"]
            continue
        if name in ("x-amz-date", "x-amz-security-token",
                    "amz-sdk-invocation-id"):
            value = "(present)"
        parts["header " + name] = value

    if record["body"]:
        for name, value in json.loads(record["body"]).items():
            parts["body " + name] = json.dumps(value)
    if record["chunks"]:
        sizes = record["chunks"]["sizes"]
        parts["chunks"] = "%d, the first of %d bytes" % (len(sizes) - 1,
                                                         sizes[0])
        parts["trailers"] = " ".join(record["chunks"]["trailers"])
    return parts


def compare(ours, theirs, differences):
    """Adds the differences between the first requests of each endpoint."""
    first = [{}, {}]
    for index, records in enumerate((theirs, ours)):
        for record in records:
            first[index].setdefault(record["endpoint"], record)

    for endpoint in sorted(set(first[0]) & set(first[1])):
        a, b = describe(first[0][endpoint]), describe(first[1][endpoint])
        for name in sorted(set(a) | set(b)):
            if a.get(name) != b.get(name):
                differences.setdefault(
                    (endpoint, name), (a.get(name, "-"), b.get(name, "-")))


def run(directory, rcodesign, notarytool):
    setupNamespace(directory)
    forwarder = Forwarder()
    key = os.path.join(directory, "AuthKey.p8")
    publicKey = os.path.join(directory, "public.pem")
    ecKey = subprocess.run(
        ["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout"],
        check=True, stdout=subprocess.PIPE).stdout
    subprocess.run(["openssl", "pkcs8", "-topk8", "-nocrypt", "-out", key],
                   check=True, input=ecKey)
    os.chmod(key, 0o600)
    subprocess.run(["openssl", "pkey", "-in", key, "-pubout", "-out",
                    publicKey], check=True)
    keyFile = os.path.join(directory, "key.json")
    subprocess.run([rcodesign, "encode-app-store-connect-api-key", "-o",
                    keyFile, ISSUER, KEY_ID, key], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   env={"HOME": directory, "PATH": "/usr/bin:/bin"})
    # Large enough for several chunks.
    archive = os.path.join(directory, "Example.zip")
    with zipfile.ZipFile(archive, "w") as z:
        z.writestr("Example.app/Contents/data", os.urandom(200000))

    good = True
    differences = {}
    for number, scenario in enumerate(SCENARIOS):
        name, answers, theirArgs, ourArgs, succeeds = scenario
        print(name)
        results = []
        for label, otherClient, command in (
                ("rcodesign", True,
                 [rcodesign] + theirArgs + ["--api-key-file", keyFile]),
                ("notarytool", False,
                 [notarytool] + ourArgs + ["--key", key, "--key-id", KEY_ID,
                                           "--issuer", ISSUER])):
            command = [archive if a == "{file}" else a for a in command]
            status, output, records, problems = runClient(
                os.path.join(directory, "%d-%s" % (number, label)), forwarder,
                command, answers, otherClient, publicKey)
            results.append(records)
            expected = status == 0 if succeeds else status not in (0, None)
            print("  %-10s exit %s, %s" % (label, status, ", ".join(
                "%s %s" % (r["endpoint"], r["status"]) for r in records)))
            if not expected or problems or not records:
                good = False
                print("  unexpected:")
                for line in (problems + output).splitlines():
                    print("    " + line)
        compare(results[1], results[0], differences)

    print("\nDifferences in the first request of each kind")
    for (endpoint, name), (theirs, ours) in sorted(differences.items()):
        print("  %s, %s\n    rcodesign:  %s\n    notarytool: %s"
              % (endpoint, name, theirs, ours))
    return 0 if good else 1


def main():
    args = sys.argv[1:]
    inside = args[:1] == [INSIDE]
    args = args[inside:]
    keep = args[:1] == ["--keep"]
    args = args[keep:]
    if len(args) not in (1, 2) or args[0].startswith("-"):
        fail("usage: compare-rcodesign.py [--keep] <rcodesign> "
             "[<notarytool>]")
    programs = args + [os.path.join(HERE, "..", "..", "notarytool")][
        len(args) - 1:]
    programs = [os.path.abspath(p) for p in programs]
    for program in programs:
        if not os.access(program, os.X_OK):
            fail("not a program: " + program)

    if not inside:
        for tool in ("unshare", "ip", "openssl"):
            if not shutil.which(tool):
                fail(tool + " is needed")
        if subprocess.run(["unshare", "-rnm", "true"]).returncode != 0:
            fail("cannot make a network namespace; nothing was run")
        os.execvp("unshare", ["unshare", "-rnm", sys.executable, "-I",
                              os.path.abspath(__file__), INSIDE] +
                  (["--keep"] if keep else []) + programs)

    checkIsolation()
    directory = tempfile.mkdtemp(prefix="compare-rcodesign-")
    try:
        status = run(directory, *programs)
    finally:
        if keep:
            print("kept: " + directory)
        else:
            # /etc/hosts of the namespace is a file in the directory.
            subprocess.run(["umount", "/etc/hosts"],
                           stderr=subprocess.DEVNULL)
            shutil.rmtree(directory)
    sys.exit(status)


if __name__ == "__main__":
    main()
