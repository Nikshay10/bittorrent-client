#define _POSIX_C_SOURCE 200809L

#include "../src/message.h"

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

/* A connected pair of file descriptors that behave like a real
 * connected TCP socket for send()/recv() purposes -- lets us exercise
 * the real message_send()/message_read() code without a real network. */
static void make_socket_pair(int fds[2]) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        fprintf(stderr, "socketpair() failed, aborting tests\n");
        exit(1);
    }
}

static void test_send_read_payloadless_message(void) {
    int fds[2];
    make_socket_pair(fds);

    CHECK(message_send(fds[0], MSG_INTERESTED, NULL, 0) == 0, "should send interested");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 1, err ? err : "should read interested");
    CHECK(msg.id == MSG_INTERESTED, "id should be MSG_INTERESTED");
    CHECK(msg.payload == NULL, "payload should be NULL for interested");
    CHECK(msg.payload_len == 0, "payload_len should be 0 for interested");
    message_free(&msg);

    close(fds[0]);
    close(fds[1]);
}

static void test_send_read_have_message(void) {
    int fds[2];
    make_socket_pair(fds);

    unsigned char piece_index[4] = {0x00, 0x00, 0x00, 0x07}; /* piece 7, big-endian */
    CHECK(message_send(fds[0], MSG_HAVE, piece_index, 4) == 0, "should send have");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 1, err ? err : "should read have");
    CHECK(msg.id == MSG_HAVE, "id should be MSG_HAVE");
    CHECK(msg.payload_len == 4, "have payload should be 4 bytes");
    CHECK(memcmp(msg.payload, piece_index, 4) == 0, "have payload should carry the piece index");
    message_free(&msg);

    close(fds[0]);
    close(fds[1]);
}

static void test_send_read_bitfield_message(void) {
    int fds[2];
    make_socket_pair(fds);

    unsigned char bitfield[] = {0xFF, 0x0F, 0xA3};
    CHECK(message_send(fds[0], MSG_BITFIELD, bitfield, sizeof(bitfield)) == 0,
          "should send bitfield");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 1, err ? err : "should read bitfield");
    CHECK(msg.id == MSG_BITFIELD, "id should be MSG_BITFIELD");
    CHECK(msg.payload_len == sizeof(bitfield), "bitfield payload length should match");
    CHECK(memcmp(msg.payload, bitfield, sizeof(bitfield)) == 0, "bitfield bytes should match");
    message_free(&msg);

    close(fds[0]);
    close(fds[1]);
}

static void test_send_read_keepalive(void) {
    int fds[2];
    make_socket_pair(fds);

    CHECK(message_send(fds[0], MSG_KEEPALIVE, NULL, 0) == 0, "should send keep-alive");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 1, err ? err : "should read keep-alive");
    CHECK(msg.id == MSG_KEEPALIVE, "id should be MSG_KEEPALIVE");
    CHECK(msg.payload == NULL, "keep-alive should have no payload");
    message_free(&msg);

    close(fds[0]);
    close(fds[1]);
}

static void test_read_rejects_unknown_message_id(void) {
    int fds[2];
    make_socket_pair(fds);

    /* hand-craft a malformed message: length=1, id=99 (not a real id) */
    unsigned char raw[] = {0x00, 0x00, 0x00, 0x01, 99};
    CHECK(send(fds[0], raw, sizeof(raw), 0) == (ssize_t)sizeof(raw), "should send raw bytes");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 0, "should reject an unrecognized message id");
    CHECK(err != NULL, "should set an error message");

    close(fds[0]);
    close(fds[1]);
}

static void test_read_fails_on_closed_connection(void) {
    int fds[2];
    make_socket_pair(fds);
    close(fds[0]); /* close the writing end before anything is sent */

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 0, "should fail reading from a closed connection");
    CHECK(err != NULL, "should set an error message");

    close(fds[1]);
}

static void test_read_rejects_oversized_length_prefix(void) {
    int fds[2];
    make_socket_pair(fds);

    /* a length prefix well beyond MAX_MESSAGE_LEN (1 MiB) */
    unsigned char raw[4] = {0x7F, 0xFF, 0xFF, 0xFF};
    CHECK(send(fds[0], raw, sizeof(raw), 0) == (ssize_t)sizeof(raw), "should send raw bytes");

    message_t msg;
    const char *err = NULL;
    CHECK(message_read(fds[1], &msg, &err) == 0, "should reject an unreasonably large length prefix");
    CHECK(err != NULL, "should set an error message");

    close(fds[0]);
    close(fds[1]);
}

static void test_message_id_name(void) {
    CHECK(strcmp(message_id_name(MSG_CHOKE), "choke") == 0, "name for choke");
    CHECK(strcmp(message_id_name(MSG_UNCHOKE), "unchoke") == 0, "name for unchoke");
    CHECK(strcmp(message_id_name(MSG_KEEPALIVE), "keep-alive") == 0, "name for keep-alive");
}

static void test_multiple_messages_in_sequence(void) {
    /* simulates a realistic burst: bitfield, then unchoke, then have */
    int fds[2];
    make_socket_pair(fds);

    unsigned char bitfield[] = {0xC0};
    unsigned char have_payload[4] = {0, 0, 0, 3};

    message_send(fds[0], MSG_BITFIELD, bitfield, sizeof(bitfield));
    message_send(fds[0], MSG_UNCHOKE, NULL, 0);
    message_send(fds[0], MSG_HAVE, have_payload, 4);

    const char *err = NULL;
    message_t m1, m2, m3;

    CHECK(message_read(fds[1], &m1, &err) == 1, "should read first message");
    CHECK(m1.id == MSG_BITFIELD, "first should be bitfield");
    message_free(&m1);

    CHECK(message_read(fds[1], &m2, &err) == 1, "should read second message");
    CHECK(m2.id == MSG_UNCHOKE, "second should be unchoke");
    message_free(&m2);

    CHECK(message_read(fds[1], &m3, &err) == 1, "should read third message");
    CHECK(m3.id == MSG_HAVE, "third should be have");
    CHECK(memcmp(m3.payload, have_payload, 4) == 0, "have payload should match");
    message_free(&m3);

    close(fds[0]);
    close(fds[1]);
}

int main(void) {
    test_send_read_payloadless_message();
    test_send_read_have_message();
    test_send_read_bitfield_message();
    test_send_read_keepalive();
    test_read_rejects_unknown_message_id();
    test_read_fails_on_closed_connection();
    test_read_rejects_oversized_length_prefix();
    test_message_id_name();
    test_multiple_messages_in_sequence();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
