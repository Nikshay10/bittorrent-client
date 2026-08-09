#ifndef PIECEMGR_H
#define PIECEMGR_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "torrent.h"

/*
 * Milestone 7: the shared piece-manager used by every peer worker
 * thread in a multi-peer download. It owns:
 *
 *   - a bitfield of per-piece state (pending / claimed / done), guarded
 *     by a mutex, so concurrent worker threads can each claim a piece
 *     to work on without two threads ever downloading the same piece
 *     at once
 *   - the output file descriptor, written via pwrite() at the correct
 *     byte offset for each piece -- pwrite() doesn't touch the shared
 *     file offset, so it's safe to call concurrently from multiple
 *     threads on the same fd without any locking around the write
 *     itself (the mutex here only protects the bitfield/counters)
 *
 * One piecemgr_t is created per download and shared (by pointer)
 * across all peer worker threads.
 */
typedef enum {
    PIECE_PENDING = 0, /* not yet claimed by any worker */
    PIECE_CLAIMED = 1, /* claimed by some worker, download in progress */
    PIECE_DONE = 2     /* downloaded, hash-verified, and written to disk */
} piece_state_t;

typedef struct {
    const torrent_t *t;
    int out_fd;

    pthread_mutex_t mu;
    piece_state_t *state; /* t->num_pieces entries */
    size_t num_done;
    size_t scan_cursor; /* next index to consider when claiming -- round-robins
                          * over the piece list so many workers don't all
                          * contend on rescanning from index 0 every time */
} piecemgr_t;

/*
 * Create a piece manager for torrent t, writing into out_fd (caller
 * already opened and sized it to t->length -- see download_torrent()).
 * Returns a heap-allocated piecemgr_t, or NULL on allocation failure.
 */
piecemgr_t *piecemgr_create(const torrent_t *t, int out_fd);

/* Frees the piecemgr_t itself and its bitfield. Does NOT close out_fd
 * (the caller opened it, the caller closes it). Safe to call with NULL. */
void piecemgr_free(piecemgr_t *pm);

/*
 * The length of a specific piece: t->piece_length for every piece
 * except the last, which may be shorter (t->length may not be an
 * exact multiple of t->piece_length).
 */
uint32_t piecemgr_piece_length(const piecemgr_t *pm, uint32_t index);

/*
 * Claim the next PENDING piece for the calling worker to download.
 * On success returns 1 and fills *out_index / *out_length, and the
 * piece's state becomes CLAIMED so no other worker will claim it.
 * Returns 0 if every piece is currently DONE or CLAIMED (nothing left
 * to hand out right now) -- this is not an error: the caller should
 * stop, since the piece it might have retried is already in-flight
 * on some other worker.
 */
int piecemgr_claim_piece(piecemgr_t *pm, uint32_t *out_index, uint32_t *out_length);

/*
 * Release a CLAIMED piece back to PENDING. Call this when a worker
 * fails to download a piece it claimed (peer error, disconnect, hash
 * mismatch) so a different worker can retry it later. A no-op (aside
 * from the lock) if the piece isn't currently CLAIMED.
 */
void piecemgr_release_piece(piecemgr_t *pm, uint32_t index);

/*
 * Mark a claimed piece DONE and write its `len` bytes to the correct
 * offset in the output file (index * t->piece_length). `len` must
 * match piecemgr_piece_length(pm, index) -- callers get this from the
 * out_length piecemgr_claim_piece() gave them, so it always will
 * unless the caller made a mistake.
 * Returns 1 on success. Returns 0 and sets *err on a short write or a
 * write() error; the piece is left CLAIMED (not DONE, not released)
 * on failure so the caller can decide whether to retry or abort.
 */
int piecemgr_complete_piece(piecemgr_t *pm, uint32_t index, const unsigned char *data,
                             size_t len, const char **err);

/* 1 once every piece is DONE, 0 otherwise. */
int piecemgr_is_complete(piecemgr_t *pm);

/* Count of pieces currently DONE. */
size_t piecemgr_num_done(piecemgr_t *pm);

#endif /* PIECEMGR_H */
