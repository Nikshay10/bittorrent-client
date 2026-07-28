#include "bencode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static bencode_value_t *alloc_value(bencode_type_t type) {
    bencode_value_t *v = calloc(1, sizeof(*v));
    if (v) v->type = type;
    return v;
}

/* ---- parsing ---------------------------------------------------------- */

static bencode_value_t *parse_int(const char *buf, size_t len, size_t *pos) {
    if (*pos >= len || buf[*pos] != 'i') return NULL;
    size_t p = *pos + 1;
    size_t start = p;

    if (p < len && buf[p] == '-') p++;
    size_t digits_start = p;
    while (p < len && isdigit((unsigned char)buf[p])) p++;
    if (p == digits_start) return NULL;          /* no digits at all */
    if (p >= len || buf[p] != 'e') return NULL;   /* must be terminated */

    /* Reject leading zeros like "i03e", except the literal "i0e". */
    size_t magnitude_len = p - digits_start;
    if (magnitude_len > 1 && buf[digits_start] == '0') return NULL;

    char tmp[32];
    size_t n = p - start;
    if (n >= sizeof(tmp)) return NULL; /* absurdly large, bail */
    memcpy(tmp, buf + start, n);
    tmp[n] = '\0';

    bencode_value_t *v = alloc_value(BEN_INT);
    if (!v) return NULL;
    v->as.integer = strtoll(tmp, NULL, 10);

    *pos = p + 1; /* skip 'e' */
    return v;
}

static bencode_value_t *parse_str(const char *buf, size_t len, size_t *pos) {
    size_t p = *pos;
    if (p >= len || !isdigit((unsigned char)buf[p])) return NULL;

    size_t digits_start = p;
    while (p < len && isdigit((unsigned char)buf[p])) p++;
    if (p >= len || buf[p] != ':') return NULL;

    char tmp[32];
    size_t n = p - digits_start;
    if (n >= sizeof(tmp)) return NULL;
    memcpy(tmp, buf + digits_start, n);
    tmp[n] = '\0';

    long long slen = strtoll(tmp, NULL, 10);
    if (slen < 0) return NULL;

    p++; /* skip ':' */
    if ((size_t)slen > len - p) return NULL; /* not enough bytes left */

    bencode_value_t *v = alloc_value(BEN_STR);
    if (!v) return NULL;

    v->as.string.data = malloc((size_t)slen ? (size_t)slen : 1);
    if (!v->as.string.data) { free(v); return NULL; }
    memcpy(v->as.string.data, buf + p, (size_t)slen);
    v->as.string.len = (size_t)slen;

    *pos = p + (size_t)slen;
    return v;
}

static bencode_value_t *parse_list(const char *buf, size_t len, size_t *pos) {
    if (*pos >= len || buf[*pos] != 'l') return NULL;
    size_t p = *pos + 1;

    bencode_value_t *v = alloc_value(BEN_LIST);
    if (!v) return NULL;

    while (p < len && buf[p] != 'e') {
        bencode_value_t *item = bencode_parse(buf, len, &p);
        if (!item) { bencode_free(v); return NULL; }

        bencode_value_t **grown = realloc(v->as.list.items,
                                           (v->as.list.count + 1) * sizeof(*grown));
        if (!grown) { bencode_free(item); bencode_free(v); return NULL; }
        v->as.list.items = grown;
        v->as.list.items[v->as.list.count++] = item;
    }
    if (p >= len || buf[p] != 'e') { bencode_free(v); return NULL; }

    *pos = p + 1; /* skip 'e' */
    return v;
}

