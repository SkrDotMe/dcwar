/* Yleiset apufunktiot: päivämäärät, luvut, UTF-8 ja tekstin siivous. */
#ifndef UTIL_H
#define UTIL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NA INT32_MIN            /* puuttuva arvo */

void *xrealloc(void *p, size_t n);
void *xcalloc(size_t n, size_t sz);
char *xstrdup(const char *s);

/* Päivät lukuna: päiviä hetkestä 1.1.1970. */
int  ymd_to_day(int y, int m, int d);
void day_to_ymd(int day, int *y, int *m, int *d);
bool valid_ymd(int y, int m, int d);
int  parse_iso(const char *s);          /* "2026-12-16..." -> päivä tai NA */
int  parse_user_date(const char *s);    /* "16.12.2026" tai ISO */
int  today(void);
int  weekday(int day);                  /* 0 = maanantai */
void iso_week(int day, int *year, int *week);
extern const char *WD[7], *MONTHS[12];

/* Palauttavat kiertävän staattisen puskurin. */
const char *num(long v);                /* 1 689 747, NA -> – */
const char *numsign(long v);            /* +1 570 */
const char *dec1(double v);             /* 12,3 */
const char *fdate(int day);             /* 16.12.2026 */
const char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));

/* Seuraava turvallinen merkki. Ohjausmerkit, suunnanvaihdot ja emojit
 * ohitetaan, joten verkosta tullut teksti ei voi ohjata päätettä. 0 = loppu. */
uint32_t u_next(const char **p);
int  u_put(uint32_t c, char *out);      /* merkki UTF-8:ksi, palauttaa pituuden */
int  u_len(const char *s);              /* näkyvä leveys */
char *clean_html(const char *s, size_t n);

typedef struct { char **v; int n; } Lines;
Lines wrap_text(const char *s, int width);
void  free_lines(Lines *l);

char *read_file(const char *path, size_t *len);
#endif
