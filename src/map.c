#define _GNU_SOURCE
#include "map.h"
#include "fetch.h"
#include "json.h"
#include "term.h"
#include "views.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { P_NONE, P_OCC, P_OLD, P_UNK, P_FREE, P_BASE, P_NEW, P_LOST, NP };
typedef struct { int cls, nring, *len; double (**ring)[2]; } Poly;
typedef struct { long long id; Poly *p; int n; unsigned used; } Set;

long long map_want[2];
bool map_offline;
static long long failed[16]; static int nfailed;
static Set sets[6]; static unsigned tick;

static int back;                        /* months back from the newest snapshot */
static int cmpi = 1;                    /* index to CMP */
static const int CMP[3] = {0, 1, 12};   /* compare with this many months earlier */
static double mz = 1, mlon = 31.2, mlat = 48.35;

/* Rough outline of Ukraine (world.geo.json, free to use). */
static const double UA[][2] = {{31.79,52.10},{32.16,52.06},{32.41,52.29},{32.72,52.24},{33.75,52.34},{34.39,51.77},{34.14,51.57},{34.22,51.26},{35.02,51.21},{35.38,50.77},{35.36,50.58},{36.63,50.23},{37.39,50.38},{38.01,49.92},{38.59,49.93},{40.07,49.60},{40.08,49.31},{39.67,48.78},{39.90,48.23},{39.74,47.90},{38.77,47.83},{38.26,47.55},{38.22,47.10},{37.43,47.02},{36.76,46.70},{35.82,46.65},{34.96,46.27},{35.02,45.65},{35.51,45.41},{36.53,45.47},{36.33,45.11},{35.24,44.94},{33.88,44.36},{33.33,44.56},{33.55,45.03},{32.45,45.33},{32.63,45.52},{33.59,45.85},{33.30,46.08},{31.74,46.33},{31.68,46.71},{30.75,46.58},{30.38,46.03},{29.60,45.29},{29.15,45.46},{28.68,45.30},{28.23,45.49},{28.49,45.60},{28.66,45.94},{28.93,46.26},{28.86,46.44},{29.07,46.52},{29.17,46.38},{29.76,46.35},{30.02,46.42},{29.84,46.53},{29.91,46.67},{29.56,46.93},{29.42,47.35},{29.05,47.51},{29.12,47.85},{28.67,48.12},{28.26,48.16},{27.52,48.47},{26.86,48.37},{26.62,48.22},{26.20,48.22},{25.95,47.99},{25.21,47.89},{24.87,47.74},{24.40,47.98},{23.76,47.99},{23.14,48.10},{22.71,47.88},{22.64,48.15},{22.09,48.42},{22.28,48.83},{22.56,49.09},{22.78,49.03},{22.52,49.48},{23.43,50.31},{23.92,50.42},{24.03,50.71},{23.53,51.58},{24.01,51.62},{24.55,51.89},{25.33,51.91},{26.34,51.83},{27.45,51.59},{28.24,51.57},{28.62,51.43},{28.99,51.60},{29.25,51.37},{30.16,51.42},{30.56,51.32},{30.62,51.82},{30.93,52.04},{31.79,52.10}};
static const struct { const char *n; double la, lo; } CITY[] = {
    {"Kyiv",50.45,30.52},{"Kharkiv",49.99,36.23},{"Odesa",46.48,30.73},{"Dnipro",48.47,35.04},{"Lviv",49.84,24.03},
    {"Donetsk",48.00,37.80},{"Zaporizhzhia",47.84,35.14},{"Kherson",46.64,32.62},{"Luhansk",48.57,39.31},{"Mariupol",47.10,37.54},
    {"Sumy",50.91,34.80},{"Sevastopol",44.60,33.52},{"Kramatorsk",48.74,37.58},{"Pokrovsk",48.28,37.18},{"Chernihiv",51.49,31.29},
    {"Mykolaiv",46.97,32.00},{"Melitopol",46.85,35.37},{"Kupiansk",49.71,37.61},{"Bakhmut",48.59,38.00},{"Kostiantynivka",48.53,37.71},
    {"Huliaipole",47.66,36.26},{"Vovchansk",50.29,36.94},{"Izium",49.21,37.25},{"Lyman",48.99,37.80},{"Siversk",48.87,38.10},
    {"Toretsk",48.40,37.85},{"Simferopol",44.95,34.10},{"Poltava",49.59,34.55},{"Vinnytsia",49.23,28.47},{"Kremenchuk",49.07,33.42},
    {"Dobropillia",48.47,37.08},{"Orikhiv",47.57,35.79},{"Enerhodar",47.50,34.66},{"Berdiansk",46.76,36.80},{"Kerch",45.36,36.47},
    {"Zhytomyr",50.25,28.66},{"Rivne",50.62,26.25},{"Lutsk",50.75,25.33},{"Ternopil",49.55,25.59},{"Khmelnytskyi",49.42,26.99},
    {"Ivano-Frankivsk",48.92,24.71},{"Uzhhorod",48.62,22.29},{"Chernivtsi",48.29,25.94},{"Cherkasy",49.44,32.06},
    {"Kropyvnytskyi",48.51,32.26},{"Bila Tserkva",49.80,30.12}};

