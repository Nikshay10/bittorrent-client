#!/usr/bin/env python3
"""A minimal one-shot fake tracker for integration-testing tracker.c
against a real HTTP round trip over loopback. Accepts exactly one
connection, ignores the request (any path/query), and replies with a
fixed bencoded compact-peers response, then exits.
"""
import socket
import sys

PORT = int(sys.argv[1])

def peer_bytes(ip, port):
    parts = [int(x) for x in ip.split('.')]
    return bytes(parts) + port.to_bytes(2, 'big')

peers = peer_bytes('127.0.0.1', 6881) + peer_bytes('127.0.0.2', 6882)
body = b'd8:intervali1800e5:peers' + str(len(peers)).encode() + b':' + peers + b'e'

response = (
    b"HTTP/1.1 200 OK\r\n"
    b"Content-Type: text/plain\r\n"
    b"Content-Length: " + str(len(body)).encode() + b"\r\n"
    b"Connection: close\r\n"
    b"\r\n" + body
)

srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(('127.0.0.1', PORT))
srv.listen(1)
print(f"fake_tracker: listening on 127.0.0.1:{PORT}", file=sys.stderr)

conn, _addr = srv.accept()
request = conn.recv(4096)
print(f"fake_tracker: received {len(request)} bytes", file=sys.stderr)
conn.sendall(response)
conn.close()
srv.close()
print("fake_tracker: done", file=sys.stderr)
