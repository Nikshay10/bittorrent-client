#ifndef DOWNLOAD_H
#define DOWNLOAD_H

#include "torrent.h"
#include "tracker.h"

/*
 * Milestone 7: download every piece of `t` using multiple peers
 * concurrently -- one worker pthread per peer in `peers`, all sharing
 * a single piecemgr_t so no two workers ever download the same piece
 * at once and each completed piece gets pwrite()'n to the correct
 * offset of out_fd as soon as it's verified.
 *
 * Each worker connects to its peer, performs the handshake, waits to
 * be unchoked, then repeatedly claims a piece from the shared
 * piece-manager and downloads it -- until either every piece is DONE
 * (some worker, possibly a different one, finished them all) or the
 * worker's connection fails, at which point it releases any piece it
 * had claimed (for another worker to retry) and exits. A peer that
 * never unchokes us, or that fails to connect at all, simply
 * contributes nothing -- other peers still get a chance to finish the
 * download.
 *
 * out_fd must already be open for writing and sized to at least
 * t->length (see ftruncate() in main.c).
 *
 * Returns 1 if every piece ended up DONE, 0 otherwise (e.g. every
 * peer failed to connect/unchoke, or some pieces are still missing
 * once all workers have exited). Sets *err only on a fatal setup
 * failure (e.g. out of memory); a download that simply didn't finish
 * because no peer served the missing pieces returns 0 with *err left
 * NULL -- that's a normal outcome, not a bug.
 */
int download_torrent(const torrent_t *t, const tracker_response_t *peers,
                      const unsigned char my_peer_id[PEER_ID_LEN], int out_fd,
                      const char **err);

#endif /* DOWNLOAD_H */
