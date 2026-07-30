#include "sha1.h"

#include <string.h>
#include <stdio.h>

static uint32_t rotl32(uint32_t x, int n) {
    return (x << n) | (x >> (32 - n));
}

static void sha1_process_block(sha1_ctx_t *ctx, const unsigned char block[64]) {
    uint32_t w[80];

    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; i++) {
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    uint32_t a = ctx->state[0];
    uint32_t b = ctx->state[1];
    uint32_t c = ctx->state[2];
    uint32_t d = ctx->state[3];
    uint32_t e = ctx->state[4];

    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }

        uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotl32(b, 30);
        b = a;
        a = temp;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
}

/* Buffers raw bytes and processes full 64-byte blocks as they fill up.
 * Does NOT touch bit_count -- callers decide whether the bytes being
 * added count toward the message length (real data) or not (padding). */
static void sha1_buffer_bytes(sha1_ctx_t *ctx, const unsigned char *data, size_t len) {
    while (len > 0) {
        size_t space = 64 - ctx->buffer_len;
        size_t take = (len < space) ? len : space;

        memcpy(ctx->buffer + ctx->buffer_len, data, take);
        ctx->buffer_len += take;
        data += take;
        len -= take;

        if (ctx->buffer_len == 64) {
            sha1_process_block(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }
}

void sha1_init(sha1_ctx_t *ctx) {
    ctx->state[0] = 0x67452301u;
    ctx->state[1] = 0xEFCDAB89u;
    ctx->state[2] = 0x98BADCFEu;
    ctx->state[3] = 0x10325476u;
    ctx->state[4] = 0xC3D2E1F0u;
    ctx->bit_count = 0;
    ctx->buffer_len = 0;
}

void sha1_update(sha1_ctx_t *ctx, const unsigned char *data, size_t len) {
    ctx->bit_count += (uint64_t)len * 8;
    sha1_buffer_bytes(ctx, data, len);
}

void sha1_final(sha1_ctx_t *ctx, unsigned char digest[SHA1_DIGEST_LEN]) {
    uint64_t original_bit_count = ctx->bit_count;

    /* Append the mandatory '1' bit. Since we're always byte-aligned,
     * that's a single 0x80 byte. This does NOT count toward bit_count. */
    static const unsigned char pad_one = 0x80;
    sha1_buffer_bytes(ctx, &pad_one, 1);

    /* Pad with zero bytes until buffer_len == 56 (mod 64), leaving
     * exactly 8 bytes at the end of the final block for the length. */
    static const unsigned char zero = 0x00;
    while (ctx->buffer_len != 56) {
        sha1_buffer_bytes(ctx, &zero, 1);
    }

    /* Append the original message length in bits, big-endian, 64-bit. */
    unsigned char len_bytes[8];
    for (int i = 0; i < 8; i++) {
        len_bytes[i] = (unsigned char)(original_bit_count >> (56 - 8 * i));
    }
    sha1_buffer_bytes(ctx, len_bytes, 8);

    for (int i = 0; i < 5; i++) {
        digest[i * 4]     = (unsigned char)(ctx->state[i] >> 24);
        digest[i * 4 + 1] = (unsigned char)(ctx->state[i] >> 16);
        digest[i * 4 + 2] = (unsigned char)(ctx->state[i] >> 8);
        digest[i * 4 + 3] = (unsigned char)(ctx->state[i]);
    }
}

void sha1_hash(const unsigned char *data, size_t len, unsigned char digest[SHA1_DIGEST_LEN]) {
    sha1_ctx_t ctx;
    sha1_init(&ctx);
    sha1_update(&ctx, data, len);
    sha1_final(&ctx, digest);
}

void sha1_to_hex(const unsigned char digest[SHA1_DIGEST_LEN], char hex_out[41]) {
    static const char hex_digits[] = "0123456789abcdef";
    for (int i = 0; i < SHA1_DIGEST_LEN; i++) {
        hex_out[i * 2]     = hex_digits[(digest[i] >> 4) & 0xF];
        hex_out[i * 2 + 1] = hex_digits[digest[i] & 0xF];
    }
    hex_out[40] = '\0';
}
