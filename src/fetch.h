/* Downloads data into a local cache with the curl program. */
#ifndef FETCH_H
#define FETCH_H
#include <stdbool.h>
#include <sys/types.h>
const char *cache_path(const char *name);       /* rotating buffer */
bool  cache_init(void);
/* Fetches stale files. Messages (lines) are written to fd:
 *   P text = progress, E text = error, L = reload the data. */
int   update_all(bool force, int fd);
/* Same in a child process; *fd gets the read end of a pipe. -1 = not started. */
pid_t update_start(bool force, int *fd);
#endif
