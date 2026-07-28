#include "../src/bencode.h"

#include <stdio.h>
#include <stdlib.h>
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

static void test_parse_int(void) {
    size_t pos = 0;
    bencode_value_t *v = bencode_parse("i42e", 4, &pos);
    CHECK(v != NULL, "parse i42e should succeed");
    CHECK(v && v->type == BEN_INT, "i42e should be BEN_INT");
    CHECK(v && v->as.integer == 42, "i42e should equal 42");
    CHECK(pos == 4, "i42e should consume all 4 bytes");
    bencode_free(v);

    pos = 0;
    v = bencode_parse("i-7e", 4, &pos);
    CHECK(v && v->as.integer == -7, "i-7e should equal -7");
    bencode_free(v);

    pos = 0;
    v = bencode_parse("i0e", 3, &pos);
    CHECK(v && v->as.integer == 0, "i0e should equal 0");
    bencode_free(v);

    /* malformed: leading zero */
    pos = 0;
    v = bencode_parse("i03e", 4, &pos);
    CHECK(v == NULL, "i03e (leading zero) should be rejected");

    /* malformed: no terminating e */
    pos = 0;
    v = bencode_parse("i42", 3, &pos);
    CHECK(v == NULL, "i42 (unterminated) should be rejected");
}

static void test_parse_str(void) {
    size_t pos = 0;
    bencode_value_t *v = bencode_parse("4:spam", 6, &pos);
    CHECK(v != NULL, "parse 4:spam should succeed");
    CHECK(v && v->type == BEN_STR, "4:spam should be BEN_STR");
    CHECK(v && v->as.string.len == 4, "4:spam length should be 4");
    CHECK(v && memcmp(v->as.string.data, "spam", 4) == 0, "4:spam content should be 'spam'");
    CHECK(pos == 6, "4:spam should consume all 6 bytes");
    bencode_free(v);

    /* zero-length string */
    pos = 0;
    v = bencode_parse("0:", 2, &pos);
    CHECK(v && v->as.string.len == 0, "0: should be an empty string");
    bencode_free(v);

    /* malformed: length exceeds buffer */
    pos = 0;
    v = bencode_parse("10:short", 8, &pos);
    CHECK(v == NULL, "10:short (truncated) should be rejected");
}

static void test_parse_list(void) {
    size_t pos = 0;
    const char *data = "l4:spam4:eggse";
    bencode_value_t *v = bencode_parse(data, strlen(data), &pos);
    CHECK(v != NULL, "parse list should succeed");
    CHECK(v && v->type == BEN_LIST, "should be BEN_LIST");
    CHECK(v && v->as.list.count == 2, "list should have 2 items");
    if (v && v->as.list.count == 2) {
        CHECK(memcmp(v->as.list.items[0]->as.string.data, "spam", 4) == 0, "item 0 should be 'spam'");
        CHECK(memcmp(v->as.list.items[1]->as.string.data, "eggs", 4) == 0, "item 1 should be 'eggs'");
    }
    bencode_free(v);

    /* empty list */
    pos = 0;
    v = bencode_parse("le", 2, &pos);
    CHECK(v && v->as.list.count == 0, "le should be an empty list");
    bencode_free(v);
}

static void test_parse_dict(void) {
    size_t pos = 0;
    const char *data = "d3:cow3:moo4:spam4:eggse";
    bencode_value_t *v = bencode_parse(data, strlen(data), &pos);
    CHECK(v != NULL, "parse dict should succeed");
    CHECK(v && v->type == BEN_DICT, "should be BEN_DICT");
    CHECK(v && v->as.dict.count == 2, "dict should have 2 entries");

    bencode_value_t *cow = bencode_dict_get(v, "cow");
    CHECK(cow != NULL, "dict should have key 'cow'");
    CHECK(cow && memcmp(cow->as.string.data, "moo", 3) == 0, "cow -> moo");

    bencode_value_t *spam = bencode_dict_get(v, "spam");
    CHECK(spam != NULL, "dict should have key 'spam'");
    CHECK(spam && memcmp(spam->as.string.data, "eggs", 4) == 0, "spam -> eggs");

    bencode_value_t *missing = bencode_dict_get(v, "nope");
    CHECK(missing == NULL, "missing key should return NULL");

    bencode_free(v);
}

static void test_nested(void) {
    /* d4:infod6:lengthi12345e4:name8:test.txtee -- like a stripped .torrent info dict */
    const char *data = "d4:infod6:lengthi12345e4:name8:test.txtee";
    size_t pos = 0;
    bencode_value_t *v = bencode_parse(data, strlen(data), &pos);
    CHECK(v != NULL, "nested dict should parse");

    bencode_value_t *info = bencode_dict_get(v, "info");
    CHECK(info != NULL && info->type == BEN_DICT, "info should be a dict");

    bencode_value_t *length = bencode_dict_get(info, "length");
    CHECK(length != NULL && length->type == BEN_INT, "info.length should be an int");
    CHECK(length && length->as.integer == 12345, "info.length should be 12345");

    bencode_value_t *name = bencode_dict_get(info, "name");
    CHECK(name && memcmp(name->as.string.data, "test.txt", 8) == 0, "info.name should be test.txt");

    bencode_free(v);
}

static void test_roundtrip(void) {
    const char *samples[] = {
        "i42e",
        "i-7e",
        "i0e",
        "4:spam",
        "0:",
        "l4:spam4:eggse",
        "le",
        "d3:cow3:moo4:spam4:eggse",
        "d4:infod6:lengthi12345e4:name8:test.txtee",
    };
    size_t n = sizeof(samples) / sizeof(samples[0]);

    for (size_t i = 0; i < n; i++) {
        size_t len = strlen(samples[i]);
        bencode_value_t *v = bencode_parse_buffer(samples[i], len);
        CHECK(v != NULL, "roundtrip sample should parse");
        if (!v) continue;

        size_t out_len = 0;
        char *encoded = bencode_encode(v, &out_len);
        CHECK(encoded != NULL, "roundtrip sample should encode");
        CHECK(out_len == len, "roundtrip encoded length should match original");
        CHECK(encoded && memcmp(encoded, samples[i], len) == 0,
              "roundtrip encoded bytes should match original exactly");

        free(encoded);
        bencode_free(v);
    }
}

static void test_malformed_inputs(void) {
    const char *bad_samples[] = {
        "",           /* empty */
        "x",          /* invalid leading byte */
        "i",          /* truncated int */
        "l",          /* unterminated list */
        "d3:cow",     /* dict missing value */
        "5:abc",      /* string shorter than declared length */
    };
    size_t n = sizeof(bad_samples) / sizeof(bad_samples[0]);

    for (size_t i = 0; i < n; i++) {
        bencode_value_t *v = bencode_parse_buffer(bad_samples[i], strlen(bad_samples[i]));
        CHECK(v == NULL, "malformed input should fail to parse");
        if (v) bencode_free(v);
    }
}

int main(void) {
    test_parse_int();
    test_parse_str();
    test_parse_list();
    test_parse_dict();
    test_nested();
    test_roundtrip();
    test_malformed_inputs();

    printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run);
    return tests_failed == 0 ? 0 : 1;
}
