#!/usr/bin/env python3
#
# A server on 127.0.0.1 in place of Apple's notary service and of Amazon S3,
# written from their documentation. It shares no code with notarytool.
#
# Usage: notary-server.py setup <dir> <openssl>
#          Writes ca.pem, a root, and good.pem, a certificate with its key for
#          all hosts below, into the new directory.
#        notary-server.py serve [--record] [--other-client] <dir> <openssl>
#                         <public key> <key ID> <issuer>
#                         [<endpoint>=<answer>,<answer>...]...
#          Writes the port to <dir>/port when it is ready.
#
# The server is a proxy: a program with https_proxy asks it for a connection
# to a host with CONNECT, and it answers in place of that host. So the program
# uses the real names, but never reaches them. Another host is a problem (see
# below).
#
# Each endpoint gives its answers one after the other, and repeats the last:
#
#   submit   POST /notary/v2/submissions
#   status   GET /notary/v2/submissions/<id>
#   history  GET /notary/v2/submissions
#   logs     GET /notary/v2/submissions/<id>/logs
#   upload   PUT of the file to S3
#   logfile  GET of the log at its signed address
#
# Answers of all endpoints:
#
#   ok           what the documentation shows (the default)
#   <status>     this status, with an error in the documented form
#   429:<n>      with Retry-After: <n>
#   apierror     403 with the error of the App Store Connect API
#   unauthenticated
#                401 with a body in plain text instead of JSON, as users of
#                other clients report it from Apple's server
#   echo         400 with an error that repeats all headers of the request
#   echotext     the same in plain text
#   html         400 with a page in HTML
#   longtext     400 with a long plain text that ends with a request ID
#   lost         closes the connection after the request
#   silent       reads the request and does not answer
#   slow         "ok" after two seconds
#   slow:<status>
#                this status after two seconds
#   redirect     307 to the same path on the host of the log
#   broken       200 with JSON that ends in the middle
#   brokenerror  500 with the start of the JSON of "ok"
#   brokentext   the same after some text
#   notutf8      "ok" with a byte in the last text that is not UTF-8
#   empty        200 with {}
#   huge         200 with an endless body
#
# Of "status": pending, accepted (the same as ok), invalid, rejected, other.
# Of "status" and "history": token:<name> (this attribute has the token of the
# request), key:<name> (it has the secret key of the upload).
# Of "submit": bucket (a bucket with another name), shortkey (credentials of a
# few letters, which are in many other texts).
# Of "logs": http (an address without TLS), other (the answer for another
# submission).
# Of "upload": cut (closes the connection after a part of the file).
# Of "logfile": expired (403 as S3 does for an old address), long (an issue for
# each of 50000 files), zeros (a small text with very many values), other (the
# log of another submission), null (only this value).
#
# <dir>/clock can have a number of seconds to add to the clock of the server.
#
# Every request must name notarytool and its commit in User-Agent.
#
# --other-client is for compare-rcodesign.py, never for the tests of
# notarytool. It accepts what S3 allows and the SDK of Amazon sends: the body
# in the form of aws_chunked.py, the query "x-id=PutObject" and the whole
# address as the target of the request. It also takes any User-Agent.
#
# --record writes each request to <dir>/record.jsonl, one JSON object per
# line, with all headers as they came and, for Apple's host, the body. The
# file has the secrets of the requests.
#
# It writes these files:
#
#   requests.txt  a line for each request: the endpoint and the status
#   problems.txt  what a client must never do, such as a token for the wrong
#                 host or a signature that is not right
#   secrets.txt   the tokens, keys and signed addresses, one per line
#   upload.bin    the file that was uploaded
#   submit.json   the body of the last POST

import base64
import hashlib
import hmac
import json
import os
import re
import secrets
import socket
import ssl
import subprocess
import sys
import threading
import time
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "common", "tests",
                                "scripts"))

import aws_chunked  # noqa: E402
import web  # noqa: E402

