#define _GNU_SOURCE
#include "util.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char *WD[7] = {"ma","ti","ke","to","pe","la","su"};
const char *MONTHS[12] = {"tammikuu","helmikuu","maaliskuu","huhtikuu","toukokuu",
    "kesäkuu","heinäkuu","elokuu","syyskuu","lokakuu","marraskuu","joulukuu"};

static void oom(void) { fputs("dcwar: muisti loppui\n", stderr); abort(); }
void *xrealloc(void *p, size_t n) { void *q = realloc(p, n ? n : 1); if (!q) oom(); return q; }
void *xcalloc(size_t n, size_t sz) { void *q = calloc(n ? n : 1, sz); if (!q) oom(); return q; }
char *xstrdup(const char *s) { char *q = strdup(s); if (!q) oom(); return q; }

/* --- päivämäärät (Howard Hinnantin algoritmit) --- */
int ymd_to_day(int y, int m, int d) {
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
void day_to_ymd(int z, int *y, int *m, int *d) {
    z += 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yoe + era * 400 + (*m <= 2);
}
bool valid_ymd(int y, int m, int d) {
    if (y < 1990 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    int a, b, c; day_to_ymd(ymd_to_day(y, m, d), &a, &b, &c);
    return a == y && b == m && c == d;
}
int parse_iso(const char *s) {
    int y, m, d;
    if (!s || sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3 || !valid_ymd(y, m, d)) return NA;
    return ymd_to_day(y, m, d);
}
int parse_user_date(const char *s) {
    int y, m, d;
    if (sscanf(s, "%d.%d.%d", &d, &m, &y) == 3) {
        if (y < 100) y += 2000;
        return valid_ymd(y, m, d) ? ymd_to_day(y, m, d) : NA;
    }
    return parse_iso(s);
}
int today(void) {
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    return ymd_to_day(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}
int weekday(int day) { return ((day + 3) % 7 + 7) % 7; }
void iso_week(int day, int *year, int *week) {
    int m, d, th = day - weekday(day) + 3;
    day_to_ymd(th, year, &m, &d);
    *week = (th - ymd_to_day(*year, 1, 1)) / 7 + 1;
}

/* --- muotoilu --- */
static char *ring(void) { static char b[32][96]; static int i; i = (i + 1) % 32; return b[i]; }
static const char *group(long v, bool sign) {
    char *o = ring(), t[32];
    if (v == NA) return strcpy(o, "–");
    int n = snprintf(t, sizeof t, "%ld", v < 0 ? -v : v), k = 0;
    if (v < 0) { memcpy(o, "−", 3); k = 3; } else if (sign && v > 0) o[k++] = '+';
    for (int i = 0; i < n; i++) { if (i && (n - i) % 3 == 0) o[k++] = ' '; o[k++] = t[i]; }
    o[k] = 0;
    return o;
}
const char *num(long v) { return group(v, false); }
const char *numsign(long v) { return group(v, true); }
const char *dec1(double v) {
    if (isnan(v)) return "–";
    if (fabs(v) >= 1000) return num(lround(v));
    char *o = ring(); snprintf(o, 96, "%.1f", v);
    char *p = strchr(o, '.'); if (p) *p = ',';
    return o;
}
const char *fdate(int day) {
    if (day == NA) return "–";
    int y, m, d; day_to_ymd(day, &y, &m, &d);
    char *o = ring(); snprintf(o, 96, "%d.%d.%d", d, m, y); return o;
}
const char *fmt(const char *f, ...) {
    static char b[16][512]; static int i; i = (i + 1) % 16;
    va_list a; va_start(a, f); vsnprintf(b[i], sizeof b[i], f, a); va_end(a);
    return b[i];
}

/* --- UTF-8 --- */
static uint32_t u_raw(const char **pp) {
    const unsigned char *p = (const unsigned char *)*pp;
    uint32_t c = *p; int n;
    if (!c) return 0;
    if (c < 0x80) { *pp += 1; return c; }
    if (c >= 0xC2 && c <= 0xDF) { c &= 31; n = 1; }
    else if ((c & 0xF0) == 0xE0) { c &= 15; n = 2; }
    else if (c >= 0xF0 && c <= 0xF4) { c &= 7; n = 3; }
    else { *pp += 1; return 0xFFFD; }
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) { *pp += i; return 0xFFFD; }
        c = c << 6 | (p[i] & 63);
    }
    *pp += n + 1;
    if ((n == 2 && c < 0x800) || (n == 3 && (c < 0x10000 || c > 0x10FFFF)) ||
        (c >= 0xD800 && c < 0xE000)) return 0xFFFD;
    return c;
}
uint32_t u_next(const char **p) {
    for (;;) {
        uint32_t c = u_raw(p);
        if (!c) return 0;
        if (c == '\n' || c == '\t' || c == 0xA0 || c == 0x202F) return ' ';
        if (c < 32 || (c >= 0x7F && c < 0xA0) || c == 0xAD) continue;
        if ((c >= 0x300 && c < 0x370) || (c >= 0x200B && c <= 0x200F) ||
            (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) ||
            (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c >= 0x10000 ||
            (c >= 0x2600 && c <= 0x27BF) || (c >= 0xE000 && c < 0xF900)) continue;
        if ((c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) ||
            (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
            (c >= 0xFE30 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60)) return '?';
        return c;
    }
}
int u_put(uint32_t c, char *o) {
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63));
        o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63));
    o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63)); return 4;
}
int u_len(const char *s) { int n = 0; while (u_next(&s)) n++; return n; }

