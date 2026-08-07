#define _POSIX_C_SOURCE 200809L

#include "../src/piece.h"
#include "../src/message.h"
#include "../src/sha1.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(cond, msg) do { \
    tests_run++; \
    if (!(cond)) { \
        tests_failed++; \
        printf("FAIL: %s (line %d)\n", msg, __LINE__); \
    } \
} while (0)

static void make_socket_pair(int fds[2]) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        fprintf(stderr, "socketpair() failed, aborting tests\n");
        exit(1);
    }

    /* Some tests queue up several messages -- including a full 16KB
     * block -- on one end of the pair before piece_download() ever
     * starts reading the other end. AF_UNIX stream sockets have a
     * finite kernel buffer (Linux defaults to ~208KB, but macOS
     * defaults to just 8KB), so without this, message_send() can
     * block forever waiting for a reader that hasn't started yet.
     * Bump both directions well past the largest burst we send
     * (~20KB) so the test setup never depends on send/recv being
     * interleaved just right. */
    int bufsize = 262144; /* 256KB */
    setsockopt(fds[0], SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
    setsockopt(fds[0], SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
    setsockopt(fds[1], SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
    setsockopt(fds[1], SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
}

static peer_conn_t make_unchoked_conn(int fd) {
    peer_conn_t conn;
    conn.fd = fd;
    memset(conn.peer_id, 0, PEER_ID_LEN);
    conn.am_choking = 1;
    conn.am_interested = 1;
    conn.peer_choking = 0; /* already unchoked -- piece_download requires this */
    conn.peer_interested = 0;
    return conn;
}

static void put_be32(unsigned char *out, uint32_t v) {
    out[0] = (unsigned char)(v >> 24);
    out[1] = (unsigned char)(v >> 16);
    out[2] = (unsigned char)(v >> 8);
    out[3] = (unsigned char)(v);
}

/* Builds a 'piece' message payload (index + begin + block) and sends it. */
static void send_piece_message(int fd, uint32_t index, uint32_t begin,
                                const unsigned char *block, size_t block_len) {
    unsigned char *payload = malloc(8 + block_len);
    put_be32(payload, index);
    put_be32(payload + 4, begin);
    memcpy(payload + 8, block, block_len);
    message_send(fd, MSG_PIECE, payload, 8 + block_len);
    free(payload);
}

/* Deterministic, reproducible "piece content" for a given length. */
static void fill_pattern(unsigned char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] = (unsigned char)((i * 37 + 11) & 0xFF);
    }
}

static void test_download_two_block_piece_with_noise(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    const size_t piece_len = 20000; /* two blocks: 16384 + 3616 */
    unsigned char *piece_data = malloc(piece_len);
    fill_pattern(piece_data, piece_len);

    unsigned char expected_hash[20];
    sha1_hash(piece_data, piece_len, expected_hash);

    /* stage: noise, block 0, more noise, block 1 */
    message_send(fake_peer_fd, MSG_BITFIELD, (unsigned char[]){0xFF}, 1);
    send_piece_message(fake_peer_fd, 0, 0, piece_data, 16384);
    message_send(fake_peer_fd, MSG_HAVE, (unsigned char[]){0, 0, 0, 5}, 4);
    send_piece_message(fake_peer_fd, 0, 16384, piece_data + 16384, piece_len - 16384);

    peer_conn_t conn = make_unchoked_conn(conn_fd);
    unsigned char *out_buf = malloc(piece_len);
    const char *err = NULL;

    int ok = piece_download(&conn, 0, (uint32_t)piece_len, expected_hash, out_buf, &err);
    CHECK(ok == 1, err ? err : "should download and verify successfully");
    CHECK(memcmp(out_buf, piece_data, piece_len) == 0, "reconstructed piece should match original");

    /* verify the two request messages we actually sent */
    message_t req1, req2;
    const char *rerr = NULL;
    CHECK(message_read(fake_peer_fd, &req1, &rerr) == 1, "should have sent a request");
    CHECK(req1.id == MSG_REQUEST, "first message should be a request");
    if (req1.id == MSG_REQUEST) {
        uint32_t idx = ((uint32_t)req1.payload[0] << 24) | ((uint32_t)req1.payload[1] << 16) |
                       ((uint32_t)req1.payload[2] << 8) | req1.payload[3];
        uint32_t begin = ((uint32_t)req1.payload[4] << 24) | ((uint32_t)req1.payload[5] << 16) |
                          ((uint32_t)req1.payload[6] << 8) | req1.payload[7];
        uint32_t length = ((uint32_t)req1.payload[8] << 24) | ((uint32_t)req1.payload[9] << 16) |
                           ((uint32_t)req1.payload[10] << 8) | req1.payload[11];
        CHECK(idx == 0 && begin == 0 && length == 16384, "first request should ask for block 0");
    }
    message_free(&req1);

    CHECK(message_read(fake_peer_fd, &req2, &rerr) == 1, "should have sent a second request");
    if (req2.id == MSG_REQUEST) {
        uint32_t begin = ((uint32_t)req2.payload[4] << 24) | ((uint32_t)req2.payload[5] << 16) |
                          ((uint32_t)req2.payload[6] << 8) | req2.payload[7];
        CHECK(begin == 16384, "second request should ask for the block at offset 16384");
    }
    message_free(&req2);

    free(piece_data);
    free(out_buf);
    close(conn_fd);
    close(fake_peer_fd);
}

static void test_hash_mismatch_is_detected(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    const size_t piece_len = 100;
    unsigned char correct_data[100];
    fill_pattern(correct_data, piece_len);

    unsigned char expected_hash[20];
    sha1_hash(correct_data, piece_len, expected_hash);

    /* send back DIFFERENT data (still the right index/offset/length shape) */
    unsigned char wrong_data[100];
    memset(wrong_data, 0xAB, piece_len);
    send_piece_message(fake_peer_fd, 0, 0, wrong_data, piece_len);

    peer_conn_t conn = make_unchoked_conn(conn_fd);
    unsigned char out_buf[100];
    const char *err = NULL;

    int ok = piece_download(&conn, 0, (uint32_t)piece_len, expected_hash, out_buf, &err);
    CHECK(ok == 0, "should fail when hash doesn't match");
    CHECK(err != NULL && strstr(err, "hash") != NULL, "error should mention hash verification");

    close(conn_fd);
    close(fake_peer_fd);
}

static void test_choked_upfront_refuses_to_download(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    peer_conn_t conn = make_unchoked_conn(conn_fd);
    conn.peer_choking = 1; /* still choked */

    unsigned char out_buf[100];
    unsigned char dummy_hash[20] = {0};
    const char *err = NULL;

    int ok = piece_download(&conn, 0, 100, dummy_hash, out_buf, &err);
    CHECK(ok == 0, "should refuse to download while choked");
    CHECK(err != NULL, "should set an error message");

    close(conn_fd);
    close(fake_peer_fd);
}

static void test_peer_chokes_mid_download(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    const size_t piece_len = 20000; /* two blocks */

    /* first block arrives fine, then instead of the second block, the
     * peer sends choke */
    unsigned char block0[16384];
    fill_pattern(block0, sizeof(block0));
    send_piece_message(fake_peer_fd, 0, 0, block0, sizeof(block0));
    message_send(fake_peer_fd, MSG_CHOKE, NULL, 0);

    peer_conn_t conn = make_unchoked_conn(conn_fd);
    unsigned char *out_buf = malloc(piece_len);
    unsigned char dummy_hash[20] = {0};
    const char *err = NULL;

    int ok = piece_download(&conn, 0, (uint32_t)piece_len, dummy_hash, out_buf, &err);
    CHECK(ok == 0, "should fail when peer chokes mid-download");
    CHECK(err != NULL && strstr(err, "choked") != NULL, "error should mention choking");
    CHECK(conn.peer_choking == 1, "peer_choking flag should reflect the choke we received");

    free(out_buf);
    close(conn_fd);
    close(fake_peer_fd);
}

static void test_ignores_stale_or_mismatched_block(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    const size_t piece_len = 100;
    unsigned char correct_data[100];
    fill_pattern(correct_data, piece_len);

    unsigned char expected_hash[20];
    sha1_hash(correct_data, piece_len, expected_hash);

    /* a stale block for the WRONG piece index first, then the real one */
    unsigned char stale_data[100];
    memset(stale_data, 0x99, piece_len);
    send_piece_message(fake_peer_fd, 7 /* wrong index */, 0, stale_data, piece_len);
    send_piece_message(fake_peer_fd, 0, 0, correct_data, piece_len);

    peer_conn_t conn = make_unchoked_conn(conn_fd);
    unsigned char out_buf[100];
    const char *err = NULL;

    int ok = piece_download(&conn, 0, (uint32_t)piece_len, expected_hash, out_buf, &err);
    CHECK(ok == 1, err ? err : "should succeed by ignoring the stale block and using the real one");
    CHECK(memcmp(out_buf, correct_data, piece_len) == 0, "should reconstruct from the correct block");

    close(conn_fd);
    close(fake_peer_fd);
}

int main(void) {
    test_download_two_block_piece_with_noise();
    test_hash_mismatch_is_detected();
    test_choked_upfront_refuses_to_download();
    test_peer_chokes_mid_download();
    test_ignores_stale_or_mismatched_block();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}