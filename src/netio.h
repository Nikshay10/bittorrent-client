#ifndef NETIO_H
#define NETIO_H

#include <stddef.h>

/*
 * Send exactly `len` bytes, looping over partial sends as needed.
 * Returns 0 on success, -1 on error or if the peer disconnects
 * mid-send. Subject to the socket's configured send timeout, if any.
 */
int net_send_all(int fd, const unsigned char *data, size_t len);

/*
 * Receive exactly `len` bytes, looping over partial reads as needed.
 * Returns 0 on success, -1 on error, on timeout, or if the peer closes
 * the connection before `len` bytes have arrived.
 */
int net_recv_all(int fd, unsigned char *data, size_t len);

#endif /* NETIO_H */