/* ---------------------------------------------------------------- loading */
static void add_rings(Set *s, const JNode *co, int cls) {
    Poly *q = PUSH(s->p, s->n); q->cls = cls;
    for (JNode *r = co->child; r; r = r->next) q->nring++;
    q->len = xcalloc((size_t)q->nring, sizeof *q->len);
    q->ring = xcalloc((size_t)q->nring, sizeof *q->ring);
    int i = 0;
    for (JNode *r = co->child; r; r = r->next, i++) {
        int n = 0; for (JNode *c = r->child; c; c = c->next) n++;
        q->ring[i] = xcalloc((size_t)n, sizeof *q->ring[i]);
        for (JNode *c = r->child; c; c = c->next) {
            JNode *lo = c->t == J_ARR ? c->child : NULL, *la = lo ? lo->next : NULL;
            if (!la || lo->t != J_NUM || la->t != J_NUM) continue;
            q->ring[i][q->len[i]][0] = lo->n; q->ring[i][q->len[i]++][1] = la->n;
        }
    }
}
/* Old snapshots keep some areas in a GeometryCollection. */
static void add_geometry(Set *s, const JNode *g, int cls, int depth) {
    const char *t = j_str(g, "type"); JNode *co = j_get(g, "coordinates"), *gs = j_get(g, "geometries");
    if (!strcmp(t, "Polygon") && co) add_rings(s, co, cls);
    else if (!strcmp(t, "MultiPolygon") && co) { for (JNode *p = co->child; p; p = p->next) add_rings(s, p, cls); }
    else if (!strcmp(t, "GeometryCollection") && gs && depth < 4) for (JNode *p = gs->child; p; p = p->next) add_geometry(s, p, cls, depth + 1);
}
static void set_free(Set *s) {
    for (int i = 0; i < s->n; i++) {
        for (int k = 0; k < s->p[i].nring; k++) free(s->p[i].ring[k]);
        free(s->p[i].ring); free(s->p[i].len);
    }
    free(s->p); memset(s, 0, sizeof *s);
}
static bool has_failed(long long id) { for (int i = 0; i < nfailed; i++) if (failed[i] == id) return true; return false; }
void map_failed(long long id) {
    if (!id) { nfailed = 0; return; }
    if (has_failed(id)) return;
    if (nfailed == 16) nfailed = 0;
    failed[nfailed++] = id;
}
static const Set *map_get(long long id) {
    Set *o = &sets[0];
    for (int i = 0; i < 6; i++) {
        if (sets[i].id == id) { sets[i].used = ++tick; return &sets[i]; }
        if (sets[i].used < o->used) o = &sets[i];
    }
    const char *path = map_file(id); if (access(path, R_OK)) return NULL;
    JDoc g = j_load(path); JNode *fs = j_get(g.root, "features");
    if (!fs) { j_free(&g); unlink(path); map_failed(id); return NULL; }     /* broken file: fetch it again later */
    set_free(o); o->id = id; o->used = ++tick;
    for (JNode *f = fs->child; f; f = f->next) {
        const char *c = j_str(j_get(f, "properties"), "fill");
        int cls = !strcmp(c, "#a52714") ? P_OCC : !strcmp(c, "#880e4f") ? P_OLD : !strcmp(c, "#bcaaa4") ? P_UNK :
                  !strcmp(c, "#0f9d58") || !strcmp(c, "#0288d1") ? P_FREE : 0;
        if (cls) add_geometry(o, j_get(f, "geometry"), cls, 0);
    }
    j_free(&g);
    return o;
}

