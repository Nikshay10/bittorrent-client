#ifndef TORRENT_H
#define TORRENT_H

#include <stddef.h>

#define INFO_HASH_LEN 20
#define PIECE_HASH_LEN 20

/*
 * Parsed metadata for a single-file .torrent. Multi-file torrents
 * (an info dict with a "files" list instead of "length") are out of
 * scope and rejected by torrent_load().
 */
typedef struct {
    char *announce;       /* tracker URL, NUL-terminated (owned) */
    char *name;            /* suggested output filename, NUL-terminated (owned) */
    long long length;      /* total file length in bytes */
    long long piece_length; /* bytes per piece (last piece may be shorter) */

    unsigned char info_hash[INFO_HASH_LEN]; /* SHA-1 over the bencoded info dict */

    unsigned char *piece_hashes; /* num_pieces * 20 bytes, concatenated SHA-1s (owned) */
    size_t num_pieces;
} torrent_t;

/*
 * Load and parse a .torrent file from disk.
 * On success, returns a heap-allocated torrent_t (caller must free
 * with torrent_free()).
 * On failure, returns NULL and, if err is non-NULL, sets *err to a
 * short static description of what went wrong (do not free *err).
 */
torrent_t *torrent_load(const char *path, const char **err);

/* Free a torrent_t and everything it owns. Safe to call with NULL. */
void torrent_free(torrent_t *t);

/* Debug: print parsed metadata and the info_hash (hex) to stdout. */
void torrent_print(const torrent_t *t);

#endif /* TORRENT_H */