API = "appstoreconnect.apple.com"
BUCKET = "notary-submissions-prod"
S3_HOSTS = [BUCKET + ".s3-accelerate.amazonaws.com",
            BUCKET + ".s3.us-west-2.amazonaws.com"]
LOG_HOST = "log.example.com"
HOSTS = [API, LOG_HOST] + S3_HOSTS
ID = "2efe2717-52ef-43a5-96dc-0797e4ca1041"
OTHER_ID = "38ce81cc-0bf7-454b-91ef-3f7395bf297b"
NAME = "OvernightTextEditor_11.6.8.zip"
SUBMISSIONS = "/notary/v2/submissions"
OBJECT = "prod/AROARQRX7CZS3PRF6ZA5L:" + ID
# The body hash of an upload with aws_chunked.py
STREAMING = "STREAMING-UNSIGNED-PAYLOAD-TRAILER"


class Refused(Exception):
    """Ends a request with an error."""

    def __init__(self, status, body):
        super().__init__(body)
        self.status = status
        self.body = body


def decode(text):
    if "=" in text:
        raise ValueError
    return base64.b64decode(text + "=" * (-len(text) % 4), b"-_",
                            validate=True)


def derInteger(data):
    data = data.lstrip(b"\0") or b"\0"
    if data[0] & 0x80:
        data = b"\0" + data
    return b"\x02" + bytes([len(data)]) + data


def error(name, description):
    return {"name": name, "description": description, "labels": []}


def s3Error(code, message):
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<Error><Code>%s</Code>'
            "<Message>%s</Message><RequestId>1</RequestId></Error>"
            % (code, message)).encode()


class Request:
    def __init__(self, connection, host):
        self.connection = connection
        self.host = host
        head = web.readHead(connection)
        lines = head.split("\r\n")
        self.method, self.path, _ = lines[0].split(" ")
        self.target = self.path
        self.query = ""
        self.headers = {}
        # As they came, for --record
        self.fields = []
        self.chunks = None
        for line in lines[1:]:
            if line:
                name, _, value = line.partition(":")
                self.headers[name.lower()] = value.strip()
                self.fields.append((name, value.strip()))


