#define _POSIX_C_SOURCE 200809L

#include "../src/piecemgr.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

/* 5 pieces of 10 bytes each, last piece only 6 bytes -- exercises the
 * "last piece is shorter" logic without needing a real .torrent file. */
#define PIECE_LEN 10
#define NUM_PIECES 5
#define TOTAL_LEN 46LL /* 4*10 + 6 */

static torrent_t make_test_torrent(void) {
    torrent_t t;
    memset(&t, 0, sizeof(t));
    t.announce = NULL;
    t.name = NULL;
    t.length = TOTAL_LEN;
    t.piece_length = PIECE_LEN;
    t.num_pieces = NUM_PIECES;
    t.piece_hashes = NULL; /* piecemgr never dereferences this */
    return t;
}

static int make_tmp_fd(long long size) {
    char path[] = "/tmp/piecemgr_test_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        fprintf(stderr, "mkstemp failed, aborting tests\n");
        exit(1);
    }
    unlink(path); /* fd stays valid until closed; no leftover file */
    if (ftruncate(fd, (off_t)size) != 0) {
        fprintf(stderr, "ftruncate failed, aborting tests\n");
        exit(1);
    }
    return fd;
}

static void test_piece_length_last_piece_shorter(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);
    CHECK(pm != NULL, "piecemgr_create should succeed");

    CHECK(piecemgr_piece_length(pm, 0) == PIECE_LEN, "piece 0 should be full length");
    CHECK(piecemgr_piece_length(pm, 3) == PIECE_LEN, "piece 3 should be full length");
    CHECK(piecemgr_piece_length(pm, 4) == 6, "last piece should be the short remainder");

    piecemgr_free(pm);
    close(fd);
}

static void test_claim_hands_out_each_piece_once(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);

    int seen[NUM_PIECES] = {0};
    for (int i = 0; i < NUM_PIECES; i++) {
        uint32_t idx, len;
        int ok = piecemgr_claim_piece(pm, &idx, &len);
        CHECK(ok, "claim should succeed while pieces remain");
        CHECK(idx < NUM_PIECES, "claimed index should be in range");
        CHECK(!seen[idx], "each piece should only be claimed once");
        seen[idx] = 1;
    }
    for (int i = 0; i < NUM_PIECES; i++) {
        CHECK(seen[i], "every piece should have been claimed exactly once");
    }

    uint32_t idx, len;
    CHECK(piecemgr_claim_piece(pm, &idx, &len) == 0,
          "claiming after every piece is claimed should fail");

    piecemgr_free(pm);
    close(fd);
}

static void test_release_makes_piece_claimable_again(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);

    uint32_t idx, len;
    CHECK(piecemgr_claim_piece(pm, &idx, &len), "first claim should succeed");
    piecemgr_release_piece(pm, idx);

    uint32_t idx2, len2;
    int reclaimed = 0;
    for (int i = 0; i < NUM_PIECES && !reclaimed; i++) {
        if (!piecemgr_claim_piece(pm, &idx2, &len2)) break;
        if (idx2 == idx) reclaimed = 1;
    }
    CHECK(reclaimed, "a released piece should become claimable again");

    piecemgr_free(pm);
    close(fd);
}

