#ifndef PIECE_H
#define PIECE_H

#include <stddef.h>
#include <stdint.h>

#include "peer.h"

/* 16 KiB -- the de facto standard block size used by essentially every
 * BitTorrent client; requesting larger blocks is poorly supported. */
#define BLOCK_SIZE 16384u

/*
 * Download a single piece from an already-handshaken, already-unchoked
 * peer connection. Requests each 16 KiB block of the piece in turn
 * (sequentially -- no pipelining or endgame mode in this scope),
 * reassembles the blocks into out_buf, and verifies the result against
 * expected_hash (SHA-1).
 *
 * out_buf must have room for at least piece_length bytes. piece_length
 * is the *actual* length of this specific piece -- which may be
 * shorter than the torrent's nominal piece length for the final piece
 * of the file -- not always torrent_t.piece_length.
 *
 * Returns 1 on success: the piece was fully downloaded and its hash
 * matched. Returns 0 on failure -- the peer is choking us, a network
 * error, a malformed 'piece' message, the peer choking us mid-download,
 * or a hash mismatch -- and sets *err.
 */
int piece_download(peer_conn_t *conn, uint32_t piece_index, uint32_t piece_length,
                    const unsigned char expected_hash[20], unsigned char *out_buf,
                    const char **err);

#endif /* PIECE_H */