/* --- HTML -> teksti --- */
static uint32_t entity(const char *s, size_t n, size_t *used) {
    static const struct { const char *n; uint32_t c; } T[] = {
        {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",' '},
        {"ndash",0x2013},{"mdash",0x2014},{"rsquo",0x2019},{"lsquo",0x2018},
        {"ldquo",0x201C},{"rdquo",0x201D},{"hellip",0x2026},{"laquo",0xAB},{"raquo",0xBB},
        {"auml",0xE4},{"ouml",0xF6},{"Auml",0xC4},{"Ouml",0xD6},{"aring",0xE5},{"euro",0x20AC}};
    size_t e = 1;
    while (e < n && e < 12 && s[e] != ';') e++;
    if (e >= n || s[e] != ';') return 0;
    uint32_t c = 0;
    if (s[1] == '#') {
        unsigned long v = (s[2] | 32) == 'x' ? strtoul(s + 3, NULL, 16) : strtoul(s + 2, NULL, 10);
        c = (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) ? ' ' : (uint32_t)v;
    } else for (size_t i = 0; i < sizeof T / sizeof *T; i++)
        if (strlen(T[i].n) == e - 1 && !memcmp(T[i].n, s + 1, e - 1)) c = T[i].c;
    if (c) *used = e + 1;
    return c;
}
static bool tag_is(const char *s, size_t n, const char *name) {
    size_t i = 1, k = strlen(name);
    if (i < n && s[i] == '/') i++;
    return i + k < n && !strncasecmp(s + i, name, k) && !isalnum((unsigned char)s[i + k]);
}
char *clean_html(const char *s, size_t n) {
    char *o = xrealloc(NULL, n * 4 / 3 + 8); size_t k = 0; bool sp = true;
    for (size_t i = 0; i < n;) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '<' && i + 1 < n && (isalpha((unsigned char)s[i+1]) || s[i+1] == '/' || s[i+1] == '!')) {
            bool br = tag_is(s+i,n-i,"p") || tag_is(s+i,n-i,"br") || tag_is(s+i,n-i,"li") ||
                      tag_is(s+i,n-i,"div") || tag_is(s+i,n-i,"h2") || tag_is(s+i,n-i,"h3") ||
                      tag_is(s+i,n-i,"blockquote") || tag_is(s+i,n-i,"figure");
            const char *skip = tag_is(s+i,n-i,"script") ? "</script" : tag_is(s+i,n-i,"style") ? "</style" : NULL;
            if (skip && s[i+1] != '/') {
                const char *e = memmem(s + i, n - i, skip, strlen(skip));
                if (!e) break;
                i = (size_t)(e - s);
            }
            while (i < n && s[i] != '>') i++;
            i++;
            if (br) { while (k && o[k-1] == ' ') k--; if (k && o[k-1] != '\n') o[k++] = '\n'; sp = true; }
            continue;
        }
        if (ch == '&') {
            size_t used; uint32_t c = entity(s + i, n - i, &used);
            if (c) {
                i += used;
                if (c == ' ') { if (!sp) o[k++] = ' '; sp = true; }
                else { k += (size_t)u_put(c, o + k); sp = false; }
                continue;
            }
        }
        if (isspace(ch)) { if (!sp) o[k++] = ' '; sp = true; i++; continue; }
        if (ch < 32 || ch == 127) { i++; continue; }
        o[k++] = (char)ch; sp = false; i++;
    }
    while (k && (o[k-1] == ' ' || o[k-1] == '\n')) k--;
    o[k] = 0;
    return o;
}

Lines wrap_text(const char *s, int width) {
    Lines L = {0}; if (width < 4) width = 4;
    char *line = xrealloc(NULL, (size_t)width * 4 + 8);
    while (*s) {
        const char *e = strchrnul(s, '\n'), *p = s;
        int w = 0; size_t k = 0; size_t brk = 0; const char *brkp = NULL;
        for (;;) {
            const char *q = p; uint32_t c = p < e ? u_next(&q) : 0;
            if (q > e) c = 0;
            if (!c || w == width) {
                if (c && c != ' ' && brkp) { k = brk; p = brkp; }
                line[k] = 0;
                L.v = xrealloc(L.v, sizeof *L.v * (size_t)(L.n + 1)); L.v[L.n++] = xstrdup(line);
                if (!c) break;
                while (p < e && *p == ' ') p++;
                w = 0; k = 0; brkp = NULL;
                if (p >= e) break;
                continue;
            }
            if (c == ' ') { brk = k; brkp = q; }
            k += (size_t)u_put(c, line + k); w++; p = q;
        }
        s = *e ? e + 1 : e;
    }
    free(line);
    return L;
}
void free_lines(Lines *l) { for (int i = 0; i < l->n; i++) free(l->v[i]); free(l->v); l->v = NULL; l->n = 0; }

char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    size_t cap = 1 << 16, n = 0, r; char *b = xrealloc(NULL, cap + 1);
    while ((r = fread(b + n, 1, cap - n, f)) > 0) {
        n += r;
        if (n == cap) { if (cap > (64u << 20)) break; cap *= 2; b = xrealloc(b, cap + 1); }
    }
    fclose(f); b[n] = 0; if (len) *len = n;
    return b;
}
