#include "message.h"
#include "netio.h"

#include <stdlib.h>
#include <string.h>

/* Sanity ceiling on an incoming message length prefix. A real peer's
 * largest messages are 'piece' blocks (16 KiB payload is standard) and
 * 'bitfield' (a few hundred KB at most for enormous torrents). 1 MiB
 * is generous headroom without letting a malicious/buggy peer force an
 * unbounded allocation via a bogus length prefix. */
#define MAX_MESSAGE_LEN (1u << 20)

int message_read(int fd, message_t *out, const char **err) {
    unsigned char len_buf[4];
    if (net_recv_all(fd, len_buf, 4) != 0) {
        if (err) *err = "failed to read message length prefix";
        return 0;
    }

    uint32_t len = ((uint32_t)len_buf[0] << 24) | ((uint32_t)len_buf[1] << 16) |
                   ((uint32_t)len_buf[2] << 8) | (uint32_t)len_buf[3];

    if (len == 0) {
        out->id = MSG_KEEPALIVE;
        out->payload = NULL;
        out->payload_len = 0;
        return 1;
    }

    if (len > MAX_MESSAGE_LEN) {
        if (err) *err = "message length prefix exceeds sane maximum";
        return 0;
    }

    unsigned char id_byte;
    if (net_recv_all(fd, &id_byte, 1) != 0) {
        if (err) *err = "failed to read message id";
        return 0;
    }

    size_t payload_len = (size_t)len - 1;
    unsigned char *payload = NULL;
    if (payload_len > 0) {
        payload = malloc(payload_len);
        if (!payload) {
            if (err) *err = "out of memory reading message payload";
            return 0;
        }
        if (net_recv_all(fd, payload, payload_len) != 0) {
            if (err) *err = "failed to read message payload";
            free(payload);
            return 0;
        }
    }

    message_id_t id;
    switch (id_byte) {
        case 0: id = MSG_CHOKE; break;
        case 1: id = MSG_UNCHOKE; break;
        case 2: id = MSG_INTERESTED; break;
        case 3: id = MSG_NOT_INTERESTED; break;
        case 4: id = MSG_HAVE; break;
        case 5: id = MSG_BITFIELD; break;
        case 6: id = MSG_REQUEST; break;
        case 7: id = MSG_PIECE; break;
        case 8: id = MSG_CANCEL; break;
        default:
            if (err) *err = "unrecognized message id from peer";
            free(payload);
            return 0;
    }

    out->id = id;
    out->payload = payload;
    out->payload_len = payload_len;
    return 1;
}

int message_send(int fd, message_id_t id, const unsigned char *payload, size_t payload_len) {
    if (id == MSG_KEEPALIVE) {
        unsigned char len_buf[4] = {0, 0, 0, 0};
        return net_send_all(fd, len_buf, 4) == 0 ? 0 : -1;
    }

    uint32_t len = (uint32_t)(1 + payload_len);
    unsigned char header[5];
    header[0] = (unsigned char)(len >> 24);
    header[1] = (unsigned char)(len >> 16);
    header[2] = (unsigned char)(len >> 8);
    header[3] = (unsigned char)(len);
    header[4] = (unsigned char)id;

    if (net_send_all(fd, header, 5) != 0) return -1;
    if (payload_len > 0 && net_send_all(fd, payload, payload_len) != 0) return -1;
    return 0;
}

int message_send_interested(int fd) {
    return message_send(fd, MSG_INTERESTED, NULL, 0);
}

int message_send_not_interested(int fd) {
    return message_send(fd, MSG_NOT_INTERESTED, NULL, 0);
}

void message_free(message_t *m) {
    if (!m) return;
    free(m->payload);
    m->payload = NULL;
    m->payload_len = 0;
}

const char *message_id_name(message_id_t id) {
    switch (id) {
        case MSG_CHOKE: return "choke";
        case MSG_UNCHOKE: return "unchoke";
        case MSG_INTERESTED: return "interested";
        case MSG_NOT_INTERESTED: return "not interested";
        case MSG_HAVE: return "have";
        case MSG_BITFIELD: return "bitfield";
        case MSG_REQUEST: return "request";
        case MSG_PIECE: return "piece";
        case MSG_CANCEL: return "cancel";
        case MSG_KEEPALIVE: return "keep-alive";
        default: return "unknown";
    }
}
