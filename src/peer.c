#define _POSIX_C_SOURCE 200809L

#include "peer.h"
#include "netio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>

#define CONNECT_TIMEOUT_SEC 10
#define IO_TIMEOUT_SEC 10

/* ---- handshake message ------------------------------------------------- */

void handshake_build(unsigned char out[HANDSHAKE_LEN],
                      const unsigned char info_hash[INFO_HASH_LEN],
                      const unsigned char peer_id[PEER_ID_LEN]) {
    size_t o = 0;
    out[o++] = (unsigned char)PSTR_LEN;
    memcpy(out + o, PSTR, PSTR_LEN);
    o += PSTR_LEN;
    memset(out + o, 0, 8); /* reserved bytes -- no extensions */
    o += 8;
    memcpy(out + o, info_hash, INFO_HASH_LEN);
    o += INFO_HASH_LEN;
    memcpy(out + o, peer_id, PEER_ID_LEN);
    o += PEER_ID_LEN;
    /* o == HANDSHAKE_LEN (68) here */
}

int handshake_parse(const unsigned char data[HANDSHAKE_LEN],
                     const unsigned char expected_info_hash[INFO_HASH_LEN],
                     unsigned char out_peer_id[PEER_ID_LEN],
                     const char **err) {
    if (data[0] != PSTR_LEN) {
        if (err) *err = "unexpected pstrlen in peer handshake";
        return 0;
    }
    if (memcmp(data + 1, PSTR, PSTR_LEN) != 0) {
        if (err) *err = "unexpected protocol string in peer handshake";
        return 0;
    }

    const unsigned char *info_hash_field = data + 1 + PSTR_LEN + 8;
    if (memcmp(info_hash_field, expected_info_hash, INFO_HASH_LEN) != 0) {
        if (err) *err = "peer's info_hash does not match ours";
        return 0;
    }

    memcpy(out_peer_id, info_hash_field + INFO_HASH_LEN, PEER_ID_LEN);
    return 1;
}

/* ---- socket helpers ----------------------------------------------------- */

/* Non-blocking connect with a timeout via select(). A plain blocking
 * connect() can hang for minutes against a dead peer (common -- tracker
 * peer lists often include stale entries), which isn't acceptable when
 * we'll eventually be trying many peers. */
static int connect_with_timeout(const unsigned char ip[4], uint16_t port,
                                 int timeout_sec, const char **err) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        if (err) *err = "failed to create socket";
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        if (err) *err = "failed to set socket non-blocking";
        close(fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    memcpy(&addr.sin_addr.s_addr, ip, 4);

    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc == 0) {
        /* connected immediately (common on loopback) */
        fcntl(fd, F_SETFL, flags); /* restore blocking mode */
        return fd;
    }
    if (errno != EINPROGRESS) {
        if (err) *err = "connect failed";
        close(fd);
        return -1;
    }

    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    struct timeval tv;
    tv.tv_sec = timeout_sec;
    tv.tv_usec = 0;

    rc = select(fd + 1, NULL, &wfds, NULL, &tv);
    if (rc == 0) {
        if (err) *err = "connect timed out";
        close(fd);
        return -1;
    }
    if (rc < 0) {
        if (err) *err = "select() failed while connecting";
        close(fd);
        return -1;
    }

    int so_error = 0;
    socklen_t len = sizeof(so_error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0 || so_error != 0) {
        if (err) *err = "connect failed";
        close(fd);
        return -1;
    }

    if (fcntl(fd, F_SETFL, flags) < 0) { /* restore blocking mode for send/recv */
        if (err) *err = "failed to restore blocking mode";
        close(fd);
        return -1;
    }
    return fd;
}

static int set_io_timeout(int fd, int timeout_sec) {
    struct timeval tv;
    tv.tv_sec = timeout_sec;
    tv.tv_usec = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) return -1;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) < 0) return -1;
    return 0;
}

/* ---- connect + handshake ------------------------------------------------ */

peer_conn_t *peer_connect_and_handshake(const peer_t *p,
                                         const unsigned char info_hash[INFO_HASH_LEN],
                                         const unsigned char my_peer_id[PEER_ID_LEN],
                                         const char **err) {
    int fd = connect_with_timeout(p->ip, p->port, CONNECT_TIMEOUT_SEC, err);
    if (fd < 0) return NULL;

    if (set_io_timeout(fd, IO_TIMEOUT_SEC) < 0) {
        if (err) *err = "failed to set socket I/O timeout";
        close(fd);
        return NULL;
    }

    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, my_peer_id);
    if (net_send_all(fd, hs, HANDSHAKE_LEN) != 0) {
        if (err) *err = "failed to send handshake to peer";
        close(fd);
        return NULL;
    }

    unsigned char resp[HANDSHAKE_LEN];
    if (net_recv_all(fd, resp, HANDSHAKE_LEN) != 0) {
        if (err) *err = "failed to receive handshake from peer";
        close(fd);
        return NULL;
    }

    unsigned char remote_peer_id[PEER_ID_LEN];
    if (!handshake_parse(resp, info_hash, remote_peer_id, err)) {
        close(fd);
        return NULL;
    }

    peer_conn_t *conn = malloc(sizeof(*conn));
    if (!conn) {
        if (err) *err = "out of memory";
        close(fd);
        return NULL;
    }
    conn->fd = fd;
    memcpy(conn->peer_id, remote_peer_id, PEER_ID_LEN);
    conn->am_choking = 1;
    conn->am_interested = 0;
    conn->peer_choking = 1;
    conn->peer_interested = 0;
    return conn;
}

void peer_conn_close(peer_conn_t *conn) {
    if (!conn) return;
    if (conn->fd >= 0) close(conn->fd);
    free(conn);
}

int peer_wait_for_unchoke(peer_conn_t *conn, int max_messages, const char **err) {
    if (message_send_interested(conn->fd) != 0) {
        if (err) *err = "failed to send interested message";
        return 0;
    }
    conn->am_interested = 1;

    for (int i = 0; i < max_messages; i++) {
        message_t msg;
        if (!message_read(conn->fd, &msg, err)) {
            return 0; /* err already set by message_read */
        }

        switch (msg.id) {
            case MSG_CHOKE:
                conn->peer_choking = 1;
                break;
            case MSG_UNCHOKE:
                conn->peer_choking = 0;
                message_free(&msg);
                return 1;
            case MSG_INTERESTED:
                conn->peer_interested = 1;
                break;
            case MSG_NOT_INTERESTED:
                conn->peer_interested = 0;
                break;
            case MSG_HAVE:
            case MSG_BITFIELD:
            case MSG_REQUEST:
            case MSG_PIECE:
            case MSG_CANCEL:
            case MSG_KEEPALIVE:
            default:
                /* Piece availability tracking (have/bitfield) and
                 * actually serving/requesting blocks belong to later
                 * milestones -- for now we just consume these so the
                 * stream stays in sync and keep waiting for unchoke. */
                break;
        }
        message_free(&msg);
    }

    /* Ran out of patience, not a hard error -- peer may still unchoke
     * us later; caller can decide whether to keep waiting or move on. */
    return 0;
}
