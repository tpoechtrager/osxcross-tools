# The HTTPS servers of the optlib-curl TLS selftest: one port per certificate on 127.0.0.1. Arguments: the port file,
# then pairs of certificate and key. The port numbers are written to the port file, one line, in the order of the pairs.
import os
import socket
import ssl
import sys
import threading

def serve(sock, context):
    while True:
        conn, _ = sock.accept()
        try:
            with context.wrap_socket(conn, server_side=True) as tls:
                tls.recv(4096)
                tls.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\nConnection: close\r\n\r\nhello tls\n")
        except OSError:
            pass  # the client refuses the certificate

socks = []
for cert, key in zip(sys.argv[2::2], sys.argv[3::2]):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    sock = socket.create_server(("127.0.0.1", 0))
    socks.append(sock)
    threading.Thread(target=serve, args=(sock, context), daemon=True).start()
with open(sys.argv[1] + ".tmp", "w") as f:
    f.write(" ".join(str(s.getsockname()[1]) for s in socks) + "\n")
os.rename(sys.argv[1] + ".tmp", sys.argv[1])
threading.Event().wait(600)