/* ---------------------------------------------------------------- raster */
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
typedef struct { uint8_t *px; int w, h; double sc, kx; } Img;
static void fill_poly(Img *m, const double (*const *ring)[2], const int *len, int nr, int cls) {
    static double *xs; static int cap;
    int tot = 0, w = m->w, h = m->h; double lo = 1e9, hi = -1e9;
    for (int r = 0; r < nr; r++) { tot += len[r]; for (int i = 0; i < len[r]; i++) { double la = ring[r][i][1]; if (la < lo) lo = la; if (la > hi) hi = la; } }
    if (cap < tot) { xs = xrealloc(xs, sizeof *xs * (size_t)tot); cap = tot; }
    for (int y = 0; y < h; y++) {
        double la = mlat - (y + 0.5 - h / 2.0) / m->sc; int n = 0;
        if (la < lo || la > hi) continue;
        for (int r = 0; r < nr; r++) for (int i = 0, j = len[r] - 1; i < len[r]; j = i++) {
            const double *a = ring[r][i], *b = ring[r][j];
            if ((a[1] > la) != (b[1] > la)) xs[n++] = ((a[0] + (la - a[1]) / (b[1] - a[1]) * (b[0] - a[0])) - mlon) * m->kx * m->sc + w / 2.0;
        }
        qsort(xs, (size_t)n, sizeof *xs, cmpd);
        for (int i = 0; i + 1 < n; i += 2) {
            double A = xs[i] < 0 ? 0 : xs[i], B = xs[i+1] > w ? w : xs[i+1];
            for (int x = (int)ceil(A - 0.5); x + 0.5 < B; x++) if (x >= 0 && x < w) m->px[y * w + x] = (uint8_t)cls;
        }
    }
}
static void fill_set(Img *m, const Set *s, bool only_occ) {
    static const int ORDER[4] = {P_FREE, P_UNK, P_OLD, P_OCC};
    for (int o = only_occ ? 2 : 0; o < 4; o++) for (int i = 0; i < s->n; i++)
        if (s->p[i].cls == ORDER[o]) fill_poly(m, (const double (*const *)[2])s->p[i].ring, s->p[i].len, s->p[i].nring, ORDER[o]);
}
/* Marks the pixels where occupation changed. Compares at three times the
 * resolution, because a month's changes are small next to one character. */
static void mark_changes(Img *m, const Set *now, const Set *then) {
    enum { K = 3 };
    size_t n = (size_t)(m->w * K) * (size_t)(m->h * K);
    Img a = {xcalloc(n, 1), m->w * K, m->h * K, m->sc * K, m->kx}, b = a; b.px = xcalloc(n, 1);
    fill_set(&a, now, true); fill_set(&b, then, true);
    for (int y = 0; y < m->h; y++) for (int x = 0; x < m->w; x++) {
        int gain = 0, loss = 0;
        for (int j = 0; j < K; j++) for (int i = 0; i < K; i++) {
            size_t q = (size_t)(y * K + j) * (size_t)a.w + (size_t)(x * K + i);
            gain += a.px[q] && !b.px[q]; loss += !a.px[q] && b.px[q];
        }
        if (gain + loss >= 2) m->px[y * m->w + x] = gain >= loss ? P_NEW : P_LOST;
    }
    free(a.px); free(b.px);
}

