#include "../src/peer.h"
#include "../src/torrent.h"
#include "../src/tracker.h"
#include "../src/piece.h"
#include "../src/sha1.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Exercises the *actual* socket code in peer.c/piece.c against a real
 * fake peer over loopback (tests/fake_peer.py): a real non-blocking
 * connect, a real handshake, the choke/interest exchange, and finally
 * downloading and verifying a real two-block piece. See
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

        /* Milestone 6: download a real 20000-byte (two-block) piece
         * from the fake peer over this same live TCP connection, and
         * verify both the reconstructed bytes and the hash check. */
        const size_t piece_len = 20000;
        unsigned char *expected_data = malloc(piece_len);
        for (size_t i = 0; i < piece_len; i++) {
            expected_data[i] = (unsigned char)((i * 37 + 11) & 0xFF);
        }
        unsigned char expected_hash[20];
        sha1_hash(expected_data, piece_len, expected_hash);

        unsigned char *piece_buf = malloc(piece_len);
        const char *piece_err = NULL;
        int piece_ok = piece_download(conn, 0, (uint32_t)piece_len, expected_hash,
                                       piece_buf, &piece_err);

        if (!piece_ok) {
            fprintf(stderr, "FAIL: piece_download failed: %s\n",
                    piece_err ? piece_err : "unknown error");
            ok = 0;
        } else if (memcmp(piece_buf, expected_data, piece_len) != 0) {
            fprintf(stderr, "FAIL: downloaded piece content does not match expected pattern\n");
            ok = 0;
        } else {
            printf("piece_download: verified %zu bytes, hash matched\n", piece_len);
        }

        free(expected_data);
        free(piece_buf);
    }

    peer_conn_close(conn);

    if (ok) {
        printf("PASS: live handshake + unchoke + piece_download round trip "
               "matched expected peer_id, unchoke state, and piece content\n");
    }
    return ok ? 0 : 1;
}
