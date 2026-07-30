#include "../src/tracker.h"
#include "../src/torrent.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(cond, msg) do { \
    tests_run++; \
    if (!(cond)) { \
        tests_failed++; \
        printf("FAIL: %s (line %d)\n", msg, __LINE__); \
    } \
} while (0)

/* ---- url_encode_bytes --------------------------------------------------- */

static void test_url_encode_unreserved_passthrough(void) {
    const unsigned char data[] = "AZaz09-_.~";
    char *out = url_encode_bytes(data, sizeof(data) - 1);
    CHECK(out != NULL, "should allocate");
    CHECK(strcmp(out, "AZaz09-_.~") == 0, "unreserved chars should pass through unchanged");
    free(out);
}

static void test_url_encode_percent_encodes_binary(void) {
    const unsigned char data[] = {0x00, 0xFF, 0x20, 0x2F}; /* NUL, 0xFF, space, '/' */
    char *out = url_encode_bytes(data, sizeof(data));
    CHECK(out != NULL, "should allocate");
    CHECK(strcmp(out, "%00%FF%20%2F") == 0, "should percent-encode all reserved/binary bytes");
    free(out);
}

static void test_url_encode_real_info_hash_shape(void) {
    /* a 20-byte value with every byte 0x00-0x13 -- realistic info_hash shape */
    unsigned char hash[20];
    for (int i = 0; i < 20; i++) hash[i] = (unsigned char)i;
    char *out = url_encode_bytes(hash, 20);
    CHECK(out != NULL, "should allocate");
    /* bytes 0x00-0x1F are all outside unreserved -> every byte becomes %XX,
     * so length should be exactly 3 * 20 */
    CHECK(strlen(out) == 60, "20 low bytes should each expand to %XX (60 chars)");
    CHECK(strncmp(out, "%00%01%02%03", 12) == 0, "first few bytes should encode correctly");
    free(out);
}

/* ---- tracker_build_announce_url ----------------------------------------- */

static void test_build_announce_url_contains_required_params(void) {
    torrent_t t;
    memset(&t, 0, sizeof(t));
    t.announce = (char *)"http://tracker.example.com:6969/announce";
    for (int i = 0; i < INFO_HASH_LEN; i++) t.info_hash[i] = (unsigned char)(i + 1);
    t.length = 1048576;

    unsigned char peer_id[PEER_ID_LEN];
    memset(peer_id, 'A', sizeof(peer_id));

    char *url = tracker_build_announce_url(&t, peer_id, 6881, 0, 0, t.length);
    CHECK(url != NULL, "should build a URL");
    if (!url) return;

    CHECK(strstr(url, "http://tracker.example.com:6969/announce?") == url,
          "should preserve the base announce URL and start the query with '?'");
    CHECK(strstr(url, "info_hash=") != NULL, "should include info_hash param");
    CHECK(strstr(url, "peer_id=") != NULL, "should include peer_id param");
    CHECK(strstr(url, "port=6881") != NULL, "should include the listen port");
    CHECK(strstr(url, "left=1048576") != NULL, "left should reflect the torrent length");
    CHECK(strstr(url, "compact=1") != NULL, "should request compact peer format");

    free(url);
}

static void test_build_announce_url_appends_to_existing_query(void) {
    torrent_t t;
    memset(&t, 0, sizeof(t));
    t.announce = (char *)"http://tracker.example.com/announce?passkey=abc123";
    t.length = 0;

    unsigned char peer_id[PEER_ID_LEN];
    memset(peer_id, 'B', sizeof(peer_id));

    char *url = tracker_build_announce_url(&t, peer_id, 6881, 0, 0, 0);
    CHECK(url != NULL, "should build a URL");
    if (!url) return;

    CHECK(strstr(url, "passkey=abc123&info_hash=") != NULL,
          "should append with '&' when announce URL already has a query string");

    free(url);
}

/* ---- tracker_parse_response ---------------------------------------------- */

