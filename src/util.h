/* General helpers: dates, numbers, UTF-8 and text clean-up. */
#ifndef UTIL_H
#define UTIL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NA INT32_MIN            /* missing value */

void *xrealloc(void *p, size_t n);
void *xcalloc(size_t n, size_t sz);
char *xstrdup(const char *s);

/* Appends a zeroed item to a growing array and returns its address. */
#define PUSH(arr, n) (((n) & ((n) - 1)) == 0 ? \
    (void)((arr) = xrealloc((arr), sizeof *(arr) * (size_t)((n) ? (n) * 2 : 1))) : (void)0, \
    memset(&(arr)[n], 0, sizeof *(arr)), &(arr)[(n)++])

/* Dates as numbers: days since 1 Jan 1970. */
int  ymd_to_day(int y, int m, int d);
void day_to_ymd(int day, int *y, int *m, int *d);
bool valid_ymd(int y, int m, int d);
int  parse_iso(const char *s);          /* "2026-12-16..." -> day or NA */
int  parse_user_date(const char *s);    /* "16.12.2026", "16/12/2026" or ISO */
int  today(void);
int  weekday(int day);                  /* 0 = Monday */
void iso_week(int day, int *year, int *week);
extern const char *WD[7], *MONTHS[12];

/* These return a rotating static buffer. */
const char *num(long v);                /* 1,689,747, NA -> – */
const char *numsign(long v);            /* +1,570 */
const char *dec1(double v);             /* 12.3 */
const char *fdate(int day);             /* 16 Dec 2026 */
const char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));

/* Next safe character. Control characters, direction marks and emoji
 * are skipped, so text from the network cannot control the terminal. 0 = end. */
uint32_t u_next(const char **p);
uint32_t u_decode(const char **p);       /* unfiltered; invalid bytes become U+FFFD */
int  u_put(uint32_t c, char *out);      /* character to UTF-8, returns the length */
int  u_len(const char *s);              /* visible width */
char *clean_html(const char *s, size_t n);

typedef struct { char **v; int n; } Lines;
Lines wrap_text(const char *s, int width);
void  free_lines(Lines *l);

char *read_file(const char *path, size_t *len);
#endif
