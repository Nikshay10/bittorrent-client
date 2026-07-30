#include <stdio.h>
#include <stdlib.h>

#include "bencode.h"

/* Standalone debug tool: read any bencoded file (including a real
 * .torrent) and pretty-print its raw structure. Useful for inspecting
 * a torrent file's exact shape when torrent.c's higher-level parsing
 * doesn't behave as expected. This was the Milestone 1 demo binary;
 * it now lives here so main.c can evolve into the actual client. */

static char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "error: could not open '%s'\n", path);
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);

    char *buf = malloc((size_t)size);
    if (!buf) { fclose(f); return NULL; }

    size_t read = fread(buf, 1, (size_t)size, f);
    fclose(f);

    if (read != (size_t)size) {
        free(buf);
        return NULL;
    }

    *out_len = (size_t)size;
    return buf;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <bencoded-file>\n", argv[0]);
        fprintf(stderr, "  e.g. %s testdata/sample.torrent\n", argv[0]);
        return 1;
    }

    size_t len = 0;
    char *buf = read_file(argv[1], &len);
    if (!buf) {
        fprintf(stderr, "error: failed to read '%s'\n", argv[1]);
        return 1;
    }

    bencode_value_t *root = bencode_parse_buffer(buf, len);
    free(buf);

    if (!root) {
        fprintf(stderr, "error: failed to parse '%s' as bencode\n", argv[1]);
        return 1;
    }

    bencode_print(root);
    bencode_free(root);
    return 0;
}