static void test_parse_compact_peers(void) {
    /* d8:intervali1800e5:peers12:<12 raw bytes>e
     * peers: 192.168.1.1:6881, 10.0.0.5:51413 */
    const unsigned char body[] = {
        'd', '8', ':', 'i', 'n', 't', 'e', 'r', 'v', 'a', 'l', 'i', '1', '8', '0', '0', 'e',
        '5', ':', 'p', 'e', 'e', 'r', 's', '1', '2', ':',
        0xc0, 0xa8, 0x01, 0x01, 0x1a, 0xe1,       /* 192.168.1.1:6881 */
        0x0a, 0x00, 0x00, 0x05, 0xc8, 0xd5,       /* 10.0.0.5:51413 */
        'e'
    };

    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response((const char *)body, sizeof(body), &err);
    CHECK(r != NULL, err ? err : "should parse a valid compact response");
    if (!r) return;

    CHECK(r->interval == 1800, "interval should be 1800");
    CHECK(r->peer_count == 2, "should find 2 peers");

    CHECK(r->peers[0].ip[0] == 192 && r->peers[0].ip[1] == 168 &&
          r->peers[0].ip[2] == 1 && r->peers[0].ip[3] == 1,
          "peer 0 IP should be 192.168.1.1");
    CHECK(r->peers[0].port == 6881, "peer 0 port should be 6881");

    CHECK(r->peers[1].ip[0] == 10 && r->peers[1].ip[1] == 0 &&
          r->peers[1].ip[2] == 0 && r->peers[1].ip[3] == 5,
          "peer 1 IP should be 10.0.0.5");
    CHECK(r->peers[1].port == 51413, "peer 1 port should be 51413");

    tracker_response_free(r);
}

static void test_parse_failure_reason(void) {
    const char *body = "d14:failure reason19:torrent not found!!e";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r == NULL, "should fail when tracker reports a failure reason");
    CHECK(err != NULL && strstr(err, "torrent not found") != NULL,
          "error should surface the tracker's failure reason text");
}

static void test_parse_missing_peers_key(void) {
    const char *body = "d8:intervali1800ee";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r == NULL, "should fail when 'peers' key is missing");
    CHECK(err != NULL, "should set an error message");
}

static void test_parse_non_compact_peers_rejected(void) {
    /* peers as a list (non-compact format) -- explicitly out of scope */
    const char *body = "d5:peersleee";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r == NULL, "should reject non-compact (list) peers format");
    CHECK(err != NULL, "should set an error message");
}

static void test_parse_malformed_peers_length(void) {
    /* "peers" string length not a multiple of 6 */
    const char *body = "d5:peers5:abcdee";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r == NULL, "should reject a peers string whose length isn't a multiple of 6");
}

static void test_parse_empty_peer_list(void) {
    const char *body = "d8:intervali900e5:peers0:e";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r != NULL, "an empty (but valid) peer list should still parse successfully");
    if (!r) return;
    CHECK(r->peer_count == 0, "peer_count should be 0");
    tracker_response_free(r);
}

static void test_parse_malformed_bencode(void) {
    const char *body = "not bencode";
    const char *err = NULL;
    tracker_response_t *r = tracker_parse_response(body, strlen(body), &err);
    CHECK(r == NULL, "should reject malformed bencode");
    CHECK(err != NULL, "should set an error message");
}

static void test_response_free_handles_null(void) {
    tracker_response_free(NULL); /* should not crash */
    CHECK(1, "tracker_response_free(NULL) should be a safe no-op");
}

int main(void) {
    test_url_encode_unreserved_passthrough();
    test_url_encode_percent_encodes_binary();
    test_url_encode_real_info_hash_shape();

    test_build_announce_url_contains_required_params();
    test_build_announce_url_appends_to_existing_query();

    test_parse_compact_peers();
    test_parse_failure_reason();
    test_parse_missing_peers_key();
    test_parse_non_compact_peers_rejected();
    test_parse_malformed_peers_length();
    test_parse_empty_peer_list();
    test_parse_malformed_bencode();
    test_response_free_handles_null();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
