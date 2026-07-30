#include <stdio.h>

#include "torrent.h"

/*
 * Milestone 2 demo: load a real .torrent file, parse its metadata, and
 * compute its info_hash. Later milestones extend this into a full
 * client: tracker announce (M3), peer handshake (M4), wire protocol
 * (M5), piece download (M6), and multi-peer download (M7).
 *
 * For raw bencode inspection of arbitrary files, see tools/bendump.c.
 */
int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <path-to.torrent>\n", argv[0]);
        fprintf(stderr, "  e.g. %s testdata/sample.torrent\n", argv[0]);
        return 1;
    }

    const char *err = NULL;
    torrent_t *t = torrent_load(argv[1], &err);
    if (!t) {
        fprintf(stderr, "error: failed to load '%s': %s\n",
                argv[1], err ? err : "unknown error");
        return 1;
    }

    torrent_print(t);
    torrent_free(t);
    return 0;
}