/* ---------------------------------------------------------------- drawing */
static const Area *area_of(long long id) { for (int i = 0; i < D->narea; i++) if (D->area[i].id == id) return &D->area[i]; return NULL; }
static const char *missing(long long id) {
    return map_offline ? "not downloaded (--offline)" : has_failed(id) ? "could not be downloaded, press r to retry" : "downloading…";
}
void map_draw(int y0, int y1) {
    int top = y0 + 2, rows = y1 - top + 1, w = W, h = rows * 2; if (rows < 4) return;
    /* tmux and screen reduce these to 8 colours if the terminal outside claims no
     * more. They are chosen to stay distinct: red, magenta, white, green, blue,
     * yellow and cyan. */
    static const int COL[NP] = {DEF, 160, 53, 250, 65, 60, 226, 51};
    static const uint32_t SYM[NP] = {' ', 0x2588, 0x2593, 0x2592, '+', 0xB7, 'X', 'o'};
    const char *nc = getenv("NO_COLOR"); bool mono = nc && *nc;
    if (!D->nmend) { t_put(1, y0, S_DIM, "The front line map has not been fetched yet."); return; }
    if (back > D->nmend - 1) back = D->nmend - 1;
    int at = D->nmend - 1 - back, bt = at - CMP[cmpi];
    const Snap *s = &D->snap[D->mend[at]], *o = cmpi && bt >= 0 ? &D->snap[D->mend[bt]] : NULL;
    const Set *now = map_get(s->id); if (!now && !has_failed(s->id)) map_want[0] = s->id;
    const Set *then = o ? map_get(o->id) : NULL; if (o && !then && !has_failed(o->id)) map_want[1] = o->id;

    double fx = w / 12.4, fy = h / 8.5;
    Img m = {xcalloc((size_t)(w * h), 1), w, h, (fx < fy ? fx : fy) * mz, cos(48.4 * M_PI / 180)};
    const double (*ua)[2] = UA; int ul = sizeof UA / sizeof *UA;
    fill_poly(&m, &ua, &ul, 1, P_BASE);
    if (now) fill_set(&m, now, false);
    if (now && then) mark_changes(&m, now, then);
    for (int y = 0; y < rows; y++) for (int x = 0; x < w; x++) {
        int a = m.px[2 * y * w + x], b = m.px[(2 * y + 1) * w + x];
        if (mono) t_cell(x, top + y, S_NORM, SYM[a && a != P_BASE ? a : b ? b : a]);
        else if (a) t_cell(x, top + y, ST(COL[a], COL[b], 0), 0x2580);
        else if (b) t_cell(x, top + y, ST(COL[b], DEF, 0), 0x2584);
    }
    bool *used = xcalloc((size_t)(w * rows), sizeof *used);
    enum { NCITY = sizeof CITY / sizeof *CITY };
    const Alert *al[NREGION]; int last = 0, nal = !back && alerts_fresh(D) ? alert_list(D, al, &last) - last : 0;
    for (int j = 0; j < 2 * NCITY; j++) {       /* cities under air alert first, so that they always fit */
        int i = j % NCITY; bool hot = false;
        for (int k = 0; k < nal; k++) hot |= !strcmp(al[k]->city, CITY[i].n);
        if (hot != (j < NCITY)) continue;
        int x = (int)floor((CITY[i].lo - mlon) * m.kx * m.sc + w / 2.0), y = (int)floor(((mlat - CITY[i].la) * m.sc + h / 2.0) / 2);
        int l = u_len(CITY[i].n) + 1; bool ok = y >= 0 && y < rows && x >= 0 && x + l < w;
        for (int k = -1; ok && k <= l; k++) if (x + k >= 0 && x + k < w && used[y * w + x + k]) ok = false;
        if (!ok) continue;
        const char *c = CITY[i].n;
        for (int k = 0; k < l; k++) {
            int p = m.px[(2 * y + 1) * w + x + k]; used[y * w + x + k] = true;
            bool light = p == P_NEW || p == P_LOST || p == P_UNK;
            if (hot) { t_cell(x + k, top + y, mono ? ST(DEF, DEF, REV) : ST(160, 231, BOLD), k ? u_next(&c) : '!'); continue; }
            t_cell(x + k, top + y, ST(light && !mono ? 16 : p || mono ? 231 : DEF, mono ? DEF : COL[p], light && !mono ? 0 : BOLD), k ? u_next(&c) : 0x2022);
        }
    }
    free(used); free(m.px);

    int x = t_put(1, y0, back < D->nmend - 1 ? S_BLUE : S_DIM, "« ");
    x = t_put(x, y0, S_BOLD, fdate(s->date)); x = t_put(x, y0, back ? S_BLUE : S_DIM, " »") + 2;
    if (!now) t_put(x, y0, S_YEL, fmt("This map: %s", missing(s->id)));
    else if (!cmpi) t_put(x, y0, S_DIM, "changes not shown (d)");
    else if (!o) t_put(x, y0, S_DIM, "no earlier map to compare with");
    else if (!then) t_put(x, y0, S_YEL, fmt("Map for %s: %s", fdate(o->date), missing(o->id)));
    else {
        const Area *a = area_of(s->id), *b = area_of(o->id); x = t_put(x, y0, S_NORM, fmt("changes since %s", fdate(o->date)));
        if (a && b) { double c = a->after + a->before - b->after - b->before; t_put(x + 1, y0, c > 0 ? S_RED : S_GREEN, fmt("%s km² occupied", numsign(lround(c)))); }
    }
    static const struct { int c; const char *n; } L[6] = {{P_OCC,"occupied"},{P_OLD,"pre-2022"},{P_UNK,"unclear"},{P_FREE,"liberated"},{P_NEW,"newly occupied"},{P_LOST,"no longer"}};
    if (nal && W >= 78) t_put(W - 13, y0, mono ? ST(DEF, DEF, REV) : ST(160, 231, BOLD), "! air alert");
    x = 1;
    for (int i = 0; i < (cmpi ? 6 : 4); i++) {
        t_cell(x, y0 + 1, mono ? S_NORM : ST(COL[L[i].c], DEF, 0), mono ? SYM[L[i].c] : 0x2588);
        x = t_put(x + 2, y0 + 1, S_NORM, L[i].n) + 1;
    }
}
void map_show(int date) {
    for (int i = 0; i < D->nmend; i++)
        if (period_start(D->snap[D->mend[i]].date, U_MONTH) == period_start(date, U_MONTH)) back = D->nmend - 1 - i;
}
bool map_key(int k) {
    double st = 1.2 / mz;
    switch (k) {
    case K_LEFT: mlon -= st * 1.6; break; case K_RIGHT: mlon += st * 1.6; break;
    case K_UP: mlat += st; break;         case K_DOWN: mlat -= st; break;
    case '+': case '=': if (mz < 60) mz *= 1.5; break;
    case '-': if (mz > 1.01) mz /= 1.5; break;
    case 'a': mz = 1; mlon = 31.2; mlat = 48.35; break;
    case 'e': mz = 3; mlon = 37.2; mlat = 48.5; break;
    case K_PGUP: case ',': if (back < D->nmend - 1) back++; break;
    case K_PGDN: case '.': if (back) back--; break;
    case K_HOME: back = D->nmend ? D->nmend - 1 : 0; break;
    case K_END: back = 0; break;
    case 'd': cmpi = (cmpi + 1) % 3; break;
    default: return false;
    }
    if (mlon < 22) mlon = 22;
    if (mlon > 41) mlon = 41;
    if (mlat < 44) mlat = 44;
    if (mlat > 53) mlat = 53;
    return true;
}
