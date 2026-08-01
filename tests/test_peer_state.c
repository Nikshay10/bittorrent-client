#define _POSIX_C_SOURCE 200809L

#include "../src/peer.h"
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

static void make_socket_pair(int fds[2]) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        fprintf(stderr, "socketpair() failed, aborting tests\n");
        exit(1);
    }
}

static peer_conn_t make_fresh_conn(int fd) {
    peer_conn_t conn;
    conn.fd = fd;
    memset(conn.peer_id, 0, PEER_ID_LEN);
    conn.am_choking = 1;
    conn.am_interested = 0;
    conn.peer_choking = 1;
    conn.peer_interested = 0;
    return conn;
}

/*
 * Because both ends of a socketpair have their own independent kernel
 * buffer, we can pre-load the "remote peer" side's outgoing messages
 * *before* calling peer_wait_for_unchoke() -- no threads or real
 * concurrency needed. peer_wait_for_unchoke() will send 'interested'
 * (landing in the OTHER buffer, which we check afterward) and then
 * read back exactly what we staged here.
 */

static void test_unchoke_after_some_noise(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    unsigned char bitfield[] = {0xFF, 0x00};
    message_send(fake_peer_fd, MSG_BITFIELD, bitfield, sizeof(bitfield));
    message_send(fake_peer_fd, MSG_CHOKE, NULL, 0); /* redundant choke, still choked */
    message_send(fake_peer_fd, MSG_HAVE, (unsigned char[]){0, 0, 0, 2}, 4);
    message_send(fake_peer_fd, MSG_UNCHOKE, NULL, 0);

    peer_conn_t conn = make_fresh_conn(conn_fd);
    const char *err = NULL;
    int unchoked = peer_wait_for_unchoke(&conn, 10, &err);

    CHECK(unchoked == 1, err ? err : "should end up unchoked");
    CHECK(conn.am_interested == 1, "am_interested should be set after sending interested");
    CHECK(conn.peer_choking == 0, "peer_choking should be cleared once unchoke arrives");

    /* verify we actually sent 'interested' on the wire */
    message_t sent;
    const char *read_err = NULL;
    CHECK(message_read(fake_peer_fd, &sent, &read_err) == 1, "should have sent something");
    CHECK(sent.id == MSG_INTERESTED, "the message we sent should be 'interested'");
    message_free(&sent);

    close(conn_fd);
    close(fake_peer_fd);
}

static void test_gives_up_after_max_messages_if_never_unchoked(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    /* peer just keeps choking us, never sends unchoke */
    for (int i = 0; i < 5; i++) {
        message_send(fake_peer_fd, MSG_CHOKE, NULL, 0);
    }

    peer_conn_t conn = make_fresh_conn(conn_fd);
    const char *err = NULL;
    int unchoked = peer_wait_for_unchoke(&conn, 5, &err);

    CHECK(unchoked == 0, "should give up, still choked");
    CHECK(conn.peer_choking == 1, "peer_choking should remain 1");
    CHECK(conn.am_interested == 1, "we should still have sent interested regardless");

    close(conn_fd);
    close(fake_peer_fd);
}

static void test_tracks_peer_interested_flag(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    message_send(fake_peer_fd, MSG_INTERESTED, NULL, 0);
    message_send(fake_peer_fd, MSG_UNCHOKE, NULL, 0);

    peer_conn_t conn = make_fresh_conn(conn_fd);
    const char *err = NULL;
    int unchoked = peer_wait_for_unchoke(&conn, 10, &err);

    CHECK(unchoked == 1, err ? err : "should unchoke");
    CHECK(conn.peer_interested == 1, "peer_interested should be set from their 'interested' message");

    close(conn_fd);
    close(fake_peer_fd);
}

static void test_hard_failure_on_connection_closed(void) {
    int fds[2];
    make_socket_pair(fds);
    int conn_fd = fds[0];
    int fake_peer_fd = fds[1];

    close(fake_peer_fd); /* peer vanishes before sending anything back */

    peer_conn_t conn = make_fresh_conn(conn_fd);
    const char *err = NULL;
    int unchoked = peer_wait_for_unchoke(&conn, 10, &err);

    CHECK(unchoked == 0, "should fail, not unchoked");
    CHECK(err != NULL, "should set an error message on a hard read failure");

    close(conn_fd);
}

int main(void) {
    test_unchoke_after_some_noise();
    test_gives_up_after_max_messages_if_never_unchoked();
    test_tracks_peer_interested_flag();
    test_hard_failure_on_connection_closed();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
