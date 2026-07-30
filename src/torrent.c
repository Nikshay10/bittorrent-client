#include "torrent.h"
#include "bencode.h"
#include "sha1.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long size = ftell(f);
    if (size < 0) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }

    char *buf = malloc(size > 0 ? (size_t)size : 1);
    if (!buf) { fclose(f); return NULL; }

    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { free(buf); return NULL; }

    *out_len = (size_t)size;
    return buf;
}

/* Copy a bencoded byte string into a fresh, NUL-terminated C string.
 * (Torrent string fields like 'announce' and 'name' are text in
 * practice, even though bencode strings are technically raw bytes.) */
static char *dup_bencode_str(const bencode_value_t *v) {
    if (!v || v->type != BEN_STR) return NULL;
    char *s = malloc(v->as.string.len + 1);
    if (!s) return NULL;
    memcpy(s, v->as.string.data, v->as.string.len);
    s[v->as.string.len] = '\0';
    return s;
}

void torrent_free(torrent_t *t) {
    if (!t) return;
    free(t->announce);
    free(t->name);
    free(t->piece_hashes);
    free(t);
}

torrent_t *torrent_load(const char *path, const char **err) {
    char *file_buf = NULL;
    bencode_value_t *root = NULL;
    size_t file_len = 0;

    torrent_t *t = calloc(1, sizeof(*t));
    if (!t) {
        if (err) *err = "out of memory";
        return NULL;
    }

    file_buf = read_file(path, &file_len);
    if (!file_buf) {
        if (err) *err = "could not read file";
        goto fail;
    }

    root = bencode_parse_buffer(file_buf, file_len);
    if (!root) {
        if (err) *err = "file is not valid bencode";
        goto fail;
    }
    if (root->type != BEN_DICT) {
        if (err) *err = "top-level bencode value is not a dictionary";
        goto fail;
    }

    bencode_value_t *announce = bencode_dict_get(root, "announce");
    if (!announce || announce->type != BEN_STR) {
        if (err) *err = "missing or invalid 'announce'";
        goto fail;
    }
    t->announce = dup_bencode_str(announce);
    if (!t->announce) {
        if (err) *err = "out of memory copying announce";
        goto fail;
    }

    bencode_value_t *info = bencode_dict_get(root, "info");
    if (!info || info->type != BEN_DICT) {
        if (err) *err = "missing or invalid 'info' dictionary";
        goto fail;
    }

    if (bencode_dict_get(info, "files")) {
        if (err) *err = "multi-file torrents are not supported (single-file only)";
        goto fail;
    }

    bencode_value_t *name = bencode_dict_get(info, "name");
    if (!name || name->type != BEN_STR) {
        if (err) *err = "missing or invalid 'info.name'";
        goto fail;
    }
    t->name = dup_bencode_str(name);
    if (!t->name) {
        if (err) *err = "out of memory copying name";
        goto fail;
    }

    bencode_value_t *length = bencode_dict_get(info, "length");
    if (!length || length->type != BEN_INT) {
        if (err) *err = "missing or invalid 'info.length'";
        goto fail;
    }
    t->length = length->as.integer;

    bencode_value_t *piece_length = bencode_dict_get(info, "piece length");
    if (!piece_length || piece_length->type != BEN_INT) {
        if (err) *err = "missing or invalid 'info.piece length'";
        goto fail;
    }
    t->piece_length = piece_length->as.integer;

    bencode_value_t *pieces = bencode_dict_get(info, "pieces");
    if (!pieces || pieces->type != BEN_STR) {
        if (err) *err = "missing or invalid 'info.pieces'";
        goto fail;
    }
    if (pieces->as.string.len % PIECE_HASH_LEN != 0) {
        if (err) *err = "'info.pieces' length is not a multiple of 20";
        goto fail;
    }

    t->num_pieces = pieces->as.string.len / PIECE_HASH_LEN;
    t->piece_hashes = malloc(pieces->as.string.len ? pieces->as.string.len : 1);
    if (!t->piece_hashes) {
        if (err) *err = "out of memory copying piece hashes";
        goto fail;
    }
    memcpy(t->piece_hashes, pieces->as.string.data, pieces->as.string.len);

    /*
     * info_hash = SHA-1 over the *exact* bencoded bytes of the info dict
     * as they appeared in the original file -- not a semantic hash of
     * the fields. We get those exact bytes by re-encoding the parsed
     * info subtree: bencode_encode() reproduces the original byte
     * sequence because it serializes dict keys in the same order they
     * were parsed in (verified by the bencode round-trip tests), and a
     * conformant .torrent file's info dict is itself validly bencoded.
     */
    size_t info_encoded_len = 0;
    char *info_encoded = bencode_encode(info, &info_encoded_len);
    if (!info_encoded) {
        if (err) *err = "failed to re-encode info dict for hashing";
        goto fail;
    }
    sha1_hash((const unsigned char *)info_encoded, info_encoded_len, t->info_hash);
    free(info_encoded);

    bencode_free(root);
    free(file_buf);
    return t;

fail:
    bencode_free(root);
    free(file_buf);
    torrent_free(t);
    return NULL;
}

void torrent_print(const torrent_t *t) {
    if (!t) {
        printf("(null)\n");
        return;
    }

    printf("announce:     %s\n", t->announce);
    printf("name:         %s\n", t->name);
    printf("length:       %lld bytes\n", t->length);
    printf("piece length: %lld bytes\n", t->piece_length);
    printf("num pieces:   %zu\n", t->num_pieces);

    char hex[41];
    sha1_to_hex(t->info_hash, hex);
    printf("info_hash:    %s\n", hex);
}
