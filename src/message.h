#ifndef MESSAGE_H
#define MESSAGE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Standard BitTorrent peer wire protocol message IDs. MSG_KEEPALIVE
 * isn't a real wire byte -- a keep-alive is just a 4-byte zero length
 * prefix with no id or payload at all -- but it's convenient to model
 * it as a message_id_t so message_read() can return one uniform type
 * for "any message, including keep-alives".
 */
typedef enum {
    MSG_CHOKE = 0,
    MSG_UNCHOKE = 1,
    MSG_INTERESTED = 2,
    MSG_NOT_INTERESTED = 3,
    MSG_HAVE = 4,
    MSG_BITFIELD = 5,
    MSG_REQUEST = 6,
    MSG_PIECE = 7,
    MSG_CANCEL = 8,
    MSG_KEEPALIVE = -1
} message_id_t;

typedef struct {
    message_id_t id;
    unsigned char *payload; /* owned; NULL for keep-alive or payload-less messages */
    size_t payload_len;
} message_t;

/*
 * Read one length-prefixed message from a connected peer socket
 * (blocking, subject to whatever timeout the socket was configured
 * with). A zero-length message (the keep-alive) is returned as a
 * message_t with id MSG_KEEPALIVE and no payload.
 * On success returns 1 and fills in *out (caller must message_free()
 * it). On failure -- connection closed, timeout, an unreasonably large
 * length prefix, or an unrecognized message id -- returns 0 and sets
 * *err.
 */
int message_read(int fd, message_t *out, const char **err);

/*
 * Send a message with the given id and payload. payload/payload_len
 * may be 0/NULL for payload-less messages (choke, unchoke, interested,
 * not interested). Passing id == MSG_KEEPALIVE sends the special
 * 4-byte zero-length keep-alive regardless of payload.
 * Returns 0 on success, -1 on failure.
 */
int message_send(int fd, message_id_t id, const unsigned char *payload, size_t payload_len);

/* Convenience senders for the fixed-shape, payload-less messages used
 * by the choke/interest state machine. */
int message_send_interested(int fd);
int message_send_not_interested(int fd);

/* Frees a message_t's payload (if any). Safe to call on a zeroed or
 * already-freed message_t. Does not free `m` itself. */
void message_free(message_t *m);

/* Debug: a short readable name for a message id. */
const char *message_id_name(message_id_t id);

#endif /* MESSAGE_H */
