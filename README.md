# Mini BitTorrent Client (C)

A from-scratch, download-only BitTorrent client for a single-file torrent.
Built as a backend portfolio project — no external torrent, crypto, or
HTTP libraries, just sockets, a hand-written bencode parser, a
hand-written SHA-1, and the wire protocol.

## Status: Milestone 6 — Single Piece Download ✅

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
  extracts the remote peer's id. (Extended in Milestone 5 to also
  exercise the choke/interest exchange over the same connection.)

### Milestone 5 — Wire Protocol Messages ✅
- `src/netio.h` / `src/netio.c` — the `send`/`recv` loop helpers used
  by both `peer.c` and the new `message.c` (pulled out of `peer.c` as a
  shared module rather than duplicated). Uses `MSG_NOSIGNAL` on sends,
  since writing to a peer that already closed its side of the
  connection is routine in a swarm, not exceptional — without it, an
  unhandled `SIGPIPE` kills the whole process instead of `send()` just
  returning an error (this was actually caught by a unit test failing
  with signal 13 before the fix was in place).
- `src/message.h` / `src/message.c` — length-prefixed message framing:
  - `message_read()` — reads the 4-byte length prefix, handles the
    zero-length keep-alive as a distinct case, reads the id byte and
    payload, and rejects both unrecognized message ids and unreasonably
    large length prefixes (a sanity ceiling against a malformed/hostile
    peer forcing a huge allocation)
  - `message_send()` — builds and sends `choke` / `unchoke` /
    `interested` / `not interested` / `have` / `bitfield` / `request` /
    `piece` / `cancel` / keep-alive
- `src/peer.h` / `src/peer.c` — `peer_conn_t` now carries the four-flag
  choke/interest state machine (`am_choking`, `am_interested`,
  `peer_choking`, `peer_interested`), all starting in the
  choked/not-interested state per the spec. `peer_wait_for_unchoke()`
  sends `interested` and processes incoming messages — updating state
  as `choke`/`unchoke`/`interested`/`not interested` arrive, and
  consuming `have`/`bitfield`/keep-alive without acting on them yet
  (piece availability tracking is Milestone 6/7 territory) — until
  either the peer unchokes us or a message-count limit is reached.
- `tests/test_message.c` — 37 assertions on message framing, using a
  `socketpair()` as a real connected socket pair without needing actual
  TCP: round-trips for every payload-bearing message type, keep-alive,
  rejecting an unrecognized message id, rejecting an oversized length
  prefix, and reading multiple messages in sequence off the same stream
- `tests/test_peer_state.c` — 12 assertions on the choke/interest state
  machine (also via `socketpair()`): unchoke arriving after some
  unrelated noise, giving up after a message-count limit if never
  unchoked, tracking the peer's own `interested` flag, and a hard
  failure when the peer's connection vanishes mid-exchange
- `tests/test_peer_live.c` / `tests/fake_peer.py` extended: the fake
  peer now sends a real `bitfield` and `unchoke` right after the
  handshake, and the C client calls the real `peer_wait_for_unchoke()`
  over the live TCP connection and checks the resulting state

### Milestone 6 — Single Piece Download ✅
- `src/piece.h` / `src/piece.c` — `piece_download()`: requests each
  16 KiB block of a piece in turn from an already-unchoked peer
  (sequential, no pipelining/endgame — that's explicitly out of scope),
  reassembles the blocks into a caller-provided buffer, and verifies
  the result against the piece's expected SHA-1 hash. Refuses to start
  if the peer is currently choking us; treats the peer choking us
  *mid*-download as a hard stop rather than silently hanging; ignores
  a stale or mismatched `piece` message (wrong index/offset/length)
  instead of failing, since a slow/duplicate response from an earlier
  request shouldn't break the download.
- Refactored `peer_wait_for_unchoke()`'s state-update logic out into
  `peer_apply_message_state()` so `piece_download()` can share it
  instead of duplicating the choke/unchoke/interested bookkeeping.
- `tests/test_piece.c` — 16 assertions via `socketpair()`: a full
  two-block download with unrelated messages interleaved (also checks
  the *exact* `request` messages sent, not just the end result), a
  detected hash mismatch, refusing to start while choked, a hard
  failure when the peer chokes mid-download, and correctly ignoring a
  stale block for the wrong piece index before accepting the real one.
- `tests/test_peer_live.c` / `tests/fake_peer.py` extended again: the
  fake peer now actually serves a real two-block (20000-byte) piece in
  response to real `request` messages, and the C client downloads and
  hash-verifies it over the live TCP connection. Building this caught
  a real bug in the test harness itself — the fake peer wasn't reading
  the client's `interested` message before replying, so it later
  misread that leftover message as the first `request` and failed.
  Fixed by having the fake peer actually drain that message first, the
  way a real peer implementation would.

## Build & run

```
make                  # builds build/bt-client and build/bendump
make test             # builds and runs all unit test suites
make test-integration # live loopback round-trip: tracker, handshake, unchoke, piece download
make clean            # removes build artifacts
```

```
./build/bt-client testdata/sample.torrent   # parsed metadata + info_hash
./build/bendump testdata/sample.torrent     # raw bencode structure
```

## Coming up

- Milestone 7: full multi-peer download (pthreads), piece-manager with a shared bitfield, writing completed pieces to the correct file offset
- Milestone 8: polish, progress output, demo

## Out of scope

Seeding/uploading, DHT, magnet links, multi-file torrents, HTTPS
trackers (TLS), IPv6 peers, block pipelining/endgame mode — noted as
future work rather than implemented.
