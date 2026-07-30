#ifndef SHA1_H
#define SHA1_H

#include <stddef.h>
#include <stdint.h>

#define SHA1_DIGEST_LEN 20

/*
 * Minimal streaming SHA-1 implementation (FIPS 180-1), written from
 * scratch so the client has no external crypto dependency. Used to
 * compute the BitTorrent info_hash (SHA-1 over the bencoded info dict)
 * and, later, to verify downloaded pieces against their expected hash.
 *
 * Not constant-time and not intended for anything security-sensitive
 * beyond BitTorrent's own use of SHA-1 as a content checksum.
 */
typedef struct {
    uint32_t state[5];
    uint64_t bit_count;       /* total message length in bits, tracked separately from padding */
    unsigned char buffer[64]; /* partial 512-bit block */
    size_t buffer_len;        /* bytes currently in buffer, 0..63 */
} sha1_ctx_t;

void sha1_init(sha1_ctx_t *ctx);
void sha1_update(sha1_ctx_t *ctx, const unsigned char *data, size_t len);
void sha1_final(sha1_ctx_t *ctx, unsigned char digest[SHA1_DIGEST_LEN]);

/* Convenience: hash a single buffer in one call. */
void sha1_hash(const unsigned char *data, size_t len, unsigned char digest[SHA1_DIGEST_LEN]);

/* Convenience: render a digest as a lowercase hex string (needs 41 bytes
 * including the NUL terminator). */
void sha1_to_hex(const unsigned char digest[SHA1_DIGEST_LEN], char hex_out[41]);

#endif /* SHA1_H */
