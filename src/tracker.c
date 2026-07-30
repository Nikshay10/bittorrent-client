#define _POSIX_C_SOURCE 200809L

#include "tracker.h"
#include "bencode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>

/* ---- small helpers ------------------------------------------------- */

static char *dup_str(const char *s) {
    size_t len = strlen(s) + 1;
    char *out = malloc(len);
    if (out) memcpy(out, s, len);
    return out;
}

static const char *find_bytes(const char *haystack, size_t haystack_len,
                               const char *needle, size_t needle_len) {
    if (needle_len == 0 || haystack_len < needle_len) return NULL;
    for (size_t i = 0; i + needle_len <= haystack_len; i++) {
        if (memcmp(haystack + i, needle, needle_len) == 0) {
            return haystack + i;
        }
    }
    return NULL;
}

/* ---- URL encoding ---------------------------------------------------- */

static int is_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
}

char *url_encode_bytes(const unsigned char *data, size_t len) {
    char *out = malloc(len * 3 + 1); /* worst case: every byte becomes %XX */
    if (!out) return NULL;

    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = data[i];
        if (is_unreserved(c)) {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex[(c >> 4) & 0xF];
            out[o++] = hex[c & 0xF];
        }
    }
    out[o] = '\0';
    return out;
}

char *tracker_build_announce_url(const torrent_t *t, const unsigned char peer_id[PEER_ID_LEN],
                                  uint16_t listen_port, long long uploaded,
                                  long long downloaded, long long left) {
    char *info_hash_enc = url_encode_bytes(t->info_hash, INFO_HASH_LEN);
    char *peer_id_enc = url_encode_bytes(peer_id, PEER_ID_LEN);
    if (!info_hash_enc || !peer_id_enc) {
        free(info_hash_enc);
        free(peer_id_enc);
        return NULL;
    }

    /* Some announce URLs already carry a query string; append with '&'
     * in that case instead of starting a new one with '?'. */
    const char *sep = strchr(t->announce, '?') ? "&" : "?";

    size_t cap = strlen(t->announce) + strlen(info_hash_enc) + strlen(peer_id_enc) + 160;
    char *url = malloc(cap);
    if (!url) {
        free(info_hash_enc);
        free(peer_id_enc);
        return NULL;
    }

    snprintf(url, cap,
             "%s%sinfo_hash=%s&peer_id=%s&port=%u&uploaded=%lld&downloaded=%lld&left=%lld&compact=1",
             t->announce, sep, info_hash_enc, peer_id_enc,
             (unsigned)listen_port, uploaded, downloaded, left);

    free(info_hash_enc);
    free(peer_id_enc);
    return url;
}

/* ---- tracker response parsing ------------------------------------------ */

tracker_response_t *tracker_parse_response(const char *data, size_t len, const char **err) {
    bencode_value_t *root = bencode_parse_buffer(data, len);
    if (!root) {
        if (err) *err = "tracker response is not valid bencode";
        return NULL;
    }
    if (root->type != BEN_DICT) {
        if (err) *err = "tracker response is not a dictionary";
        bencode_free(root);
        return NULL;
    }

    bencode_value_t *failure = bencode_dict_get(root, "failure reason");
    if (failure && failure->type == BEN_STR) {
        static char failure_buf[256]; /* static: caller doesn't need to free */
        size_t n = failure->as.string.len < sizeof(failure_buf) - 1
                       ? failure->as.string.len
                       : sizeof(failure_buf) - 1;
        memcpy(failure_buf, failure->as.string.data, n);
        failure_buf[n] = '\0';
        if (err) *err = failure_buf;
        bencode_free(root);
        return NULL;
    }

    bencode_value_t *peers = bencode_dict_get(root, "peers");
    if (!peers) {
        if (err) *err = "tracker response missing 'peers'";
        bencode_free(root);
        return NULL;
    }
    if (peers->type != BEN_STR) {
        if (err) *err = "non-compact peer lists are not supported (scope: compact=1 only)";
        bencode_free(root);
        return NULL;
    }
    if (peers->as.string.len % 6 != 0) {
        if (err) *err = "compact peers string length is not a multiple of 6";
        bencode_free(root);
        return NULL;
    }

    tracker_response_t *r = calloc(1, sizeof(*r));
    if (!r) {
        if (err) *err = "out of memory";
        bencode_free(root);
        return NULL;
    }

    bencode_value_t *interval = bencode_dict_get(root, "interval");
    if (interval && interval->type == BEN_INT) {
        r->interval = interval->as.integer;
    }

    r->peer_count = peers->as.string.len / 6;
    if (r->peer_count > 0) {
        r->peers = malloc(r->peer_count * sizeof(peer_t));
        if (!r->peers) {
            if (err) *err = "out of memory allocating peer list";
            free(r);
            bencode_free(root);
            return NULL;
        }
        const unsigned char *p = (const unsigned char *)peers->as.string.data;
        for (size_t i = 0; i < r->peer_count; i++) {
            memcpy(r->peers[i].ip, p + i * 6, 4);
            r->peers[i].port = (uint16_t)((p[i * 6 + 4] << 8) | p[i * 6 + 5]);
        }
    }

    bencode_free(root);
    return r;
}

void tracker_response_free(tracker_response_t *r) {
    if (!r) return;
    free(r->peers);
    free(r);
}

/* ---- minimal HTTP/1.1 client over raw sockets -------------------------- */

/* Only plain http:// is supported -- no TLS. Splits "host[:port]" and an
 * optional path out of a URL. Defaults: port 80, path "/". */
