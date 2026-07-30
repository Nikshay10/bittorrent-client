#ifndef TRACKER_H
#define TRACKER_H

#include <stddef.h>
#include <stdint.h>

#include "torrent.h"

#define PEER_ID_LEN 20

typedef struct {
    unsigned char ip[4]; /* raw bytes, network byte order (as sent by tracker) */
    uint16_t port;       /* host byte order */
} peer_t;

typedef struct {
    peer_t *peers;
    size_t peer_count;
    long long interval; /* tracker's suggested reannounce interval, in seconds; 0 if absent */
} tracker_response_t;

/*
 * Percent-encode raw bytes per RFC 3986 unreserved characters.
 * info_hash and peer_id are raw 20-byte values, not text, so they must
 * be encoded this way rather than treated as a string.
 * Caller must free() the result.
 */
char *url_encode_bytes(const unsigned char *data, size_t len);

/*
 * Build the full tracker announce URL (existing announce URL plus the
 * required query parameters) for a GET request.
 * Caller must free() the result.
 */
char *tracker_build_announce_url(const torrent_t *t, const unsigned char peer_id[PEER_ID_LEN],
                                  uint16_t listen_port, long long uploaded,
                                  long long downloaded, long long left);

/*
 * Parse a bencoded tracker response body (already separated from any
 * HTTP headers) into a peer list. Supports the compact peer format (a
 * single "peers" byte string, 6 bytes per peer: 4-byte IP + 2-byte
 * port) requested via compact=1 in the announce URL.
 * Returns NULL and sets *err on failure, including when the tracker
 * itself reports a "failure reason".
 * Non-compact peer lists (a "peers" list of dicts) are out of scope
 * and rejected with an explicit error.
 */
tracker_response_t *tracker_parse_response(const char *data, size_t len, const char **err);

void tracker_response_free(tracker_response_t *r);

/*
 * Perform a full tracker announce over HTTP: build the URL, resolve
 * and connect to the host, send the GET request, read the response,
 * split HTTP headers from the body, and parse the body into a peer
 * list.
 * Only plain http:// URLs are supported (no TLS/https).
 * Returns NULL and sets *err on any failure (DNS, connect, non-2xx
 * HTTP status, or a malformed/failure tracker response).
 */
tracker_response_t *tracker_announce(const torrent_t *t, const unsigned char peer_id[PEER_ID_LEN],
                                      uint16_t listen_port, const char **err);

#endif /* TRACKER_H */
