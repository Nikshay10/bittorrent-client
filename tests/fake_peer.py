#!/usr/bin/env python3
"""A minimal one-shot fake peer for integration-testing peer.c against a
real handshake exchange over loopback. Accepts exactly one connection,
reads a 68-byte handshake, validates its shape, and sends back a valid
handshake of its own with a known peer_id -- then exits.
"""
import socket
import sys

PORT = int(sys.argv[1])
# Same info_hash the C integration test uses (0..19), so the handshake
# validates on both sides.
INFO_HASH = bytes(range(20))
FAKE_PEER_ID = b"-FAKE01-0123456789ab"  # exactly 20 bytes
assert len(FAKE_PEER_ID) == 20

PSTR = b"BitTorrent protocol"

srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(('127.0.0.1', PORT))
srv.listen(1)
print(f"fake_peer: listening on 127.0.0.1:{PORT}", file=sys.stderr)

conn, _addr = srv.accept()

# read exactly 68 bytes for the incoming handshake
data = b""
while len(data) < 68:
    chunk = conn.recv(68 - len(data))
    if not chunk:
        break
    data += chunk

print(f"fake_peer: received {len(data)}-byte handshake", file=sys.stderr)

ok = (
    len(data) == 68
    and data[0] == 19
    and data[1:20] == PSTR
    and data[28:48] == INFO_HASH
)
print(f"fake_peer: handshake valid = {ok}", file=sys.stderr)

# reply with our own valid handshake regardless, so the C client can
# exercise its parse path; the *test* is what matters, not this script
reply = bytes([19]) + PSTR + (b"\x00" * 8) + INFO_HASH + FAKE_PEER_ID
conn.sendall(reply)


def recv_exact(sock, n):
    data = b""
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk:
            raise ConnectionError("peer closed early")
        data += chunk
    return data


def read_message(sock):
    length = int.from_bytes(recv_exact(sock, 4), "big")
    if length == 0:
        return None, b""
    msg_id = recv_exact(sock, 1)[0]
    payload = recv_exact(sock, length - 1) if length > 1 else b""
    return msg_id, payload


def bencode_message(msg_id, payload=b""):
    length = 1 + len(payload)
    return length.to_bytes(4, "big") + bytes([msg_id]) + payload


# The client sends 'interested' right after the handshake (as part of
# peer_wait_for_unchoke) -- read it off the wire before replying, same
# as a real peer would, so it doesn't get mistaken for a later message.
client_msg_id, _ = read_message(conn)
print(f"fake_peer: received client message id={client_msg_id} (expect 2=interested)",
      file=sys.stderr)

bitfield_msg = bencode_message(5, b"\xC0")  # id 5 = bitfield
unchoke_msg = bencode_message(1)            # id 1 = unchoke, no payload

conn.sendall(bitfield_msg)
conn.sendall(unchoke_msg)

# Milestone 6: serve an actual two-block piece in response to real
# 'request' messages, so the C client's piece_download() can be
# exercised over a real TCP connection end to end.
PIECE_LEN = 20000  # two blocks: 16384 + 3616
piece_data = bytes([(i * 37 + 11) & 0xFF for i in range(PIECE_LEN)])

for _ in range(2):  # two blocks expected
    msg_id, payload = read_message(conn)
    assert msg_id == 6, f"fake_peer: expected request(6), got {msg_id}"
    index = int.from_bytes(payload[0:4], "big")
    begin = int.from_bytes(payload[4:8], "big")
    length = int.from_bytes(payload[8:12], "big")
    print(f"fake_peer: got request index={index} begin={begin} length={length}",
          file=sys.stderr)
    block = piece_data[begin:begin + length]
    piece_payload = index.to_bytes(4, "big") + begin.to_bytes(4, "big") + block
    conn.sendall(bencode_message(7, piece_payload))  # id 7 = piece

# give the client a moment to read before we tear the connection down
import time
time.sleep(0.2)

conn.close()
srv.close()
print("fake_peer: done", file=sys.stderr)
