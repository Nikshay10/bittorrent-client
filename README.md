# Mini BitTorrent Client (C)

A from-scratch, download-only BitTorrent client for a single-file torrent.
Built as a backend portfolio project. No external torrent, crypto, or HTTP
libraries — just sockets, a hand-written bencode parser, a hand-written
SHA-1, and the wire protocol.

## What it does

Given a `.torrent` file, the client:

1. Parses the bencoded torrent metadata and computes the `info_hash`
2. Announces to the tracker over a hand-rolled HTTP client (raw TCP
   sockets, no libcurl) and gets back a peer list
3. Connects to multiple peers concurrently, one thread per peer, and
   performs the wire-protocol handshake and choke/unchoke exchange with
   each
4. Downloads pieces in parallel across peers, verifying each one against
   its SHA-1 hash and writing it directly to the correct offset in the
   output file
5. Shows a live progress bar and prints a summary (size, time, average
   speed) when done

## Build & run

```
make                  # builds build/bt-client and build/bendump
make test             # builds and runs all unit test suites
make test-integration # live loopback round-trip: tracker, handshake, unchoke, piece download
make clean            # removes build artifacts
```

```
./build/bt-client testdata/sample.torrent   # download using the sample tracker/peers
./build/bendump testdata/sample.torrent     # raw bencode structure
```

Run `./build/bt-client --help` for the full option list (`-o/--output`,
`-p/--port`, `-q/--quiet`).

## Out of scope

Seeding/uploading, DHT, magnet links, multi-file torrents, HTTPS
trackers (TLS), IPv6 peers, and block pipelining/endgame mode.
