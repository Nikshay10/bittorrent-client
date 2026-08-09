#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "download.h"
#include "torrent.h"
#include "tracker.h"

/*
 * Milestone 7 demo: load a .torrent, announce to its tracker, then
 * download the whole file using every peer the tracker gave us,
 * concurrently (one thread per peer), writing straight to the output
 * file at the correct offset as pieces complete.
 *
 * For raw bencode inspection of arbitrary files, see tools/bendump.c.
 */

/* Build a spec-shaped 20-byte peer id: "-BT0007-" (our client id and
 * version, following the conventional Azureus-style prefix) followed
 * by 12 random bytes. */
static void generate_peer_id(unsigned char out[PEER_ID_LEN]) {
    static const char prefix[] = "-BT0007-";
    size_t prefix_len = strlen(prefix);
    memcpy(out, prefix, prefix_len);

    srand((unsigned int)time(NULL) ^ (unsigned int)getpid());
    for (size_t i = prefix_len; i < PEER_ID_LEN; i++) {
        out[i] = (unsigned char)('0' + (rand() % 10));
    }
}

static const char *default_output_path(const torrent_t *t) {
    return t->name;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s <path-to.torrent> [output-path]\n", argv[0]);
        fprintf(stderr, "  e.g. %s testdata/sample.torrent\n", argv[0]);
        return 1;
    }

    const char *err = NULL;
    torrent_t *t = torrent_load(argv[1], &err);
    if (!t) {
        fprintf(stderr, "error: failed to load '%s': %s\n", argv[1], err ? err : "unknown error");
        return 1;
    }

    torrent_print(t);

    unsigned char my_peer_id[PEER_ID_LEN];
    generate_peer_id(my_peer_id);

    printf("\nannouncing to tracker...\n");
    tracker_response_t *tr =
        tracker_announce(t, my_peer_id, /*listen_port=*/6881, &err);
    if (!tr) {
        fprintf(stderr, "error: tracker announce failed: %s\n", err ? err : "unknown error");
        torrent_free(t);
        return 1;
    }
    printf("tracker returned %zu peer(s)\n", tr->peer_count);

    const char *out_path = argc == 3 ? argv[2] : default_output_path(t);
    int fd = open(out_path, O_RDWR | O_CREAT, 0644);
    if (fd < 0) {
        fprintf(stderr, "error: failed to open output file '%s'\n", out_path);
        tracker_response_free(tr);
        torrent_free(t);
        return 1;
    }
    if (ftruncate(fd, (off_t)t->length) != 0) {
        fprintf(stderr, "error: failed to size output file '%s' to %lld bytes\n", out_path,
                t->length);
        close(fd);
        tracker_response_free(tr);
        torrent_free(t);
        return 1;
    }

    printf("downloading %zu piece(s) into '%s' using up to %zu peer(s)...\n", t->num_pieces,
           out_path, tr->peer_count);

    int ok = download_torrent(t, tr, my_peer_id, fd, &err);

    close(fd);
    tracker_response_free(tr);

    if (!ok) {
        if (err) {
            fprintf(stderr, "error: download failed: %s\n", err);
        } else {
            fprintf(stderr, "download incomplete: not all pieces were retrieved\n");
        }
        torrent_free(t);
        return 1;
    }

    printf("download complete: %s\n", out_path);
    torrent_free(t);
    return 0;
}
