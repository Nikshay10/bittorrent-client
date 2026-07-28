# Mini BitTorrent Client (C)

A from-scratch, download-only BitTorrent client for a single-file torrent.
Built as a backend portfolio project — no external torrent libraries, just
sockets, a hand-written bencode parser, and the wire protocol.

## Status: Milestone 1 — Bencode Decoder ✅

Bencode is the serialization format used by `.torrent` files and by the
tracker/peer protocols. This milestone implements a full decoder/encoder:

- `src/bencode.h` / `src/bencode.c` — parses integers, byte strings, lists,
  and dictionaries; supports round-trip re-encoding back to the exact
  original bytes (needed later to compute `info_hash` correctly)
- `tests/test_bencode.c` — 76 assertions covering all four types, edge
  cases (empty strings/lists, negative numbers, binary bytes), malformed
  input rejection, and round-trip encoding
- `src/main.c` — a demo CLI that reads any bencoded file (including a real
  `.torrent`) and pretty-prints its structure

## Build & run

```
make            # builds build/bt-client
make test       # builds and runs the test suite
make clean      # removes build artifacts
```

```
./build/bt-client testdata/sample.torrent
```

## Coming up

- Milestone 2: parse real `.torrent` file metadata + compute `info_hash`
- Milestone 3: tracker HTTP GET + peer list
- Milestone 4: peer handshake
- Milestone 5: wire protocol messages
- Milestone 6: single piece download + hash verification
- Milestone 7: full multi-peer download (pthreads)
- Milestone 8: polish, progress output, demo

See the full plan for details on each milestone.

## Out of scope

Seeding/uploading, DHT, magnet links, multi-file torrents — noted as
future work rather than implemented.
