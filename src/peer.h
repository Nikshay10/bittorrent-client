#ifndef PEER_H
#define PEER_H

#include <stddef.h>
#include <stdint.h>

#include "torrent.h"
#include "tracker.h"
#include "message.h"

#define HANDSHAKE_LEN 68
#define PSTR "BitTorrent protocol"
#define PSTR_LEN 19

/* A connected, handshaken TCP connection to a single peer, plus the
 * four-flag choke/interest state machine defined by the wire protocol.
 * Both sides start choked and not interested in each other. */
typedef struct {
    int fd;                              /* connected socket */
    unsigned char peer_id[PEER_ID_LEN];  /* the *remote* peer's id, from their handshake */

    int am_choking;     /* are we choking them? (starts 1: choked by default) */
    int am_interested;  /* are we interested in them? (starts 0) */
    int peer_choking;   /* are they choking us? (starts 1) */
    int peer_interested; /* are they interested in us? (starts 0) */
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

/*
 * Update conn's choke/interest flags based on a received message (for
 * MSG_CHOKE / MSG_UNCHOKE / MSG_INTERESTED / MSG_NOT_INTERESTED; a
 * no-op for any other message type). Does not free `msg` -- the caller
 * still owns it. Shared by peer_wait_for_unchoke() and piece_download()
 * so both stay consistent about how state gets updated.
 */
void peer_apply_message_state(peer_conn_t *conn, const message_t *msg);

/*
 * Send 'interested' to the peer, then read and process incoming
 * messages -- updating conn's choke/interest state as they arrive --
 * until either the peer unchokes us or `max_messages` messages have
 * been processed without that happening. have/bitfield/keep-alive
 * messages are consumed but not otherwise acted on (piece availability
 * tracking belongs to a later milestone).
 * Returns 1 if the peer unchoked us, 0 otherwise. A hard failure (a
 * read error, a malformed message) also returns 0 but additionally
 * sets *err; simply running out of `max_messages` while still choked
 * returns 0 with *err left untouched.
 */
int peer_wait_for_unchoke(peer_conn_t *conn, int max_messages, const char **err);

#endif /* PEER_H */
