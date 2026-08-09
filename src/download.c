#include "download.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "peer.h"
#include "piece.h"
#include "piecemgr.h"

/* How many non-unchoke messages a worker will read while waiting to be
 * unchoked before giving up on that peer -- same reasoning as the
 * Milestone 6 single-peer path, just reused here per worker. */
#define MAX_UNCHOKE_WAIT_MESSAGES 50

typedef struct {
    const torrent_t *t;
    peer_t peer;
    unsigned char info_hash[INFO_HASH_LEN];
    unsigned char my_peer_id[PEER_ID_LEN];
    piecemgr_t *pm;
    int worker_num; /* 1-based, for log messages only */
} worker_args_t;

static void log_peer(const worker_args_t *a, const char *fmt, ...) {
    fprintf(stderr, "[peer %d] %u.%u.%u.%u:%u: ", a->worker_num, a->peer.ip[0], a->peer.ip[1],
            a->peer.ip[2], a->peer.ip[3], a->peer.port);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

static void *worker_main(void *arg) {
    worker_args_t *a = (worker_args_t *)arg;
    const char *err = NULL;

    peer_conn_t *conn = peer_connect_and_handshake(&a->peer, a->info_hash, a->my_peer_id, &err);
    if (!conn) {
        log_peer(a, "handshake failed: %s", err ? err : "unknown error");
        free(a);
        return NULL;
    }

    if (!peer_wait_for_unchoke(conn, MAX_UNCHOKE_WAIT_MESSAGES, &err)) {
        if (err) {
            log_peer(a, "error while waiting for unchoke: %s", err);
        } else {
            log_peer(a, "peer never unchoked us, giving up");
        }
        peer_conn_close(conn);
        free(a);
        return NULL;
    }

    log_peer(a, "unchoked, starting to download pieces");
    size_t pieces_from_this_peer = 0;

    for (;;) {
        uint32_t index, length;
        if (!piecemgr_claim_piece(a->pm, &index, &length)) {
            /* Nothing PENDING left -- either the whole torrent is done,
             * or every remaining piece is currently claimed by other
             * workers. Either way, this worker has nothing to do. */
            break;
        }

        unsigned char *buf = malloc(length);
        if (!buf) {
            log_peer(a, "out of memory allocating piece buffer, releasing piece %u", index);
            piecemgr_release_piece(a->pm, index);
            break;
        }

        const unsigned char *expected_hash = a->t->piece_hashes + (size_t)index * PIECE_HASH_LEN;
        int ok = piece_download(conn, index, length, expected_hash, buf, &err);
        if (!ok) {
            log_peer(a, "failed to download piece %u: %s", index, err ? err : "unknown error");
            free(buf);
            piecemgr_release_piece(a->pm, index);
            /* A failure here (choke, network error, bad data) means
             * this connection is no longer reliable -- stop using it
             * rather than hammering a peer that just failed us, and
             * let another worker pick up the released piece. */
            break;
        }

        if (!piecemgr_complete_piece(a->pm, index, buf, length, &err)) {
            log_peer(a, "failed to write piece %u to disk: %s", index, err ? err : "unknown error");
            free(buf);
            /* A local disk-write failure, not a peer problem -- leave
             * the piece CLAIMED (not released) so we don't spin
             * retrying a write that will keep failing; a real client
             * would surface this as fatal, which main.c does via the
             * final completeness check. */
            break;
        }

        free(buf);
        pieces_from_this_peer++;
    }

    log_peer(a, "done, contributed %zu piece(s)", pieces_from_this_peer);
    peer_conn_close(conn);
    free(a);
    return NULL;
}

int download_torrent(const torrent_t *t, const tracker_response_t *peers,
                      const unsigned char my_peer_id[PEER_ID_LEN], int out_fd, const char **err) {
    piecemgr_t *pm = piecemgr_create(t, out_fd);
    if (!pm) {
        if (err) *err = "failed to allocate piece manager";
        return 0;
    }

    if (peers->peer_count == 0) {
        if (err) *err = NULL; /* not a fatal setup error -- just nothing to do */
        piecemgr_free(pm);
        return 0;
    }

    pthread_t *threads = calloc(peers->peer_count, sizeof(pthread_t));
    if (!threads) {
        if (err) *err = "failed to allocate thread table";
        piecemgr_free(pm);
        return 0;
    }

    size_t spawned = 0;
    for (size_t i = 0; i < peers->peer_count; i++) {
        worker_args_t *a = malloc(sizeof(worker_args_t));
        if (!a) continue; /* skip this peer rather than aborting the whole download */

        a->t = t;
        a->peer = peers->peers[i];
        memcpy(a->info_hash, t->info_hash, INFO_HASH_LEN);
        memcpy(a->my_peer_id, my_peer_id, PEER_ID_LEN);
        a->pm = pm;
        a->worker_num = (int)i + 1;

        if (pthread_create(&threads[spawned], NULL, worker_main, a) != 0) {
            free(a);
            continue;
        }
        spawned++;
    }

    for (size_t i = 0; i < spawned; i++) {
        pthread_join(threads[i], NULL);
    }
    free(threads);

    int complete = piecemgr_is_complete(pm);
    fprintf(stderr, "download finished: %zu/%zu pieces\n", piecemgr_num_done(pm), t->num_pieces);
    piecemgr_free(pm);

    if (err) *err = NULL;
    return complete;
}
