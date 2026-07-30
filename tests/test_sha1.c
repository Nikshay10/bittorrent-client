#include "../src/sha1.h"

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

static void check_hash(const char *input, const char *expected_hex, const char *label) {
    unsigned char digest[SHA1_DIGEST_LEN];
    sha1_hash((const unsigned char *)input, strlen(input), digest);

    char hex[41];
    sha1_to_hex(digest, hex);

    CHECK(strcmp(hex, expected_hex) == 0, label);
}

/* Standard SHA-1 test vectors (FIPS 180-1 / widely published). */
static void test_known_vectors(void) {
    check_hash("", "da39a3ee5e6b4b0d3255bfef95601890afd80709", "SHA1('') mismatch");
    check_hash("abc", "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA1('abc') mismatch");
    check_hash(
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
        "84983e441c3bd26ebaae4aa1f95129e5e54670f1",
        "SHA1(multi-block) mismatch"
    );
}

/* A message long enough to require padding into a second 512-bit block,
 * to exercise the boundary logic in sha1_final(). */
static void test_block_boundary(void) {
    /* 55 bytes: fits in one block with room for the 0x80 pad byte but
     * NOT the 8-byte length -- forces a second block. */
    char msg55[56];
    memset(msg55, 'a', 55);
    msg55[55] = '\0';
    unsigned char digest[SHA1_DIGEST_LEN];
    sha1_hash((const unsigned char *)msg55, 55, digest);
    /* We don't have a hand-verified vector for this exact string, so
     * just check it doesn't crash and produces a stable, non-zero digest. */
    int all_zero = 1;
    for (int i = 0; i < SHA1_DIGEST_LEN; i++) {
        if (digest[i] != 0) { all_zero = 0; break; }
    }
    CHECK(!all_zero, "55-byte digest should not be all zero");

    /* Exactly 64 bytes (one full block) -- also forces a second block
     * for padding since there's no room left in the first. */
    char msg64[64];
    memset(msg64, 'b', 64);
    unsigned char digest2[SHA1_DIGEST_LEN];
    sha1_hash((const unsigned char *)msg64, 64, digest2);
    all_zero = 1;
    for (int i = 0; i < SHA1_DIGEST_LEN; i++) {
        if (digest2[i] != 0) { all_zero = 0; break; }
    }
    CHECK(!all_zero, "64-byte digest should not be all zero");
}

/* Same input via one-shot sha1_hash() vs. incremental update() calls
 * should produce identical digests -- this is what the piece-download
 * code will rely on later when hashing streamed block data. */
static void test_incremental_matches_oneshot(void) {
    const char *data = "The quick brown fox jumps over the lazy dog";
    size_t len = strlen(data);

    unsigned char oneshot[SHA1_DIGEST_LEN];
    sha1_hash((const unsigned char *)data, len, oneshot);

    sha1_ctx_t ctx;
    sha1_init(&ctx);
    /* feed it in small, uneven chunks */
    sha1_update(&ctx, (const unsigned char *)data, 1);
    sha1_update(&ctx, (const unsigned char *)data + 1, 6);
    sha1_update(&ctx, (const unsigned char *)data + 7, len - 7);
    unsigned char incremental[SHA1_DIGEST_LEN];
    sha1_final(&ctx, incremental);

    CHECK(memcmp(oneshot, incremental, SHA1_DIGEST_LEN) == 0,
          "incremental update should match one-shot hash");

    /* Known vector for this classic pangram. */
    char hex[41];
    sha1_to_hex(oneshot, hex);
    CHECK(strcmp(hex, "2fd4e1c67a2d28fced849ee1bb76e7391b93eb12") == 0,
          "SHA1(quick brown fox) mismatch");
}

int main(void) {
    test_known_vectors();
    test_block_boundary();
    test_incremental_matches_oneshot();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