static bencode_value_t *parse_dict(const char *buf, size_t len, size_t *pos) {
    if (*pos >= len || buf[*pos] != 'd') return NULL;
    size_t p = *pos + 1;

    bencode_value_t *v = alloc_value(BEN_DICT);
    if (!v) return NULL;

    while (p < len && buf[p] != 'e') {
        bencode_value_t *key = parse_str(buf, len, &p);
        if (!key) { bencode_free(v); return NULL; }

        bencode_value_t *val = bencode_parse(buf, len, &p);
        if (!val) { bencode_free(key); bencode_free(v); return NULL; }

        size_t idx = v->as.dict.count;

        bencode_str_t *grown_keys = realloc(v->as.dict.keys,
                                             (idx + 1) * sizeof(*grown_keys));
        if (!grown_keys) { bencode_free(key); bencode_free(val); bencode_free(v); return NULL; }
        v->as.dict.keys = grown_keys;

        bencode_value_t **grown_vals = realloc(v->as.dict.values,
                                                (idx + 1) * sizeof(*grown_vals));
        if (!grown_vals) { bencode_free(key); bencode_free(val); bencode_free(v); return NULL; }
        v->as.dict.values = grown_vals;

        /* move the parsed key's string ownership into the dict's key array */
        v->as.dict.keys[idx] = key->as.string;
        free(key); /* shallow free -- string.data ownership transferred */

        v->as.dict.values[idx] = val;
        v->as.dict.count++;
    }
    if (p >= len || buf[p] != 'e') { bencode_free(v); return NULL; }

    *pos = p + 1; /* skip 'e' */
    return v;
}

bencode_value_t *bencode_parse(const char *buf, size_t len, size_t *pos) {
    if (!buf || !pos || *pos >= len) return NULL;

    char c = buf[*pos];
    if (c == 'i') return parse_int(buf, len, pos);
    if (c == 'l') return parse_list(buf, len, pos);
    if (c == 'd') return parse_dict(buf, len, pos);
    if (isdigit((unsigned char)c)) return parse_str(buf, len, pos);

    return NULL; /* invalid leading byte */
}

bencode_value_t *bencode_parse_buffer(const char *buf, size_t len) {
    size_t pos = 0;
    bencode_value_t *v = bencode_parse(buf, len, &pos);
    if (!v) return NULL;
    if (pos != len) { /* trailing garbage -- reject */
        bencode_free(v);
        return NULL;
    }
    return v;
}

/* ---- freeing ------------------------------------------------------------ */

void bencode_free(bencode_value_t *value) {
    if (!value) return;

    switch (value->type) {
        case BEN_INT:
            break;
        case BEN_STR:
            free(value->as.string.data);
            break;
        case BEN_LIST:
            for (size_t i = 0; i < value->as.list.count; i++) {
                bencode_free(value->as.list.items[i]);
            }
            free(value->as.list.items);
            break;
        case BEN_DICT:
            for (size_t i = 0; i < value->as.dict.count; i++) {
                free(value->as.dict.keys[i].data);
                bencode_free(value->as.dict.values[i]);
            }
            free(value->as.dict.keys);
            free(value->as.dict.values);
            break;
    }
    free(value);
}

/* ---- encoding ------------------------------------------------------------ */

/* Simple growable buffer used only within this translation unit. */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} buf_t;

static int buf_reserve(buf_t *b, size_t extra) {
    if (b->len + extra <= b->cap) return 1;
    size_t new_cap = b->cap ? b->cap * 2 : 64;
    while (new_cap < b->len + extra) new_cap *= 2;
    char *grown = realloc(b->data, new_cap);
    if (!grown) return 0;
    b->data = grown;
    b->cap = new_cap;
    return 1;
}

static int buf_append(buf_t *b, const char *data, size_t n) {
    if (!buf_reserve(b, n)) return 0;
    memcpy(b->data + b->len, data, n);
    b->len += n;
    return 1;
}

static int buf_append_str(buf_t *b, const char *s) {
    return buf_append(b, s, strlen(s));
}

