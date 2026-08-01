#include "piece.h"
#include "message.h"
#include "sha1.h"

#include <stdlib.h>
#include <string.h>

static void put_be32(unsigned char *out, uint32_t v) {
    out[0] = (unsigned char)(v >> 24);
    out[1] = (unsigned char)(v >> 16);
    out[2] = (unsigned char)(v >> 8);
    out[3] = (unsigned char)(v);
}

static uint32_t get_be32(const unsigned char *in) {
    return ((uint32_t)in[0] << 24) | ((uint32_t)in[1] << 16) |
           ((uint32_t)in[2] << 8) | (uint32_t)in[3];
}

static int send_request(int fd, uint32_t index, uint32_t begin, uint32_t length) {
    unsigned char payload[12];
    put_be32(payload, index);
    put_be32(payload + 4, begin);
    put_be32(payload + 8, length);
    return message_send(fd, MSG_REQUEST, payload, sizeof(payload));
}

int piece_download(peer_conn_t *conn, uint32_t piece_index, uint32_t piece_length,
                    const unsigned char expected_hash[20], unsigned char *out_buf,
                    const char **err) {
    if (conn->peer_choking) {
        if (err) *err = "cannot request blocks while the peer is choking us";
        return 0;
    }

    uint32_t offset = 0;
    while (offset < piece_length) {
        uint32_t remaining = piece_length - offset;
        uint32_t block_len = remaining < BLOCK_SIZE ? remaining : BLOCK_SIZE;

        if (send_request(conn->fd, piece_index, offset, block_len) != 0) {
            if (err) *err = "failed to send request message to peer";
            return 0;
        }

        /* Read messages until the specific block we just asked for
         * arrives. Anything else (have/bitfield/keep-alive/a stale or
         * mismatched piece message) is consumed and ignored, except an
         * explicit choke, which is a hard stop -- the peer is telling
         * us it won't serve any more requests right now. */
        int got_block = 0;
        while (!got_block) {
            message_t msg;
            if (!message_read(conn->fd, &msg, err)) {
                return 0; /* err already set by message_read */
            }

            if (msg.id == MSG_PIECE) {
                if (msg.payload_len < 8) {
                    if (err) *err = "'piece' message shorter than its 8-byte header";
                    message_free(&msg);
                    return 0;
                }
                uint32_t resp_index = get_be32(msg.payload);
                uint32_t resp_begin = get_be32(msg.payload + 4);
                size_t resp_block_len = msg.payload_len - 8;

                if (resp_index == piece_index && resp_begin == offset &&
                    resp_block_len == block_len) {
                    memcpy(out_buf + offset, msg.payload + 8, resp_block_len);
                    got_block = 1;
                }
                /* else: a stale or unexpected block -- ignore and keep waiting */
                message_free(&msg);
                continue;
            }

            peer_apply_message_state(conn, &msg);
            int was_choke = (msg.id == MSG_CHOKE);
            message_free(&msg);

            if (was_choke) {
                if (err) *err = "peer choked us mid-download";
                return 0;
            }
        }

        offset += block_len;
    }

    unsigned char actual_hash[20];
    sha1_hash(out_buf, piece_length, actual_hash);
    if (memcmp(actual_hash, expected_hash, 20) != 0) {
        if (err) *err = "downloaded piece failed hash verification";
        return 0;
    }

    return 1;
}