static int parse_http_url(const char *url, char **host_out, char **port_out, char **path_out) {
    static const char scheme[] = "http://";
    size_t scheme_len = sizeof(scheme) - 1;
    if (strncmp(url, scheme, scheme_len) != 0) {
        return 0;
    }

    const char *rest = url + scheme_len;
    const char *path_start = strchr(rest, '/');
    const char *hostport_end = path_start ? path_start : rest + strlen(rest);

    const char *colon = memchr(rest, ':', (size_t)(hostport_end - rest));
    size_t host_len;
    char port_buf[16];

    if (colon) {
        host_len = (size_t)(colon - rest);
        size_t port_len = (size_t)(hostport_end - colon - 1);
        if (port_len == 0 || port_len >= sizeof(port_buf)) return 0;
        memcpy(port_buf, colon + 1, port_len);
        port_buf[port_len] = '\0';
    } else {
        host_len = (size_t)(hostport_end - rest);
        strcpy(port_buf, "80");
    }
    if (host_len == 0) return 0;

    char *host = malloc(host_len + 1);
    if (!host) return 0;
    memcpy(host, rest, host_len);
    host[host_len] = '\0';

    char *port = dup_str(port_buf);
    if (!port) {
        free(host);
        return 0;
    }

    char *path = dup_str(path_start ? path_start : "/");
    if (!path) {
        free(host);
        free(port);
        return 0;
    }

    *host_out = host;
    *port_out = port;
    *path_out = path;
    return 1;
}

static int connect_to_host(const char *host, const char *port, const char **err) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET; /* IPv4 only -- keeps this in scope */
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0) {
        if (err) *err = "DNS resolution failed";
        return -1;
    }

    int fd = -1;
    for (struct addrinfo *rp = res; rp != NULL; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);

    if (fd < 0 && err) *err = "could not connect to tracker";
    return fd;
}

#define RECV_CHUNK 4096

/* Sends a minimal HTTP/1.1 GET with Connection: close, then reads until
 * the peer closes the connection. Trackers don't need keep-alive for a
 * single announce, so "read until EOF" is a safe, simple strategy here. */
static char *http_get(const char *host, const char *port, const char *path,
                       size_t *out_len, const char **err) {
    int fd = connect_to_host(host, port, err);
    if (fd < 0) return NULL;

    char request[2048];
    int req_len = snprintf(request, sizeof(request),
                            "GET %s HTTP/1.1\r\n"
                            "Host: %s\r\n"
                            "User-Agent: mini-bt-client/0.1\r\n"
                            "Connection: close\r\n"
                            "\r\n",
                            path, host);
    if (req_len < 0 || (size_t)req_len >= sizeof(request)) {
        if (err) *err = "tracker request path too long";
        close(fd);
        return NULL;
    }

    ssize_t sent_total = 0;
    while (sent_total < req_len) {
        ssize_t n = send(fd, request + sent_total, (size_t)(req_len - sent_total), 0);
        if (n <= 0) {
            if (err) *err = "failed to send request to tracker";
            close(fd);
            return NULL;
        }
        sent_total += n;
    }

    size_t cap = RECV_CHUNK;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        if (err) *err = "out of memory reading tracker response";
        close(fd);
        return NULL;
    }

    for (;;) {
        if (len + RECV_CHUNK > cap) {
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (!grown) {
                if (err) *err = "out of memory reading tracker response";
                free(buf);
                close(fd);
                return NULL;
            }
            buf = grown;
        }
        ssize_t n = recv(fd, buf + len, RECV_CHUNK, 0);
        if (n < 0) {
            if (err) *err = "error reading tracker response";
            free(buf);
            close(fd);
            return NULL;
        }
        if (n == 0) break; /* peer closed the connection -- response complete */
        len += (size_t)n;
    }

    close(fd);
    *out_len = len;
    return buf;
}

static int split_http_response(const char *raw, size_t raw_len,
                                const char **body_out, size_t *body_len_out,
                                const char **err) {
    if (raw_len < 12 || strncmp(raw, "HTTP/", 5) != 0) {
        if (err) *err = "response is not HTTP";
        return 0;
    }

    const char *space1 = memchr(raw, ' ', raw_len);
    if (!space1) {
        if (err) *err = "malformed HTTP status line";
        return 0;
    }
    int status = atoi(space1 + 1);
    if (status < 200 || status >= 300) {
        static char status_err[64];
        snprintf(status_err, sizeof(status_err), "tracker returned HTTP status %d", status);
        if (err) *err = status_err;
        return 0;
    }

    const char *sep = find_bytes(raw, raw_len, "\r\n\r\n", 4);
    if (!sep) {
        if (err) *err = "malformed HTTP response (no header/body separator)";
        return 0;
    }

    const char *body = sep + 4;
    *body_out = body;
    *body_len_out = raw_len - (size_t)(body - raw);
    return 1;
}

tracker_response_t *tracker_announce(const torrent_t *t, const unsigned char peer_id[PEER_ID_LEN],
                                      uint16_t listen_port, const char **err) {
    char *url = tracker_build_announce_url(t, peer_id, listen_port, 0, 0, t->length);
    if (!url) {
        if (err) *err = "failed to build announce URL";
        return NULL;
    }

    char *host = NULL, *port = NULL, *path = NULL;
    int ok = parse_http_url(url, &host, &port, &path);
    free(url);
    if (!ok) {
        if (err) *err = "only http:// tracker URLs are supported (no TLS)";
        return NULL;
    }

    size_t raw_len = 0;
    char *raw = http_get(host, port, path, &raw_len, err);
    free(host);
    free(port);
    free(path);
    if (!raw) return NULL; /* err already set by http_get */

    const char *body = NULL;
    size_t body_len = 0;
    if (!split_http_response(raw, raw_len, &body, &body_len, err)) {
        free(raw);
        return NULL;
    }

    tracker_response_t *resp = tracker_parse_response(body, body_len, err);
    free(raw);
    return resp;
}
