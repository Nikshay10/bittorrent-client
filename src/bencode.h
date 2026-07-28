#ifndef BENCODE_H
#define BENCODE_H

#include <stddef.h>

/*
 * Bencode is the serialization format used by .torrent files and the
 * BitTorrent tracker/peer protocols. It supports four types:
 *
 *   integers:    i<base10-digits>e          e.g. i42e, i-3e
 *   byte strings: <length>:<bytes>          e.g. 4:spam
 *   lists:       l<items>e                  e.g. l4:spam4:eggse
 *   dictionaries: d<key><value>...e         e.g. d3:cow3:moo4:spam4:eggse
 *
 * Dictionary keys must be byte strings and (per spec) sorted, but this
 * parser does not enforce sorting on decode -- it preserves whatever
 * order appears in the input, which matters for round-trip encoding
 * (needed later to compute the info_hash from the exact original bytes).
 */

typedef enum {
    BEN_INT,
    BEN_STR,
    BEN_LIST,
    BEN_DICT
} bencode_type_t;

typedef struct bencode_value bencode_value_t;

typedef struct {
    char *data;   /* not necessarily NUL-terminated text -- treat as bytes */
    size_t len;
} bencode_str_t;

typedef struct {
    bencode_value_t **items;
    size_t count;
} bencode_list_t;

typedef struct {
    bencode_str_t *keys;        /* array of `count` keys   */
    bencode_value_t **values;   /* array of `count` values */
    size_t count;
} bencode_dict_t;

struct bencode_value {
    bencode_type_t type;
    union {
        long long integer;
        bencode_str_t string;
        bencode_list_t list;
        bencode_dict_t dict;
    } as;
};

/*
 * Parse a bencoded buffer starting at *pos. On success, returns a newly
 * allocated bencode_value_t (caller owns it -- free with bencode_free),
 * and advances *pos past the parsed value. On failure, returns NULL and
 * *pos is left in an undefined state.
 */
bencode_value_t *bencode_parse(const char *buf, size_t len, size_t *pos);

/* Convenience wrapper: parse a complete buffer, must consume all of it. */
bencode_value_t *bencode_parse_buffer(const char *buf, size_t len);

/* Recursively free a bencode_value_t and everything it owns. */
void bencode_free(bencode_value_t *value);

/*
 * Encode a value back into bencode format. Writes into a newly
 * allocated buffer (caller must free()) and sets *out_len to its size.
 * The buffer is NOT NUL-terminated (bencoded byte strings may contain
 * arbitrary bytes, including embedded NULs).
 * Returns NULL on failure.
 */
char *bencode_encode(const bencode_value_t *value, size_t *out_len);

/* Look up a key in a BEN_DICT value. Returns NULL if not found or if
 * `value` is not a dict. Does not allocate -- returns a pointer into
 * the existing tree. */
bencode_value_t *bencode_dict_get(const bencode_value_t *value, const char *key);

/* Debug helper: print a human-readable representation to stdout. */
void bencode_print(const bencode_value_t *value);

#endif /* BENCODE_H */