static void test_complete_writes_correct_offset_and_marks_done(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);

    /* Claim and complete piece index 2 specifically (not the first
     * one claimed) to prove the write lands at the right offset --
     * 2 * PIECE_LEN, not wherever the previous piece happened to end. */
    uint32_t idx, len;
    int found_two = 0;
    for (;;) {
        if (!piecemgr_claim_piece(pm, &idx, &len)) break;
        if (idx == 2) {
            found_two = 1;
            break;
        }
    }
    CHECK(found_two, "should be able to claim piece 2");
    CHECK(len == PIECE_LEN, "piece 2 should be full length");

    unsigned char data[PIECE_LEN];
    memset(data, 0xAB, sizeof(data));

    const char *err = NULL;
    int ok = piecemgr_complete_piece(pm, idx, data, len, &err);
    CHECK(ok, err ? err : "complete_piece should succeed");
    CHECK(piecemgr_num_done(pm) == 1, "num_done should be 1 after completing one piece");
    CHECK(!piecemgr_is_complete(pm), "should not be complete with only 1/5 pieces done");

    unsigned char readback[PIECE_LEN];
    ssize_t n = pread(fd, readback, sizeof(readback), (off_t)2 * PIECE_LEN);
    CHECK(n == PIECE_LEN, "pread should read the full piece back");
    CHECK(memcmp(readback, data, PIECE_LEN) == 0, "bytes on disk should match at the piece-2 offset");

    /* Make sure neighboring bytes (piece 1 and piece 3's region) are
     * still zero -- i.e. we didn't write past our own piece's bounds. */
    unsigned char neighbor[PIECE_LEN];
    n = pread(fd, neighbor, sizeof(neighbor), (off_t)1 * PIECE_LEN);
    CHECK(n == PIECE_LEN, "pread of neighboring piece should succeed");
    unsigned char zeros[PIECE_LEN] = {0};
    CHECK(memcmp(neighbor, zeros, PIECE_LEN) == 0, "writing piece 2 should not touch piece 1's bytes");

    piecemgr_free(pm);
    close(fd);
}

static void test_all_pieces_done_marks_complete(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);

    unsigned char data[PIECE_LEN];
    memset(data, 0x11, sizeof(data));

    for (;;) {
        uint32_t idx, len;
        if (!piecemgr_claim_piece(pm, &idx, &len)) break;
        const char *err = NULL;
        int ok = piecemgr_complete_piece(pm, idx, data, len, &err);
        CHECK(ok, err ? err : "complete_piece should succeed for every piece");
    }

    CHECK(piecemgr_num_done(pm) == NUM_PIECES, "all pieces should be done");
    CHECK(piecemgr_is_complete(pm), "manager should report complete once every piece is done");

    piecemgr_free(pm);
    close(fd);
}

/* --- concurrency: many threads racing to claim pieces from the same
 * manager should never double-claim a piece or lose one. --- */

typedef struct {
    piecemgr_t *pm;
    int claimed_indices[NUM_PIECES]; /* -1 if this thread never got a piece */
    int num_claimed;
} claimer_arg_t;

static void *claimer_thread(void *arg) {
    claimer_arg_t *a = (claimer_arg_t *)arg;
    a->num_claimed = 0;
    for (;;) {
        uint32_t idx, len;
        if (!piecemgr_claim_piece(a->pm, &idx, &len)) break;
        a->claimed_indices[a->num_claimed++] = (int)idx;
        /* Simulate doing some work so other threads have a chance to
         * race with this one before it claims again. */
        struct timespec ts = {0, 1000000}; /* 1ms */
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void test_concurrent_claims_never_double_claim(void) {
    torrent_t t = make_test_torrent();
    int fd = make_tmp_fd(t.length);
    piecemgr_t *pm = piecemgr_create(&t, fd);

    #define NUM_THREADS 8
    pthread_t threads[NUM_THREADS];
    claimer_arg_t args[NUM_THREADS];

    for (int i = 0; i < NUM_THREADS; i++) {
        args[i].pm = pm;
        pthread_create(&threads[i], NULL, claimer_thread, &args[i]);
    }
    for (int i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    int seen_count[NUM_PIECES] = {0};
    int total_claimed = 0;
    for (int i = 0; i < NUM_THREADS; i++) {
        total_claimed += args[i].num_claimed;
        for (int j = 0; j < args[i].num_claimed; j++) {
            seen_count[args[i].claimed_indices[j]]++;
        }
    }

    CHECK(total_claimed == NUM_PIECES, "total pieces claimed across all threads should equal NUM_PIECES");
    for (int i = 0; i < NUM_PIECES; i++) {
        CHECK(seen_count[i] == 1, "each piece should be claimed by exactly one thread, exactly once");
    }

    piecemgr_free(pm);
    close(fd);
    #undef NUM_THREADS
}

int main(void) {
    test_piece_length_last_piece_shorter();
    test_claim_hands_out_each_piece_once();
    test_release_makes_piece_claimable_again();
    test_complete_writes_correct_offset_and_marks_done();
    test_all_pieces_done_marks_complete();
    test_concurrent_claims_never_double_claim();

    printf("%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
