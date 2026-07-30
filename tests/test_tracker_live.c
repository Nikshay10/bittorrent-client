#include "../src/tracker.h"
#include "../src/torrent.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Unlike test_tracker.c (which tests parsing logic against crafted
 * bytes, no sockets involved), this program exercises the *actual*
 * socket code in tracker_announce(): DNS/connect, sending a real HTTP
 * GET, reading a real response, and parsing it. It's meant to be run
 * against tests/fake_tracker.py over loopback -- see
 * tests/run_tracker_integration_test.sh, which drives both sides.
 *
 * Usage: test_tracker_live <port>
 */
int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        return 1;
    }
    int port = atoi(argv[1]);

    char announce_url[128];
    snprintf(announce_url, sizeof(announce_url), "http://127.0.0.1:%d/announce", port);

    torrent_t t;
    memset(&t, 0, sizeof(t));
    t.announce = announce_url;
    for (int i = 0; i < INFO_HASH_LEN; i++) t.info_hash[i] = (unsigned char)i;
    t.length = 12345;

    unsigned char peer_id[PEER_ID_LEN];
    memset(peer_id, 'C', sizeof(peer_id));

    const char *err = NULL;
    tracker_response_t *r = tracker_announce(&t, peer_id, 6969, &err);

    if (!r) {
        fprintf(stderr, "tracker_announce failed: %s\n", err ? err : "unknown error");
        return 1;
    }

    printf("interval:   %lld\n", r->interval);
    printf("peer_count: %zu\n", r->peer_count);

    int ok = 1;
    if (r->peer_count != 2) {
        fprintf(stderr, "FAIL: expected 2 peers, got %zu\n", r->peer_count);
        ok = 0;
    } else {
        if (!(r->peers[0].ip[0] == 127 && r->peers[0].ip[1] == 0 &&
              r->peers[0].ip[2] == 0 && r->peers[0].ip[3] == 1 &&
              r->peers[0].port == 6881)) {
            fprintf(stderr, "FAIL: peer 0 mismatch: %d.%d.%d.%d:%u\n",
                    r->peers[0].ip[0], r->peers[0].ip[1],
                    r->peers[0].ip[2], r->peers[0].ip[3], r->peers[0].port);
            ok = 0;
        }
        if (!(r->peers[1].ip[0] == 127 && r->peers[1].ip[1] == 0 &&
              r->peers[1].ip[2] == 0 && r->peers[1].ip[3] == 2 &&
              r->peers[1].port == 6882)) {
            fprintf(stderr, "FAIL: peer 1 mismatch: %d.%d.%d.%d:%u\n",
                    r->peers[1].ip[0], r->peers[1].ip[1],
                    r->peers[1].ip[2], r->peers[1].ip[3], r->peers[1].port);
            ok = 0;
        }
    }
    if (r->interval != 1800) {
        fprintf(stderr, "FAIL: expected interval 1800, got %lld\n", r->interval);
        ok = 0;
    }

    tracker_response_free(r);

    if (ok) {
        printf("PASS: live tracker_announce() round trip matched expected peers\n");
    }
    return ok ? 0 : 1;
}
