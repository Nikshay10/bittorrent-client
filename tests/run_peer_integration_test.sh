#!/usr/bin/env bash
# Real end-to-end integration test for peer.c: starts a fake peer server
# over loopback and runs the actual C socket/handshake client against it
# -- not a mock. Requires loopback networking, which is not always
# available in every sandbox/CI environment; the regular `make test`
# suite does not depend on this.
set -euo pipefail

cd "$(dirname "$0")/.."

PORT=39218

python3 tests/fake_peer.py "$PORT" &
SERVER_PID=$!

sleep 0.3

set +e
./build/test_peer_live "$PORT"
CLIENT_STATUS=$?
set -e

wait "$SERVER_PID" 2>/dev/null || true

exit $CLIENT_STATUS
