# Mini BitTorrent Client (C)

A from-scratch, download-only BitTorrent client for a single-file torrent.
Built as a backend portfolio project — no external torrent or crypto
libraries, just sockets, a hand-written bencode parser, a hand-written
SHA-1, and the wire protocol.

## Status: Milestone 2 — Torrent File Parsing ✅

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

## Build & run

```
make            # builds build/bt-client and build/bendump
make test       # builds and runs all three test suites
make clean      # removes build artifacts
```

```
./build/bt-client testdata/sample.torrent   # parsed metadata + info_hash
./build/bendump testdata/sample.torrent     # raw bencode structure
```

## Coming up

- Milestone 3: tracker HTTP GET + peer list
- Milestone 4: peer handshake
- Milestone 5: wire protocol messages
- Milestone 6: single piece download + hash verification
- Milestone 7: full multi-peer download (pthreads)
- Milestone 8: polish, progress output, demo

## Out of scope

Seeding/uploading, DHT, magnet links, multi-file torrents — noted as
future work rather than implemented.
