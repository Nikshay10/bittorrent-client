#!/usr/bin/env bash
# Real end-to-end integration test for tracker.c: starts a fake tracker
# server over loopback and runs the actual C socket/HTTP client against
# it -- not a mock. Requires loopback networking, which is not always
# available in every sandbox/CI environment; the regular `make test`
# suite does not depend on this.
set -euo pipefail

cd "$(dirname "$0")/.."

PORT=39217

python3 tests/fake_tracker.py "$PORT" &
SERVER_PID=$!

# give the server a moment to bind and start listening
sleep 0.3

set +e
./build/test_tracker_live "$PORT"
CLIENT_STATUS=$?
set -e

wait "$SERVER_PID" 2>/dev/null || true

exit $CLIENT_STATUS
