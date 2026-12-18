/* Downloads data into a local cache with the curl program. */
#ifndef FETCH_H
#define FETCH_H
#include <stdbool.h>
#include <sys/types.h>
const char *cache_path(const char *name);       /* rotating buffer */
bool  cache_init(void);
/* How to choose what to fetch. UP_TIMER: stale files, but sources that failed
 * recently are left alone for a while. UP_START: all stale files. UP_FORCE: all. */
typedef enum { UP_TIMER, UP_START, UP_FORCE } Upd;
/* Fetches data. Messages (lines) are written to fd:
 *   P text = progress, E text = error, L = reload the data. */
int   update_all(Upd how, int fd);
/* Same in a child process; *fd gets the read end of a pipe. -1 = not started. */
pid_t update_start(Upd how, int *fd);
/* Map snapshots are fetched only when they are viewed. The child writes
 * "M id" for each map it got and "F id" for each failure. */
const char *map_file(long long id);             /* path, whether it exists or not */
pid_t map_start(const long long *ids, int n, int *fd);
bool  fetch_areas(long long id);                /* true if the file is in the cache */
#endif
