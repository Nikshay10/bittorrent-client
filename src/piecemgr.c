#define _POSIX_C_SOURCE 200809L

#include "piecemgr.h"

#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

piecemgr_t *piecemgr_create(const torrent_t *t, int out_fd) {
    piecemgr_t *pm = calloc(1, sizeof(piecemgr_t));
    if (!pm) return NULL;

    pm->state = calloc(t->num_pieces, sizeof(piece_state_t));
    if (!pm->state) {
        free(pm);
        return NULL;
    }

    pm->t = t;
    pm->out_fd = out_fd;
    pm->num_done = 0;
    pm->scan_cursor = 0;
    pthread_mutex_init(&pm->mu, NULL);
    return pm;
}

void piecemgr_free(piecemgr_t *pm) {
    if (!pm) return;
    pthread_mutex_destroy(&pm->mu);
    free(pm->state);
    free(pm);
}

uint32_t piecemgr_piece_length(const piecemgr_t *pm, uint32_t index) {
    long long num_pieces = (long long)pm->t->num_pieces;
    if ((long long)index == num_pieces - 1) {
        long long last = pm->t->length - pm->t->piece_length * (num_pieces - 1);
        return (uint32_t)last;
    }
    return (uint32_t)pm->t->piece_length;
}

int piecemgr_claim_piece(piecemgr_t *pm, uint32_t *out_index, uint32_t *out_length) {
    pthread_mutex_lock(&pm->mu);

    size_t n = pm->t->num_pieces;
    int found = 0;
    size_t found_index = 0;

    /* Scan starting from scan_cursor and wrapping around once, so
     * concurrent workers tend to spread out over the piece list
     * instead of every thread racing to claim index 0 first. */
    for (size_t i = 0; i < n; i++) {
        size_t idx = (pm->scan_cursor + i) % n;
        if (pm->state[idx] == PIECE_PENDING) {
            found = 1;
            found_index = idx;
            break;
        }
    }

    if (found) {
        pm->state[found_index] = PIECE_CLAIMED;
        pm->scan_cursor = (found_index + 1) % n;
        *out_index = (uint32_t)found_index;
        *out_length = piecemgr_piece_length(pm, (uint32_t)found_index);
    }

    pthread_mutex_unlock(&pm->mu);
    return found;
}

void piecemgr_release_piece(piecemgr_t *pm, uint32_t index) {
    pthread_mutex_lock(&pm->mu);
    if (index < pm->t->num_pieces && pm->state[index] == PIECE_CLAIMED) {
        pm->state[index] = PIECE_PENDING;
    }
    pthread_mutex_unlock(&pm->mu);
}

int piecemgr_complete_piece(piecemgr_t *pm, uint32_t index, const unsigned char *data,
                             size_t len, const char **err) {
    off_t offset = (off_t)index * (off_t)pm->t->piece_length;

    size_t written = 0;
    while (written < len) {
        ssize_t n = pwrite(pm->out_fd, data + written, len - written, offset + (off_t)written);
        if (n < 0) {
            if (err) *err = "pwrite() failed while writing completed piece to output file";
            return 0;
        }
        if (n == 0) {
            if (err) *err = "pwrite() wrote zero bytes (disk full?)";
            return 0;
        }
        written += (size_t)n;
    }

    pthread_mutex_lock(&pm->mu);
    if (index < pm->t->num_pieces && pm->state[index] != PIECE_DONE) {
        pm->state[index] = PIECE_DONE;
        pm->num_done++;
    }
    pthread_mutex_unlock(&pm->mu);
    return 1;
}

int piecemgr_is_complete(piecemgr_t *pm) {
    pthread_mutex_lock(&pm->mu);
    int complete = (pm->num_done == pm->t->num_pieces);
    pthread_mutex_unlock(&pm->mu);
    return complete;
}

size_t piecemgr_num_done(piecemgr_t *pm) {
    pthread_mutex_lock(&pm->mu);
    size_t n = pm->num_done;
    pthread_mutex_unlock(&pm->mu);
    return n;
}
