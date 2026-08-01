#include "../src/peer.h"
#include "../src/torrent.h"
#include "../src/tracker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Exercises the *actual* socket code in peer_connect_and_handshake():
 * a real non-blocking connect, a real handshake sent over the wire, and
 * a real handshake read back and parsed. Meant to run against
 * tests/fake_peer.py over loopback -- see
 * tests/run_peer_integration_test.sh, which drives both sides.
 *
 * Usage: test_peer_live <port>
 */
int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        return 1;
    }
    int port_num = atoi(argv[1]);

    unsigned char info_hash[INFO_HASH_LEN];
    for (int i = 0; i < INFO_HASH_LEN; i++) info_hash[i] = (unsigned char)i;

    unsigned char my_peer_id[PEER_ID_LEN];
    memcpy(my_peer_id, "-MB0001-000000000000", PEER_ID_LEN);

    peer_t p;
    p.ip[0] = 127;
    p.ip[1] = 0;
    p.ip[2] = 0;
    p.ip[3] = 1;
    p.port = (uint16_t)port_num;

    const char *err = NULL;
    peer_conn_t *conn = peer_connect_and_handshake(&p, info_hash, my_peer_id, &err);

    if (!conn) {
        fprintf(stderr, "peer_connect_and_handshake failed: %s\n", err ? err : "unknown error");
        return 1;
    }

    const unsigned char expected_peer_id[PEER_ID_LEN] = "-FAKE01-0123456789ab";
    int ok = 1;
    if (memcmp(conn->peer_id, expected_peer_id, PEER_ID_LEN) != 0) {
        fprintf(stderr, "FAIL: remote peer_id mismatch: got '%.20s'\n", conn->peer_id);
        ok = 0;
    }
    if (conn->fd < 0) {
        fprintf(stderr, "FAIL: connection fd should be valid\n");
        ok = 0;
    }

    printf("remote peer_id: %.20s\n", conn->peer_id);

    /* Milestone 5: exercise the choke/interest state machine over the
     * same real TCP connection. The fake peer sends a bitfield then an
     * unchoke right after the handshake. */
    const char *wait_err = NULL;
    int unchoked = peer_wait_for_unchoke(conn, 10, &wait_err);
    if (!unchoked) {
        fprintf(stderr, "FAIL: peer_wait_for_unchoke did not unchoke: %s\n",
                wait_err ? wait_err : "gave up without unchoke");
        ok = 0;
    } else {
        printf("unchoked: yes (am_interested=%d, peer_choking=%d)\n",
               conn->am_interested, conn->peer_choking);
        if (!conn->am_interested || conn->peer_choking) {
            fprintf(stderr, "FAIL: state flags inconsistent after unchoke\n");
            ok = 0;
        }
    }

    peer_conn_close(conn);

    if (ok) {
        printf("PASS: live peer_connect_and_handshake() + peer_wait_for_unchoke() "
               "round trip matched expected peer_id and unchoke state\n");
    }
    return ok ? 0 : 1;
}