class Server:
    def __init__(self, directory, openssl, publicKey, keyID, issuer, *rules,
                 record=False, otherClient=False):
        self.record = record
        self.otherClient = otherClient
        self.directory = directory
        self.openssl = openssl
        self.publicKey = publicKey
        self.keyID = keyID
        self.issuer = issuer
        self.lock = threading.Lock()
        self.answers = {}
        self.sha256 = None
        self.credentials = None
        self.logQueries = []
        for rule in rules:
            endpoint, _, answers = rule.partition("=")
            self.answers[endpoint] = answers.split(",")
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.context.load_cert_chain(self.getPath("good.pem"))

    # Files

    def getPath(self, name):
        return os.path.join(self.directory, name)

    def append(self, name, line):
        with self.lock, open(self.getPath(name), "a") as f:
            f.write(line + "\n")

    def problem(self, text):
        self.append("problems.txt", text)

    def getTime(self):
        try:
            with open(self.getPath("clock")) as f:
                return time.time() + float(f.read())
        except (OSError, ValueError):
            return time.time()

    # What the client has to do right

    def checkToken(self, request):
        now = self.getTime()
        refused = Refused(401, error("NOT_AUTHORIZED", "invalid token"))
        kind, _, token = request.headers.get("authorization", "").partition(
            " ")
        if kind != "Bearer":
            self.problem("no token")
            raise refused
        self.append("secrets.txt", token)
        request.token = token
        try:
            first, second, signature = token.split(".")
            header = json.loads(decode(first))
            claims = json.loads(decode(second))
            raw = decode(signature)
        except ValueError:
            self.problem("malformed token")
            raise refused

        der = derInteger(raw[:32]) + derInteger(raw[32:])
        with self.lock:
            with open(self.getPath("token.sig"), "wb") as f:
                f.write(b"\x30" + bytes([len(der)]) + der)
            good = len(raw) == 64 and subprocess.run(
                [self.openssl, "dgst", "-sha256", "-verify", self.publicKey,
                 "-signature", self.getPath("token.sig")],
                input=(first + "." + second).encode(),
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL).returncode == 0
        expected = {"aud": "appstoreconnect-v1", "iat": claims.get("iat"),
                    "exp": claims.get("exp")}
        expected.update({"iss": self.issuer} if self.issuer
                        else {"sub": "user"})
        if (not good or claims != expected or
                header != {"alg": "ES256", "kid": self.keyID, "typ": "JWT"}):
            self.problem("wrong token: %s %s, signature %s"
                         % (header, claims, good))
            raise refused
        if not (claims["iat"] <= now + 60 and now < claims["exp"] and
                claims["exp"] <= now + 1200):
            raise refused

    # Signature Version 4, from Amazon's documentation.
    def checkSignature(self, request, payload, digest):
        headers = request.headers
        match = re.fullmatch(
            r"AWS4-HMAC-SHA256 Credential=([^/]+)/(\d{8})/us-west-2/s3/"
            r"aws4_request, ?SignedHeaders=([a-z0-9;-]+), ?"
            r"Signature=([0-9a-f]{64})", headers.get("authorization", ""))
        if not match or not self.credentials:
            self.problem("no S3 signature")
            raise Refused(403, s3Error("AccessDenied", "Access Denied"))
        keyID, date, names, signature = match.groups()
        stamp = headers.get("x-amz-date", "")
        signed = names.split(";")
        needed = {"host"} | {n for n in headers if n.startswith("x-amz-")}
        canonical = "\n".join(
            ["PUT", request.path, request.query] +
            [n + ":" + " ".join(headers[n].split()) for n in signed] +
            ["", names, headers["x-amz-content-sha256"]])
        text = "\n".join(
            ["AWS4-HMAC-SHA256", stamp, date + "/us-west-2/s3/aws4_request",
             hashlib.sha256(canonical.encode()).hexdigest()])
        key = ("AWS4" + self.credentials["awsSecretAccessKey"]).encode()
        for part in (date, "us-west-2", "s3", "aws4_request"):
            key = hmac.new(key, part.encode(), hashlib.sha256).digest()
        wanted = hmac.new(key, text.encode(), hashlib.sha256).hexdigest()
        if (signature != wanted or signed != sorted(signed) or
                not needed <= set(signed) or not stamp.startswith(date) or
                keyID != self.credentials["awsAccessKeyId"] or
                headers.get("x-amz-security-token") !=
                self.credentials["awsSessionToken"]):
            self.problem("wrong S3 signature")
            raise Refused(403, s3Error("SignatureDoesNotMatch", "No match"))
        sent = time.mktime(time.strptime(stamp + " UTC",
                                         "%Y%m%dT%H%M%SZ %Z")) - time.timezone
        if abs(sent - self.getTime()) > 900:
            raise Refused(403, s3Error(
                "RequestTimeTooSkewed", "The difference between the request "
                "time and the current time is too large."))
        if headers["x-amz-content-sha256"] != payload:
            raise Refused(400, s3Error("XAmzContentSHA256Mismatch",
                                       "The hash does not match."))
        if digest != self.sha256:
            self.problem("not the file of the submission")

    # Endpoints: each returns the body for "ok".

    def submit(self, request, answer):
        body = json.loads(self.body)
        with open(self.getPath("submit.json"), "wb") as f:
            f.write(self.body)
        self.sha256 = body["sha256"]
        self.credentials = {
            "awsAccessKeyId": "ASIA" + secrets.token_hex(8).upper(),
            "awsSecretAccessKey": base64.b64encode(
                secrets.token_bytes(30)).decode(),
            "awsSessionToken": base64.b64encode(
                secrets.token_bytes(200)).decode()}
        for value in self.credentials.values():
            self.append("secrets.txt", value)
        attributes = dict(self.credentials, object=OBJECT, bucket=BUCKET)
        if answer == "bucket":
            attributes["bucket"] = "EXAMPLE-BUCKET"
        if answer == "shortkey":
            attributes["awsSecretAccessKey"] = "e"
        return {"data": {"attributes": attributes, "id": ID,
                         "type": "newSubmissions"}, "meta": {}}

    def getSubmission(self, status, identifier=ID, name=NAME):
        return {"attributes": {"createdDate": "2022-06-08T01:38:09.498Z",
                               "name": name, "status": status},
                "id": identifier, "type": "submissions"}

    def status(self, request, answer):
        status = {"pending": "In Progress", "invalid": "Invalid",
                  "rejected": "Rejected", "other": "Resting"}.get(
                      answer, "Accepted")
        submission = self.getSubmission(status)
        self.addSecret(request, answer, submission)
        return {"data": submission, "meta": {}}

    def addSecret(self, request, answer, submission):
        kind, _, name = answer.partition(":")
        if kind in ("token", "key"):
            submission["attributes"][name] = "a " + (
                request.token if kind == "token"
                else self.credentials["awsSecretAccessKey"])

    def history(self, request, answer):
        first = self.getSubmission("Accepted")
        self.addSecret(request, answer, first)
        return {"data": [
            first,
            self.getSubmission("Invalid", OTHER_ID,
                               "caf\u00e9 \u001b[31m\uffff.zip")], "meta": {}}

    def logs(self, request, answer):
        query = "X-Amz-Signature=" + secrets.token_hex(32)
        self.logQueries.append(query)
        self.append("secrets.txt", query)
        return {"data": {"attributes": {
            "developerLogUrl": "%s://%s/a%%20b/log.json?%s" % (
                "http" if answer == "http" else "https", LOG_HOST, query)},
                         "id": OTHER_ID if answer == "other" else ID,
                         "type": "submissionsLog"}, "meta": {}}

    def logfile(self, request, answer):
        if (not self.logQueries or
                request.path != "/a%20b/log.json?" + self.logQueries[-1]):
            self.problem("not the last address of the log")
        if answer == "expired":
            raise Refused(403, s3Error("AccessDenied",
                                       "Request has expired"))
        if answer == "null":
            return b"null"
        identifier = OTHER_ID if answer == "other" else ID
        issues = b""
        if answer == "long":
            issues = b"".join(
                b'{"severity": "warning", "code": null, "path": "a.zip/%d", '
                b'"message": "The signature is old.", "docUrl": null, '
                b'"architecture": "arm64"}, ' % i for i in range(50000))
        if answer == "zeros":
            issues = b"0," * 3000000
        return (b'{"logFormatVersion": 1, "jobId": "' + identifier.encode() +
                b'", "status": "Invalid", "issues": [' + issues +
                b'{"severity": "error", '
                b'"path": "a/\xc3\xa9", "code": null}]}')

    def getEndpoint(self, request):
        if self.otherClient:
            absolute = "https://" + request.host
            if request.path.startswith(absolute):
                request.path = request.path[len(absolute):]
            if (request.host in S3_HOSTS and
                    request.path.endswith("?x-id=PutObject")):
                request.path, request.query = request.path.split("?")
        path = request.path
        if request.host == LOG_HOST:
            return "logfile" if request.method == "GET" else None
        if request.host in S3_HOSTS:
            wanted = "/" + urllib.parse.quote(OBJECT)
            return ("upload" if request.method == "PUT" and path == wanted
                    else None)
        if path == SUBMISSIONS:
            return {"GET": "history", "POST": "submit"}.get(request.method)
        if request.method == "GET" and path.lower() == SUBMISSIONS + "/" + ID:
            return "status"
        if (request.method == "GET" and
                path.lower() == SUBMISSIONS + "/" + ID + "/logs"):
            return "logs"
        return None

    # Requests

    def upload(self, request, answer):
        if (self.otherClient and
                request.headers.get("x-amz-content-sha256") == STREAMING):
            return self.uploadChunked(request)
        size = web.getLength("\r\n".join(
            "%s: %s" % item for item in request.headers.items()))
        if answer == "cut":
            web.readBody(request.connection, size // 2)
            raise EOFError
        digest, body = web.readBody(request.connection, size, keep=True)
        self.checkSignature(request, digest, digest)
        with open(self.getPath("upload.bin"), "wb") as f:
            f.write(body)
        return b""

    def uploadChunked(self, request):
        try:
            body, sizes, trailers = aws_chunked.decode(
                request.connection.recv,
                int(request.headers["x-amz-decoded-content-length"]))
        except (KeyError, ValueError) as failure:
            self.problem("wrong chunked body: %s" % failure)
            raise Refused(400, s3Error("InvalidRequest", "Wrong body"))
        request.chunks = {"sizes": sizes, "trailers": trailers}
        self.checkSignature(request, STREAMING,
                            hashlib.sha256(body).hexdigest())
        with open(self.getPath("upload.bin"), "wb") as f:
            f.write(body)
        return b""

    def handleRequest(self, connection, host):
        request = Request(connection, host)
        headers = request.headers
        if headers.get("host") != host:
            self.problem("Host: %s for %s" % (headers.get("host"), host))
        endpoint = self.getEndpoint(request)
        if not endpoint:
            self.problem("unexpected: %s https://%s%s"
                         % (request.method, host, request.path))
            return
        names = " ".join(headers)
        if not self.otherClient and not re.fullmatch(
                r"notarytool/([0-9a-f]{8}|unknown)",
                headers.get("user-agent", "")):
            self.problem("User-Agent: %s for %s"
                         % (headers.get("user-agent"), host))
        if host != API and "Bearer" in headers.get("authorization", ""):
            self.problem("token for " + host)
        if host not in S3_HOSTS and "x-amz-" in names:
            self.problem("keys of S3 for " + host)
        if host == LOG_HOST and "authorization" in headers:
            self.problem("login for the log")

        self.body = b""
        answers = self.answers.get(endpoint, ["ok"])
        answer = answers.pop(0) if len(answers) > 1 else answers[0]
        extra = {}
        try:
            if endpoint != "upload":
                _, self.body = web.readBody(
                    connection, int(headers.get("content-length", 0)),
                    keep=True)
            if host == API:
                self.checkToken(request)
            if endpoint != "upload" or answer in ("ok", "slow", "cut"):
                body = getattr(self, endpoint)(request, answer)
            else:
                body = b""
                web.readBody(connection, int(headers["content-length"]))
            status, body, extra = self.apply(request, answer, body)
        except Refused as refused:
            status, body = refused.status, refused.body
        if self.record:
            self.append("record.jsonl", json.dumps({
                "endpoint": endpoint, "host": host, "method": request.method,
                "target": request.target, "headers": request.fields,
                "body": self.body.decode("latin-1") if host == API else None,
                "chunks": request.chunks, "status": status}))
        if status is None:
            self.append("requests.txt", endpoint + " " + answer)
            return
        self.append("requests.txt", "%s %d" % (endpoint, status))
        self.respond(connection, status, body, extra)

    def apply(self, request, answer, body):
        code, _, argument = answer.partition(":")
        if answer == "lost":
            return None, None, None
        if answer == "silent":
            time.sleep(120)
            return None, None, None
        if code == "slow":
            time.sleep(2)
            if argument:
                code, argument = argument, ""
        if code.isdigit():
            isAPI = request.host == API
            return (int(code),
                    error("ERROR_" + code, "Text of the server.") if isAPI
                    else s3Error("Error" + code, "Text of the server."),
                    {"Retry-After": argument} if argument else {})
        if answer == "apierror":
            return 403, {"errors": [{
                "status": "403", "code": "FORBIDDEN_ERROR",
                "title": "This request is forbidden for security reasons",
                "detail": "The API key in use does not allow this request"}]
            }, {}
        if answer == "unauthenticated":
            return 401, (b"Unauthenticated\n\n    Request ID: "
                         b"ABCDEFGHIJKLMNOPQRSTUVWXYZ.0.0\n"), {}
        if answer == "echo":
            text = "; ".join("%s=%s" % i for i in request.headers.items())
            return 400, (error("ECHO", text) if request.host == API
                         else s3Error("Echo", text)), {}
        if answer == "echotext":
            return 400, "\n".join(
                "%s=%s" % i for i in request.headers.items()).encode(), {}
        if answer == "html":
            return 400, (b"<!DOCTYPE html>\n<html><body>Request ID: 1</body>"
                         b"</html>\n"), {}
        if answer == "longtext":
            return 400, (b"Refused\t\x1b[31m\r\n" + b"word " * 200 +
                         b"\nRequest ID: LONG123.0.0\n"), {}
        if answer == "redirect":
            return 307, b"", {"Location": "https://%s%s"
                                          % (LOG_HOST, request.path)}
        if answer == "broken":
            return 200, b'{"data": {"id": "', {}
        if answer in ("brokenerror", "brokentext"):
            text = b"Bad gateway: " if answer == "brokentext" else b""
            return 500, text + json.dumps(body).encode()[:-20], {}
        if answer == "notutf8":
            if not isinstance(body, bytes):
                body = json.dumps(body).encode()
            start, end = body.rsplit(b'"', 1)
            return 200, start + b'\xff"' + end, {}
        if answer == "empty":
            return 200, {}, {}
        if answer == "huge":
            return 200, None, {}
        return 200, body, {}

    def respond(self, connection, status, body, extra):
        head = "HTTP/1.1 %d Status\r\nDate: %s\r\n" % (
            status, time.strftime("%a, %d %b %Y %H:%M:%S GMT",
                                  time.gmtime(self.getTime())))
        for item in extra.items():
            head += "%s: %s\r\n" % item
        if body is None:
            connection.sendall((head + "\r\n").encode())
            while True:
                connection.sendall(b" " * 65536)
        if not isinstance(body, bytes):
            body = json.dumps(body).encode()
        connection.sendall((head + "Content-Length: %d\r\n\r\n"
                            % len(body)).encode() + body)

    def handle(self, raw):
        with raw:
            raw.settimeout(60)
            try:
                line = web.readHead(raw).split("\r\n")[0].split(" ")
                host, _, port = line[1].rpartition(":")
                if line[0] != "CONNECT" or port != "443" or host not in HOSTS:
                    self.problem("not a known host: " + " ".join(line))
                    raw.sendall(b"HTTP/1.1 403 Forbidden\r\n\r\n")
                    return
                raw.sendall(b"HTTP/1.1 200 Connected\r\n\r\n")
                with self.context.wrap_socket(raw, server_side=True) as tls:
                    self.handleRequest(tls, host)
            except (EOFError, OSError):
                pass
            except Exception as failure:
                self.problem("error of the server: " + repr(failure))

    def run(self):
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen(16)
        with open(self.getPath("port.tmp"), "w") as f:
            f.write("%d\n" % listener.getsockname()[1])
        os.rename(self.getPath("port.tmp"), self.getPath("port"))

        while True:
            raw, _ = listener.accept()
            threading.Thread(target=self.handle, args=(raw,),
                             daemon=True).start()


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "setup":
        web.setup(sys.argv[2], sys.argv[3], {"good": HOSTS})
    elif len(sys.argv) >= 7 and sys.argv[1] == "serve":
        args = sys.argv[2:]
        options = {}
        while args[0].startswith("--"):
            options[{"--record": "record",
                     "--other-client": "otherClient"}[args.pop(0)]] = True
        Server(*args, **options).run()
    else:
        sys.exit("usage: notary-server.py setup <dir> <openssl>\n"
                 "       notary-server.py serve [--record] [--other-client] "
                 "<dir> <openssl> <public key> <key ID> <issuer> "
                 "[<endpoint>=<answer>,...]...")


if __name__ == "__main__":
    main()
