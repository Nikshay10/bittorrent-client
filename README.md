# Mini BitTorrent Client (C)

A from-scratch, download-only BitTorrent client for a single-file torrent.
Built as a backend portfolio project — no external torrent, crypto, or
HTTP libraries, just sockets, a hand-written bencode parser, a
hand-written SHA-1, and the wire protocol.

## Status: Milestone 4 — Peer Handshake ✅

### Milestone 1 — Bencode Decoder ✅
- `src/bencode.h` / `src/bencode.c` — parses integers, byte strings, lists,
  and dictionaries; round-trips back to the exact original bytes
- `tests/test_bencode.c` — 76 assertions

### Milestone 2 — Torrent File Parsing ✅
- `src/sha1.h` / `src/sha1.c` — a self-contained SHA-1 (FIPS 180-1)
  implementation, verified against standard test vectors, since the
  client has no external crypto dependency
- `src/torrent.h` / `src/torrent.c` — loads a `.torrent` file and extracts
  `announce`, `name`, `length`, `piece length`, and the concatenated
  piece hashes; computes `info_hash` as the SHA-1 of the **exact original
  bencoded bytes** of the `info` dict (not a re-serialization of the
  parsed fields — see the comment in `torrent_load()` for why that
  distinction matters)
- Rejects multi-file torrents (`info.files` present) and any torrent
  missing a required field, with a specific error message
- `tests/test_sha1.c` — 7 assertions against known SHA-1 vectors, plus
  block-boundary and incremental-vs-one-shot checks
- `tests/test_torrent.c` — 16 assertions against a fixture torrent whose
  expected `info_hash` was computed independently in Python (not by this
  codebase), so the test catches real bugs rather than just checking
  that parsing doesn't crash
- `src/main.c` — now loads a real `.torrent` file and prints its metadata
  and `info_hash`
- `tools/bendump.c` — the old Milestone 1 raw-bencode dump utility,
  kept as a standalone debug tool for inspecting arbitrary bencoded files

### Milestone 3 — Tracker Communication ✅
- `src/tracker.h` / `src/tracker.c` — an HTTP client built directly on
  raw TCP sockets (`getaddrinfo`/`socket`/`connect`/`send`/`recv`), with
  no `libcurl` or other HTTP library dependency
  - `url_encode_bytes()` — percent-encodes `info_hash`/`peer_id`, which
    are raw 20-byte binary values, not text
  - `tracker_build_announce_url()` — builds the GET URL with all
    required query params (`info_hash`, `peer_id`, `port`, `uploaded`,
    `downloaded`, `left`, `compact=1`); correctly appends to an
    announce URL that already has its own query string (some trackers
    embed a passkey this way)
  - `tracker_parse_response()` — parses the bencoded tracker reply into
    a peer list, handling the compact format (6 bytes per peer: 4-byte
    IP + 2-byte port) and surfacing an explicit `failure reason` if the
    tracker sends one; non-compact (list-of-dicts) peer lists are
    detected and rejected as out of scope
  - `tracker_announce()` — ties it together: build URL → connect →
    send GET → read until the tracker closes the connection → split
    HTTP headers from body → parse; only plain `http://` is supported
    (no TLS)
- `tests/test_tracker.c` — 35 assertions covering URL encoding, URL
  building (including the existing-query-string case), and response
  parsing (success, failure reason, missing/malformed/non-compact
  peers, empty peer list)
- `tests/test_tracker_live.c` + `tests/fake_tracker.py` +
  `tests/run_tracker_integration_test.sh` — a genuine end-to-end
  integration test: a small Python server plays a fake tracker over
  loopback, and the *actual* `tracker_announce()` socket code connects
  to it, sends a real HTTP GET, and parses a real HTTP response back
  into the expected peer list.

### Milestone 4 — Peer Handshake ✅
- `src/peer.h` / `src/peer.c`:
  - `handshake_build()` / `handshake_parse()` — construct and validate
    the 68-byte wire-protocol handshake (`pstrlen` + `"BitTorrent
    protocol"` + 8 reserved bytes + `info_hash` + `peer_id`); rejects a
    wrong `pstrlen`, a corrupted protocol string, or an `info_hash`
    that doesn't match ours (meaning the peer is serving a different
    torrent)
  - `peer_connect_and_handshake()` — connects to a peer and performs
    the full exchange. Uses a **non-blocking connect with a
    `select()`-based timeout** rather than a plain blocking `connect()`:
    tracker peer lists routinely include dead or unreachable peers, and
    a blocking connect can hang for minutes on those. Also sets
    `SO_RCVTIMEO`/`SO_SNDTIMEO` so a peer that goes silent mid-handshake
    doesn't hang the client either.
- `tests/test_peer.c` — 14 assertions on the handshake byte layout and
  validation logic (round-trip, wrong `pstrlen`, corrupted protocol
  string, mismatched `info_hash`)
- `tests/test_peer_live.c` + `tests/fake_peer.py` +
  `tests/run_peer_integration_test.sh` — a real end-to-end test: a
  small Python peer accepts a connection over loopback, and the
  *actual* `peer_connect_and_handshake()` socket code connects to it,
  sends a real handshake, reads a real one back, and correctly
  extracts the remote peer's id.

## Build & run

```
make                  # builds build/bt-client and build/bendump
make test             # builds and runs all unit test suites
make test-integration # live loopback round-trip tests (tracker + peer)
make clean            # removes build artifacts
```

```
./build/bt-client testdata/sample.torrent   # parsed metadata + info_hash
./build/bendump testdata/sample.torrent     # raw bencode structure
```

## Coming up

- Milestone 5: wire protocol messages (choke/unchoke/interested/have/bitfield/request/piece)
- Milestone 6: single piece download + hash verification
- Milestone 7: full multi-peer download (pthreads)
- Milestone 8: polish, progress output, demo

## Out of scope

Seeding/uploading, DHT, magnet links, multi-file torrents, HTTPS
trackers (TLS), IPv6 peers — noted as future work rather than
implemented.