static int encode_value(const bencode_value_t *v, buf_t *b) {
    char tmp[32];
    int n;

    switch (v->type) {
        case BEN_INT:
            n = snprintf(tmp, sizeof(tmp), "i%llde", (long long)v->as.integer);
            if (n < 0 || (size_t)n >= sizeof(tmp)) return 0;
            return buf_append(b, tmp, (size_t)n);

        case BEN_STR:
            n = snprintf(tmp, sizeof(tmp), "%zu:", v->as.string.len);
            if (n < 0 || (size_t)n >= sizeof(tmp)) return 0;
            if (!buf_append(b, tmp, (size_t)n)) return 0;
            return buf_append(b, v->as.string.data, v->as.string.len);

        case BEN_LIST:
            if (!buf_append_str(b, "l")) return 0;
            for (size_t i = 0; i < v->as.list.count; i++) {
                if (!encode_value(v->as.list.items[i], b)) return 0;
            }
            return buf_append_str(b, "e");

        case BEN_DICT:
            if (!buf_append_str(b, "d")) return 0;
            for (size_t i = 0; i < v->as.dict.count; i++) {
                n = snprintf(tmp, sizeof(tmp), "%zu:", v->as.dict.keys[i].len);
                if (n < 0 || (size_t)n >= sizeof(tmp)) return 0;
                if (!buf_append(b, tmp, (size_t)n)) return 0;
                if (!buf_append(b, v->as.dict.keys[i].data, v->as.dict.keys[i].len)) return 0;
                if (!encode_value(v->as.dict.values[i], b)) return 0;
            }
            return buf_append_str(b, "e");
    }
    return 0;
}

char *bencode_encode(const bencode_value_t *value, size_t *out_len) {
    if (!value || !out_len) return NULL;

    buf_t b = {0};
    if (!encode_value(value, &b)) {
        free(b.data);
        return NULL;
    }
    *out_len = b.len;
    return b.data; /* caller frees */
}

/* ---- lookup / debug ------------------------------------------------------ */

bencode_value_t *bencode_dict_get(const bencode_value_t *value, const char *key) {
    if (!value || value->type != BEN_DICT) return NULL;
    size_t key_len = strlen(key);

    for (size_t i = 0; i < value->as.dict.count; i++) {
        if (value->as.dict.keys[i].len == key_len &&
            memcmp(value->as.dict.keys[i].data, key, key_len) == 0) {
            return value->as.dict.values[i];
        }
    }
    return NULL;
}

static void print_indent(int depth) {
    for (int i = 0; i < depth; i++) printf("  ");
}

static void print_value(const bencode_value_t *v, int depth) {
    switch (v->type) {
        case BEN_INT:
            printf("%lld", (long long)v->as.integer);
            break;
        case BEN_STR: {
            /* print as text if it looks printable and isn't huge, else show length */
            int printable = 1;
            for (size_t i = 0; i < v->as.string.len && i < 64; i++) {
                unsigned char c = (unsigned char)v->as.string.data[i];
                if (!isprint(c)) { printable = 0; break; }
            }
            if (printable && v->as.string.len <= 64) {
                printf("\"%.*s\"", (int)v->as.string.len, v->as.string.data);
            } else {
                printf("<%zu bytes>", v->as.string.len);
            }
            break;
        }
        case BEN_LIST:
            printf("[\n");
            for (size_t i = 0; i < v->as.list.count; i++) {
                print_indent(depth + 1);
                print_value(v->as.list.items[i], depth + 1);
                printf("\n");
            }
            print_indent(depth);
            printf("]");
            break;
        case BEN_DICT:
            printf("{\n");
            for (size_t i = 0; i < v->as.dict.count; i++) {
                print_indent(depth + 1);
                printf("\"%.*s\": ", (int)v->as.dict.keys[i].len, v->as.dict.keys[i].data);
                print_value(v->as.dict.values[i], depth + 1);
                printf("\n");
            }
            print_indent(depth);
            printf("}");
            break;
    }
}

void bencode_print(const bencode_value_t *value) {
    if (!value) { printf("(null)\n"); return; }
    print_value(value, 0);
    printf("\n");
}
