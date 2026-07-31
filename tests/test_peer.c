#include "../src/peer.h"

#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(cond, msg) do { \
    tests_run++; \
    if (!(cond)) { \
        tests_failed++; \
        printf("FAIL: %s (line %d)\n", msg, __LINE__); \
    } \
} while (0)

static void test_handshake_build_layout(void) {
    unsigned char info_hash[INFO_HASH_LEN];
    unsigned char peer_id[PEER_ID_LEN];
    for (int i = 0; i < INFO_HASH_LEN; i++) info_hash[i] = (unsigned char)(i + 1);
    for (int i = 0; i < PEER_ID_LEN; i++) peer_id[i] = (unsigned char)(0x80 + i);

    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, peer_id);

    CHECK(hs[0] == PSTR_LEN, "byte 0 should be pstrlen (19)");
    CHECK(memcmp(hs + 1, PSTR, PSTR_LEN) == 0, "bytes 1..19 should be the protocol string");

    /* reserved bytes: offset 20..27, must be all zero (no extensions) */
    unsigned char zeros[8] = {0};
    CHECK(memcmp(hs + 1 + PSTR_LEN, zeros, 8) == 0, "reserved bytes should be all zero");

    CHECK(memcmp(hs + 1 + PSTR_LEN + 8, info_hash, INFO_HASH_LEN) == 0,
          "info_hash should be at offset 28..47");
    CHECK(memcmp(hs + 1 + PSTR_LEN + 8 + INFO_HASH_LEN, peer_id, PEER_ID_LEN) == 0,
          "peer_id should be at offset 48..67");
}

static void test_handshake_roundtrip(void) {
    unsigned char info_hash[INFO_HASH_LEN];
    unsigned char peer_id[PEER_ID_LEN];
    for (int i = 0; i < INFO_HASH_LEN; i++) info_hash[i] = (unsigned char)(i * 3);
    memcpy(peer_id, "-MB0001-abcdefghijkl", PEER_ID_LEN);

    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, peer_id);

    unsigned char parsed_peer_id[PEER_ID_LEN];
    const char *err = NULL;
    int ok = handshake_parse(hs, info_hash, parsed_peer_id, &err);

    CHECK(ok == 1, err ? err : "should parse a well-formed handshake");
    CHECK(memcmp(parsed_peer_id, peer_id, PEER_ID_LEN) == 0,
          "parsed peer_id should match what was built in");
}

static void test_handshake_rejects_wrong_pstrlen(void) {
    unsigned char info_hash[INFO_HASH_LEN] = {0};
    unsigned char peer_id[PEER_ID_LEN] = {0};
    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, peer_id);

    hs[0] = 20; /* corrupt pstrlen */

    unsigned char out[PEER_ID_LEN];
    const char *err = NULL;
    int ok = handshake_parse(hs, info_hash, out, &err);
    CHECK(ok == 0, "should reject a handshake with wrong pstrlen");
    CHECK(err != NULL, "should set an error message");
}

static void test_handshake_rejects_wrong_protocol_string(void) {
    unsigned char info_hash[INFO_HASH_LEN] = {0};
    unsigned char peer_id[PEER_ID_LEN] = {0};
    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, peer_id);

    hs[5] = 'X'; /* corrupt a byte inside "BitTorrent protocol" */

    unsigned char out[PEER_ID_LEN];
    const char *err = NULL;
    int ok = handshake_parse(hs, info_hash, out, &err);
    CHECK(ok == 0, "should reject a handshake with a corrupted protocol string");
}

static void test_handshake_rejects_mismatched_info_hash(void) {
    unsigned char info_hash[INFO_HASH_LEN];
    unsigned char other_hash[INFO_HASH_LEN];
    unsigned char peer_id[PEER_ID_LEN] = {0};
    for (int i = 0; i < INFO_HASH_LEN; i++) {
        info_hash[i] = (unsigned char)i;
        other_hash[i] = (unsigned char)(i + 1); /* different torrent */
    }

    unsigned char hs[HANDSHAKE_LEN];
    handshake_build(hs, info_hash, peer_id);

    unsigned char out[PEER_ID_LEN];
    const char *err = NULL;
    /* we expect other_hash, but the handshake carries info_hash -- mismatch */
    int ok = handshake_parse(hs, other_hash, out, &err);
    CHECK(ok == 0, "should reject a handshake whose info_hash doesn't match ours");
    CHECK(err != NULL && strstr(err, "info_hash") != NULL,
          "error should mention info_hash mismatch");
}

static void test_handshake_len_is_68(void) {
    CHECK(HANDSHAKE_LEN == 68, "handshake message must be exactly 68 bytes per spec");
    CHECK(1 + PSTR_LEN + 8 + INFO_HASH_LEN + PEER_ID_LEN == HANDSHAKE_LEN,
          "field sizes should sum to HANDSHAKE_LEN");
}

int main(void) {
    test_handshake_build_layout();
    test_handshake_roundtrip();
    test_handshake_rejects_wrong_pstrlen();
    test_handshake_rejects_wrong_protocol_string();
    test_handshake_rejects_mismatched_info_hash();
    test_handshake_len_is_68();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
