#ifndef PEER_H
#define PEER_H

#include <stddef.h>
#include <stdint.h>

#include "torrent.h"
#include "tracker.h"

#define HANDSHAKE_LEN 68
#define PSTR "BitTorrent protocol"
#define PSTR_LEN 19

/* A connected, handshaken TCP connection to a single peer. */
typedef struct {
    int fd;                              /* connected socket */
    unsigned char peer_id[PEER_ID_LEN];  /* the *remote* peer's id, from their handshake */
} peer_conn_t;

/*
 * Build the 68-byte handshake message into `out`:
 *   1 byte  pstrlen (19)
 *  19 bytes pstr ("BitTorrent protocol")
 *   8 bytes reserved (all zero -- no extensions supported)
 *  20 bytes info_hash
 *  20 bytes peer_id
 */
void handshake_build(unsigned char out[HANDSHAKE_LEN],
                      const unsigned char info_hash[INFO_HASH_LEN],
                      const unsigned char peer_id[PEER_ID_LEN]);

/*
 * Parse and validate a 68-byte handshake response: checks pstrlen/pstr
 * and that the peer's info_hash matches ours (a mismatch means we
 * connected to a peer serving a different torrent). On success, copies
 * the remote peer's id into out_peer_id and returns 1. On failure
 * returns 0 and sets *err.
 */
int handshake_parse(const unsigned char data[HANDSHAKE_LEN],
                     const unsigned char expected_info_hash[INFO_HASH_LEN],
                     unsigned char out_peer_id[PEER_ID_LEN],
                     const char **err);

/*
 * Connect to a peer (ip:port, typically from a tracker's peer list)
 * and perform the full handshake: connect with a timeout (many peers
 * from a tracker are dead or unreachable), send our handshake, read
 * theirs, and validate it.
 * On success returns a heap-allocated peer_conn_t (caller frees with
 * peer_conn_close()). On failure returns NULL and sets *err; any
 * partially-opened socket is closed before returning.
 */
peer_conn_t *peer_connect_and_handshake(const peer_t *p,
                                         const unsigned char info_hash[INFO_HASH_LEN],
                                         const unsigned char my_peer_id[PEER_ID_LEN],
                                         const char **err);

/* Close the connection and free the peer_conn_t. Safe to call with NULL. */
void peer_conn_close(peer_conn_t *conn);

#endif /* PEER_H */
