#define _POSIX_C_SOURCE 200809L

#include "netio.h"

#include <sys/types.h>
#include <sys/socket.h>

/* MSG_NOSIGNAL prevents send() from raising SIGPIPE when the peer has
 * closed its end of the connection -- which happens constantly in a
 * BitTorrent swarm (peers disconnect, get choked out, or just vanish).
 * Without this, an unhandled SIGPIPE kills the whole process instead of
 * send() simply returning an error we can react to. Linux-specific,
 * which is fine for this project's target environment. */
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

int net_send_all(int fd, const unsigned char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) return -1; /* error or timeout */
        sent += (size_t)n;
    }
    return 0;
}

int net_recv_all(int fd, unsigned char *data, size_t len) {
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, data + got, len - got, 0);
        if (n <= 0) return -1; /* 0 = peer closed, <0 = error/timeout */
        got += (size_t)n;
    }
    return 0;
}
