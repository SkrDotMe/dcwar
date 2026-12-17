#define _GNU_SOURCE
#include "views.h"
#include "map.h"
#include "term.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Data *D;
char v_status[160];

enum { V_OVER, V_DAYS, V_PER, V_CHART, V_RAIDS, V_FRONT, V_ORYX, V_REC, V_NEWS, V_HELP, V_FIND, NVIEW };
static int view, prev_view;

typedef struct { int cur, top; } List;
static void clampi(int *v, int lo, int hi) { if (*v > hi) *v = hi; if (*v < lo) *v = lo; }
static void list_fit(List *l, int n, int rows) {
    if (rows < 1) rows = 1;
    clampi(&l->cur, 0, n - 1);
    if (l->cur < l->top) l->top = l->cur;
    if (l->cur >= l->top + rows) l->top = l->cur - rows + 1;
    clampi(&l->top, 0, n > rows ? n - rows : 0);
}
static bool list_key(List *l, int k, int n) {
    int pg = H > 12 ? H - 8 : 4;
    switch (k) {
    case K_UP: case 'k': l->cur--; break;
    case K_DOWN: case 'j': l->cur++; break;
    case K_PGUP: l->cur -= pg; break;
    case K_PGDN: case ' ': l->cur += pg; break;
    case K_HOME: l->cur = 0; break;
    case K_END: l->cur = n - 1; break;
    default: return false;
    }
    clampi(&l->cur, 0, n - 1);
    return true;
}
static void scrollbar(int x, int y, int rows, const List *l, int n) {
    if (n <= rows) return;
    int s = rows * rows / n; if (s < 1) s = 1;
    int p = (int)((long)l->top * (rows - s) / (n - rows));
    for (int i = 0; i < rows; i++) t_cell(x, y + i, S_DIM, i >= p && i < p + s ? 0x2588 : 0x2502);
}
static int  daysel = INT_MAX;                           /* selected day */
static bool daydet;
static int  daycol;
static int  top_y(void) { return 2; }
static int  bot_y(void) { return H - 2; }               /* last content row */
static double pct(double a, double b) { return b > 0 ? 100 * a / b : NAN; }

static const char *stamp(time_t t, bool full) {
    struct tm tm; if (!t) return "";
    localtime_r(&t, &tm);
    return full ? fmt("%s %d %.3s %d at %02d:%02d", WD[(tm.tm_wday + 6) % 7], tm.tm_mday, MONTHS[tm.tm_mon], tm.tm_year + 1900, tm.tm_hour, tm.tm_min)
                : fmt("%2d %.3s %02d:%02d", tm.tm_mday, MONTHS[tm.tm_mon], tm.tm_hour, tm.tm_min);
}

/* ---------------------------------------------------------------- 1 overview */
static void spark(int x, int y, int w, int cat, int idx) {
    int mx = 1;
    for (int i = 0; i < w; i++) { int j = idx - w + 1 + i; if (j >= 0 && D->day[j].inc[cat] > mx) mx = D->day[j].inc[cat]; }
    for (int i = 0; i < w; i++) {
        int j = idx - w + 1 + i, v = j >= 0 ? D->day[j].inc[cat] : NA; if (v == NA || v < 0) v = 0;
        t_cell(x + i, y, v ? S_BLUE : S_DIM, v ? 0x2581 + (uint32_t)((long)v * 7 / mx) : 0x2581);
    }
}
static void draw_over(void) {
    int n = D->nday, y = top_y(), i = n - 1;
    const Day *d = &D->day[i];
    int x = t_put(1, y, S_BOLD, fmt("Russian losses %s", fdate(d->date)));
    t_put(x + 1, y, S_DIM, fmt("· day %s of the war · General Staff of Ukraine", num(d->date - WAR_START + 1)));
    y++;
    int sw = W >= 90 ? (W - 76 < 30 ? W - 76 : 30) : 0;
    t_putr(26, y, 9, S_DIM, "day"); t_putr(35, y, 9, S_DIM, "7d avg"); t_putr(44, y, 9, S_DIM, "30d avg");
    t_putr(53, y, 9, S_DIM, "change"); t_putr(62, y, 12, S_DIM, "total");
    if (sw) t_putw(76, y, sw, S_DIM, "last 30 days");
    for (int c = 0; c < NC; c++) {
        y++; if (y > bot_y()) return;
        double a = avg(D, c, i, 30), b = avg(D, c, i - 30, 30);
        t_putw(1, y, 25, c ? S_NORM : S_BOLD, CAT[c]);
        t_putr(26, y, 9, d->inc[c] > 0 ? S_YEL : S_DIM, numsign(d->inc[c]));
        t_putr(35, y, 9, S_NORM, dec1(avg(D, c, i, 7)));
        t_putr(44, y, 9, S_NORM, dec1(a));
        if (b > 0 && a >= 0) {
            double ch = 100 * (a - b) / b;
            t_putr(53, y, 9, ch > 5 ? S_RED : ch < -5 ? S_GREEN : S_DIM, fabs(ch) > 999 ? ">999%" : fmt("%+.0f%%", ch));
        } else t_putr(53, y, 9, S_DIM, "–");
        t_putr(62, y, 12, c ? S_NORM : S_BOLD, num(d->tot[c]));
        if (sw) spark(76, y, sw, c, i);
    }
    y += H >= 25 ? 2 : 1;
    if (D->narea && y <= bot_y()) {
        const Area *a = &D->area[D->narea - 1], *b = D->narea > 1 ? a - 1 : NULL;
        x = t_put(1, y, S_HEAD, "Front line ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("%s km² occupied (%s%%)%s · %s", num(lround(a->after + a->before)), dec1(a->pct),
            b ? fmt(", %s km² this month", numsign(lround(a->after + a->before - b->after - b->before))) : "", fdate(a->date)));
        y++;
    }
    if (D->nraid && y <= bot_y()) {
        const Raid *r = &D->raid[D->nraid - 1]; long l = 0, t = 0; int from = r->date - 29;
        for (int k = D->nraid - 1; k >= 0 && D->raid[k].date >= from; k--) { l += D->raid[k].launched; t += D->raid[k].destroyed; }
        x = t_put(1, y, S_HEAD, "Air raids  ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("%s launched in 30 days, %s%% intercepted · until %s", num(l), dec1(pct((double)t, (double)l)), fdate(r->date)));
        y++;
    }
    if (y <= bot_y()) {
        x = t_put(1, y, S_HEAD, "Civilians  ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("UN verified: %s killed, %s injured (%s)", num(UN_KILLED), num(UN_INJURED), fdate(parse_iso(UN_DATE))));
        y++;
    }
    /* News on the right in a wide window, otherwise below. */
    int nx = 1, ny = y + 1, nw = W - 2;
    if (W >= 150) { nx = 110; ny = top_y(); nw = W - 111; }
    if (ny + 1 <= bot_y() && D->nnews) {
        t_put(nx, ny++, S_HEAD, "Latest news");
        for (int k = 0; k < D->nnews && ny <= bot_y(); k++, ny++) {
            int q = t_put(nx, ny, S_DIM, stamp(D->news[k].t, false));
            t_putw(q + 1, ny, nx + nw - q - 1, S_NORM, D->news[k].title);
        }
    }
}

/* ---------------------------------------------------------------- 2 days */
/* The day's air raids and front line events as text. */
static void day_notes(int x, int y, int w, int ymax, const Day *d) {
    if (d->dir && y <= ymax) t_putw(x, y++, w, S_NORM, fmt("Heaviest losses in the direction of %s", d->dir));
    const Raid *r = raid_at(D, d->date);
    if (y > ymax) return;
    if (r) {
        t_putw(x, y++, w, S_HEAD, fmt("Air raids: %s launched, %s intercepted (%s%%)", num(r->launched), num(r->destroyed), dec1(pct(r->destroyed, r->launched))));
        for (int i = first_model(D, d->date); i < D->nmodel && D->model[i].date == d->date && y <= ymax; i++)
            t_putw(x + 2, y++, w - 2, S_NORM, fmt("%s: %s / %s", D->model[i].model, num(D->model[i].launched), num(D->model[i].destroyed)));
    } else t_putw(x, y++, w, S_DIM, D->nraid && d->date > D->raid[D->nraid-1].date
            ? fmt("Air raids: data only goes up to %s", fdate(D->raid[D->nraid-1].date)) : "Air raids: no entry for this day");
    bool any = false;
    for (int i = 0; i < D->nevent && y <= ymax; i++) {
        if (D->event[i].date != d->date) continue;
        if (!any) { t_putw(x, y++, w, S_HEAD, "Front line (DeepState)"); any = true; }
        Lines l = wrap_text(D->event[i].text, w - 2);
        for (int k = 0; k < l.n && y <= ymax; k++) t_putw(x + 2, y++, w - 2, S_NORM, l.v[k]);
        free_lines(&l);
    }
}
static void day_detail(int x, int w, int idx) {
    const Day *d = &D->day[idx]; int y = top_y();
    t_putw(x, y++, w, S_BOLD, fmt("%s %s · day %s of the war", WD[weekday(d->date)], fdate(d->date), num(d->date - WAR_START + 1)));
    t_putr(x + 25, y, 9, S_DIM, "day"); t_putr(x + 34, y, 11, S_DIM, "total"); t_putr(x + 45, y, 10, S_DIM, "rank");
    for (int c = 0; c < NC; c++) {
        y++; if (y > bot_y()) return;
        int r = d->inc[c] > 0 ? rank_of(D, c, idx) : 0;
        t_putw(x, y, 25, c ? S_NORM : S_BOLD, CAT[c]);
        t_putr(x + 25, y, 9, d->inc[c] > 0 ? S_YEL : d->inc[c] < 0 && d->inc[c] != NA ? S_RED : S_DIM, numsign(d->inc[c]));
        t_putr(x + 34, y, 11, S_NORM, num(d->tot[c]));
        t_putr(x + 45, y, 10, r && r <= 10 ? S_YEL : S_DIM, r ? fmt("#%s", num(r)) : "");
    }
    if (w >= 100) day_notes(x + 60, top_y() + 1, w - 61, bot_y(), d);
    else day_notes(x, y + (H >= 30 ? 2 : 1), w, bot_y(), d);
}
static void draw_days(void) {
    static List L; int n = D->nday, sel = day_index(D, daysel); if (sel < 0) sel = 0;
    bool wide = W >= 124;
    if (daydet && !wide) { day_detail(1, W - 2, sel); return; }
    int lw = wide ? W - 60 : W - 1, rows = bot_y() - top_y(), y = top_y(), nc = (lw - 17) / 10;
    if (nc > NC) nc = NC;
    clampi(&daycol, 0, NC - nc);
    L.cur = n - 1 - sel; list_fit(&L, n, rows);
    t_put(1, y, S_DIM, "day");
    for (int c = 0; c < nc; c++) t_putr(16 + c * 10, y, 10, S_DIM, CATS[daycol + c]);
    for (int i = 0; i < rows && L.top + i < n; i++) {
        const Day *d = &D->day[n - 1 - L.top - i]; int yy = y + 1 + i, wd = weekday(d->date);
        t_put(1, yy, wd == 6 ? S_DIM : S_NORM, fmt("%s %s", WD[wd], fdate(d->date)));
        for (int c = 0; c < nc; c++) {
            int v = d->inc[daycol + c];
            t_putr(16 + c * 10, yy, 10, v == NA || !v ? S_DIM : v < 0 ? S_RED : S_NORM, v > 0 ? num(v) : numsign(v));
        }
        if (L.top + i == L.cur) t_restyle(0, yy, lw - 1, S_SEL);
    }
    scrollbar(lw - 1, y + 1, rows, &L, n);
    if (wide) day_detail(lw + 2, W - lw - 3, sel);
}
static bool key_days(int k) {
    int n = D->nday, sel = day_index(D, daysel); if (sel < 0) sel = 0;
    bool det = daydet && W < 124;
    if (k == K_ENTER) { daydet = !daydet; return true; }
    if (k == K_ESC && daydet) { daydet = false; return true; }
    if (!det && (k == K_LEFT || k == K_RIGHT)) { daycol += k == K_LEFT ? -1 : 1; clampi(&daycol, 0, NC - 1); return true; }
    if (det && k == K_LEFT) k = K_DOWN;                 /* left = older day */
    else if (det && k == K_RIGHT) k = K_UP;
    List l = { n - 1 - sel, 0 };
    if (!list_key(&l, k, n)) return false;
    daysel = D->day[n - 1 - l.cur].date;
    return true;
}

/* ---------------------------------------------------------------- 3 periods */
static Unit punit = U_MONTH; static bool pavg; static List pl; static int pcol;
static void draw_per(void) {
    Period *p; int n = build_periods(D, punit, &p), y = top_y(), x = 1;
    for (int u = U_WEEK; u < NU; u++) x = t_put(x, y, u == (int)punit ? S_SEL : S_DIM, fmt(" %s ", UNIT[u])) + 1;
    t_put(x + 1, y, S_DIM, pavg ? "daily average" : "sum");
    y++;
    int nc = (W - 19) / 10, rows = bot_y() - y; if (nc > NC + 2) nc = NC + 2;
    clampi(&pcol, 0, NC + 2 - nc);
    t_put(1, y, S_DIM, "period");
    for (int c = 0; c < nc; c++) { int k = pcol + c; t_putr(16 + c * 10, y, 10, S_DIM, k < NC ? CATS[k] : k == NC ? "Air raids" : "interc. %"); }
    list_fit(&pl, n, rows);
    for (int i = 0; i < rows && pl.top + i < n; i++) {
        const Period *q = &p[n - 1 - pl.top - i]; int yy = y + 1 + i;
        t_put(1, yy, S_NORM, fmt("%s%s", period_name(q, punit, false), q->partial ? " *" : ""));
        for (int c = 0; c < nc; c++) {
            int k = pcol + c; const char *s = "–"; bool ok = true;
            if (k < NC) { ok = q->known[k] > 0; if (ok) s = pavg ? dec1((double)q->sum[k] / q->known[k]) : num(q->sum[k]); }
            else { ok = q->rdays > 0; if (ok) s = k == NC ? (pavg ? dec1((double)q->rl / q->ndays) : num(q->rl)) : dec1(pct(q->rd, q->rl)); }
            t_putr(16 + c * 10, yy, 10, ok ? S_NORM : S_DIM, s);
        }
        if (pl.top + i == pl.cur) t_restyle(0, yy, W - 1, S_SEL);
    }
    scrollbar(W - 1, y + 1, rows, &pl, n);
    free(p);
}
static bool key_per(int k) {
    Period *p; int n = build_periods(D, punit, &p); bool r = true;
    int at = p && n ? p[n - 1 - (pl.cur < n ? pl.cur : n - 1)].end : 0;
    if (k == K_ENTER) { daysel = at; view = V_DAYS; daydet = false; }
    else if (k == 'a') pavg = !pavg;
    else if (k == K_LEFT) { if (pcol) pcol--; }
    else if (k == K_RIGHT) pcol++;
    else if (k == '+' || k == '-') {
        Unit nu = (Unit)(k == '-' ? (punit > U_WEEK ? punit - 1 : punit) : (punit < U_YEAR ? punit + 1 : punit));
        if (nu != punit) {                              /* keep the same point in time selected */
            free(p); punit = nu; n = build_periods(D, punit, &p);
            for (int i = 0; i < n; i++) if (p[i].start <= at) pl.cur = n - 1 - i;
        }
    } else r = list_key(&pl, k, n);
    free(p);
    return r;
}

/* ---------------------------------------------------------------- 4 chart */
static Unit cunit = U_WEEK; static int cser, cdate = INT_MAX, cfirst; static bool ccum;
static long nice_max(long v) {
    long b = 1; if (v < 4) return 4;
    for (;; b *= 10) { if (v <= b) return b; if (v <= 2 * b) return 2 * b; if (v <= 4 * b) return 4 * b; if (v <= 6 * b) return 6 * b; if (v <= 8 * b) return 8 * b; }
}
static const char *ser_name(int s) { return s < NC ? CAT[s] : s == NC ? "Air raids: launched" : "Air raids: intercepted"; }
static int cother = -1; static bool cavg, cyear;        /* overlays: second category, average, year earlier */
static const int AVGN[NU] = {7, 4, 3, 4, 3};
static const char *AVGS[NU] = {"7-day average", "4-week average", "3-month average", "4-quarter average", "3-year average"};
static long *series(const Period *p, int n, int s) {
    long *v = xcalloc((size_t)n, sizeof *v), run = 0;
    for (int i = 0; i < n; i++) {
        if (s < NC) v[i] = ccum ? p[i].tot[s] : p[i].known[s] ? p[i].sum[s] : NA;
        else { int q = s == NC ? p[i].rl : p[i].rd; run += q; v[i] = p[i].rdays ? (ccum ? run : q) : NA; }
    }
    return v;
}
static long *moving(const Period *p, const long *v, int n, int k) {
    long *a = xcalloc((size_t)n, sizeof *a);
    for (int i = 0; i < n; i++) {
        long sum = 0; int m = 0;
        for (int j = i - k + 1; j <= i; j++) if (j >= 0 && v[j] != NA && !p[j].partial) { sum += v[j]; m++; }
        a[i] = m == k ? lround((double)sum / k) : NA;
    }
    return a;
}
static int year_before(int day, Unit u) {
    int y, m, d; if (u == U_WEEK) return day - 364;     /* the same weekday */
    day_to_ymd(day, &y, &m, &d); if (m == 2 && d == 29) d = 28;
    return ymd_to_day(y - 1, m, d);
}
static long *shifted(const Period *p, const long *v, int n, Unit u) {
    long *a = xcalloc((size_t)n, sizeof *a); int j = 0;
    for (int i = 0; i < n; i++) {
        int want = year_before(period_start(p[i].start, u), u); a[i] = NA;
        while (j < n && period_start(p[j].start, u) < want) j++;
        if (j < n && period_start(p[j].start, u) == want) a[i] = v[j];
    }
    return a;
}
static void draw_chart(void) {
    Period *p; int n = build_periods(D, cunit, &p), y0 = top_y();
    int x0 = 11, pw = W - x0 - 1, yt = y0 + 3, ph = bot_y() - 1 - yt; if (!n || ph < 3 || pw < 10) { free(p); return; }
    long *v = series(p, n, cser);
    long *ov[3] = {cother >= 0 ? series(p, n, cother) : NULL, cyear ? shifted(p, v, n, cunit) : NULL,
                   cavg && !ccum ? moving(p, v, n, AVGN[cunit]) : NULL};
    static const uint32_t OC[3] = {213, 214, 231}, OG[3] = {0xD7, 0x2022, 0x2501};
    int sel = 0; for (int i = 0; i < n; i++) if (p[i].start <= cdate) sel = i;
    int bw = pw / n; if (bw < 1) bw = 1; if (bw > 12) bw = 12;
    int gap = bw >= 3 ? 1 : 0, vis = pw / bw; if (vis > n) vis = n;
    if (cdate == INT_MAX) cfirst = n - vis;
    if (sel < cfirst) cfirst = sel;
    if (sel >= cfirst + vis) cfirst = sel - vis + 1;
    clampi(&cfirst, 0, n - vis);

    int x = t_put(1, y0, S_BOLD, ser_name(cser));
    x = t_put(x + 2, y0, S_DIM, ccum ? "running total" : "sum per period") + 2;
    for (int u = U_DAY; u < NU; u++) x = t_put(x, y0, u == (int)cunit ? S_SEL : S_DIM, fmt(" %s ", UNIT[u]));
    x = t_put(1, y0 + 1, S_YEL, fmt("%s%s: ", period_name(&p[sel], cunit, true), p[sel].partial ? " (in progress)" : ""));
    x = t_put(x, y0 + 1, S_BOLD, num(v[sel]));
    if (!ccum && cunit != U_DAY && v[sel] != NA) {
        int k = cser < NC ? p[sel].known[cser] : p[sel].ndays;
        x = t_put(x, y0 + 1, S_DIM, fmt(" · %s per day", dec1((double)v[sel] / k)));
    }
    if (!ccum && sel && v[sel] != NA && v[sel-1] != NA && v[sel-1] > 0 && !p[sel].partial)
        t_put(x, y0 + 1, S_DIM, fmt(" · %+.0f%% on previous", 100.0 * (double)(v[sel] - v[sel-1]) / (double)v[sel-1]));

    /* The year before and the average share the scale of the bars; another category has its own. */
    long mx = 0, mo = 0;
    for (int i = cfirst; i < cfirst + vis; i++) {
        if (v[i] != NA && v[i] > mx) mx = v[i];
        if (ov[1] && ov[1][i] != NA && ov[1][i] > mx) mx = ov[1][i];
        if (ov[0] && ov[0][i] != NA && ov[0][i] > mo) mo = ov[0][i];
    }
    mx = nice_max(mx); mo = nice_max(mo);
    for (int r = 0; r < ph; r++) {
        bool tick = r == 0 || r == ph - 1 || (ph >= 8 && r == ph / 2);
        t_cell(x0 - 1, yt + r, S_DIM, tick ? 0x253C : 0x2502);
        if (tick) t_putr(0, yt + r, x0 - 1, S_DIM, num(r == ph - 1 ? 0 : lround((double)mx * (ph - r) / ph)));
    }
    int next = 0;
    for (int i = 0; i < vis; i++) {
        int j = cfirst + i, bx = x0 + i * bw; long val = v[j];
        uint32_t st = j == sel ? S_YEL : p[j].partial ? S_DIM : cser < NC ? S_BLUE : S_RED;
        if (val == NA || val <= 0) { if (j == sel) t_fill(bx, yt + ph - 1, bw - gap, S_YEL, 0x2581); }
        else {
            int lv = (int)((double)val * ph * 8 / (double)mx + 0.5); if (lv < 1) lv = 1;
            for (int r = 0; r < ph && lv > 0; r++, lv -= 8)
                t_fill(bx, yt + ph - 1 - r, bw - gap, st, lv >= 8 ? 0x2588 : 0x2580 + (uint32_t)lv);
        }
        for (int o = 2; o >= 0; o--) {
            if (!ov[o] || ov[o][j] == NA || ov[o][j] < 0) continue;
            int r = (int)((double)ov[o][j] * ph / (double)(o ? mx : mo)); clampi(&r, 0, ph - 1);
            if (o < 2) t_over(bx + (bw - gap) / 2, yt + ph - 1 - r, OC[o], OG[o]);
            else for (int k = 0; k < bw; k++) t_over(bx + k, yt + ph - 1 - r, OC[o], OG[o]);
        }
        const char *s = period_name(&p[j], cunit, false);
        if (bx >= next && bx + u_len(s) < W) { t_put(bx, yt + ph, S_DIM, s); next = bx + u_len(s) + 3; }
    }
    if (cfirst > 0) t_cell(x0, yt - 1, S_DIM, 0x2190);
    if (cfirst + vis < n) t_cell(W - 2, yt - 1, S_DIM, 0x2192);
    x = x0 + 2;
    for (int o = 2; o >= 0; o--) if (ov[o]) {
        long q = ov[o][sel]; const char *s;
        if (o == 2) s = fmt("%s %s", AVGS[cunit], num(q));
        else if (o == 0) s = fmt("%s %s (top %s)", cother < NC ? CAT[cother] : cother == NC ? "Raids launched" : "Raids intercepted", num(q), num(mo));
        else if (q != NA && q > 0 && v[sel] != NA && !p[sel].partial) s = fmt("year earlier %s (%+.0f%%)", num(q), 100.0 * (double)(v[sel] - q) / (double)q);
        else s = fmt("year earlier %s", num(q));
        t_cell(x, yt - 1, ST(OC[o], DEF, BOLD), OG[o]); int l = u_len(s); x = t_putw(x + 2, yt - 1, l < W - x - 5 ? l : W - x - 5, S_NORM, s) + 2;
        if (x > W - 12) break;
    }
    for (int o = 0; o < 3; o++) free(ov[o]);
    free(v); free(p);
}
static bool key_chart(int k) {
    Period *p; int n = build_periods(D, cunit, &p), sel = 0; bool r = true;
    for (int i = 0; i < n; i++) if (p[i].start <= cdate) sel = i;
    int mv = 0;
    switch (k) {
    case K_UP: cser = (cser + NC + 1) % (NC + 2); break;
    case K_DOWN: cser = (cser + 1) % (NC + 2); break;
    case K_LEFT: mv = -1; break;  case K_RIGHT: mv = 1; break;
    case K_PGUP: mv = -20; break; case K_PGDN: mv = 20; break;
    case K_HOME: mv = -n; break;  case K_END: mv = n; break;
    case '-': if (cunit > U_DAY) cunit--; break;
    case '+': if (cunit < U_YEAR) cunit++; break;
    case 'c': ccum = !ccum; break;
    case 'm': cavg = !cavg; break;
    case 'y': cyear = !cyear; break;
    case 'x': cother = cother < 0 ? (cser + 1) % (NC + 2) : cother + 1;
              if (cother == cser) cother++;
              if (cother >= NC + 2) cother = -1;
              break;
    case K_ENTER: if (n) { daysel = p[sel].end; view = V_DAYS; daydet = false; } break;
    default: r = false;
    }
    if (mv && n) { sel += mv; clampi(&sel, 0, n - 1); cdate = p[sel].start; }
    free(p);
    return r;
}

/* ---------------------------------------------------------------- 5 air raids */
static Unit runit = U_DAY; static List rl;
typedef struct { const char *m; int l, d; } Agg;
static int cmp_agg(const void *a, const void *b) { return ((const Agg *)b)->l - ((const Agg *)a)->l; }
static int raid_periods(Period **out) {
    Period *p; int n = build_periods(D, runit, &p), k = 0;
    for (int i = 0; i < n; i++) if (p[i].rdays) p[k++] = p[i];
    *out = p; return k;
}
static void draw_raids(void) {
    Period *p; int n = raid_periods(&p), y = top_y(), x = 1;
    for (int u = U_DAY; u < NU; u++) x = t_put(x, y, u == (int)runit ? S_SEL : S_DIM, fmt(" %s ", UNIT[u])) + 1;
    if (!n) { t_put(1, y + 2, S_DIM, "Air raid data has not been fetched yet."); free(p); return; }
    if (W >= 90) t_put(x + 1, y, S_DIM, fmt("CSIS, data until %s", fdate(D->raid[D->nraid-1].date)));
    y++;
    int rows = bot_y() - y, lw = 40; list_fit(&rl, n, rows);
    t_put(1, y, S_DIM, "period"); t_putr(12, y, 10, S_DIM, "launched"); t_putr(22, y, 9, S_DIM, "interc."); t_putr(31, y, 7, S_DIM, "%");
    for (int i = 0; i < rows && rl.top + i < n; i++) {
        const Period *q = &p[n - 1 - rl.top - i]; int yy = y + 1 + i;
        t_put(1, yy, S_NORM, period_name(q, runit, false));
        t_putr(12, yy, 10, S_NORM, num(q->rl)); t_putr(22, yy, 9, S_NORM, num(q->rd));
        double r = pct(q->rd, q->rl); t_putr(31, yy, 7, r >= 85 ? S_GREEN : r < 60 ? S_RED : S_NORM, dec1(r));
        if (rl.top + i == rl.cur) t_restyle(0, yy, lw - 1, S_SEL);
    }
    scrollbar(lw - 1, y + 1, rows, &rl, n);

    const Period *q = &p[n - 1 - rl.cur]; Agg *a = NULL; int na = 0; x = lw + 2;
    for (int i = first_model(D, q->start); i < D->nmodel && D->model[i].date <= q->end; i++) {
        int k = 0; while (k < na && strcmp(a[k].m, D->model[i].model)) k++;
        if (k == na) { a = xrealloc(a, sizeof *a * (size_t)(na + 1)); a[na++] = (Agg){D->model[i].model, 0, 0}; }
        a[k].l += D->model[i].launched; a[k].d += D->model[i].destroyed;
    }
    if (na) qsort(a, (size_t)na, sizeof *a, cmp_agg);
    int w = W - x - 1; if (w > 70) w = 70;
    int nw = w - 20; y = top_y() + 1;
    t_putw(x, y++, w, S_BOLD, period_name(q, runit, true));
    t_putw(x, y, nw, S_DIM, "weapon type"); t_putr(x + nw, y, 8, S_DIM, "lnch."); t_putr(x + nw + 8, y, 6, S_DIM, "int."); t_putr(x + nw + 14, y, 6, S_DIM, "%");
    for (int i = 0; i < na; i++) {
        if (++y > bot_y()) break;
        if (y == bot_y() && i < na - 1) { t_putw(x, y, w, S_DIM, fmt("… and %d more", na - i)); break; }
        t_putw(x, y, nw, S_NORM, a[i].m); t_putr(x + nw, y, 8, S_NORM, num(a[i].l));
        t_putr(x + nw + 8, y, 6, S_NORM, a[i].d > 9999 ? fmt("%d", a[i].d) : num(a[i].d)); t_putr(x + nw + 14, y, 6, S_DIM, dec1(pct(a[i].d, a[i].l)));
    }
    free(a); free(p);
}
static bool key_raids(int k) {
    if (k == '+' || k == '-') {
        Period *p; int n = raid_periods(&p), at = n ? p[n - 1 - (rl.cur < n ? rl.cur : n - 1)].end : 0; free(p);
        if (k == '-' && runit > U_DAY) runit--;
        if (k == '+' && runit < U_YEAR) runit++;
        n = raid_periods(&p);
        for (int i = 0; i < n; i++) if (p[i].start <= at) rl.cur = n - 1 - i;
        free(p); return true;
    }
    Period *p; int n = raid_periods(&p); bool r;
    if (k == K_ENTER && n) { daysel = p[n - 1 - (rl.cur < n ? rl.cur : n - 1)].end; view = V_DAYS; r = true; }
    else r = list_key(&rl, k, n);
    free(p);
    return r;
}

/* ---------------------------------------------------------------- 6 front line */
static int frsub; static List fa, fe;
static void draw_areas(void) {
    int n = D->narea, y = top_y(), rows = bot_y() - y; list_fit(&fa, n, rows);
    if (!n) { t_put(1, y, S_DIM, "Area data has not been fetched yet."); return; }
    t_put(1, y, S_DIM, "month"); t_putr(12, y, 13, S_DIM, "occupied km²"); t_putr(25, y, 9, S_DIM, "% of UA"); t_putr(34, y, 11, S_DIM, "change km²");
    t_putr(45, y, 10, S_DIM, "km²/day"); t_putr(55, y, 11, S_DIM, "unclear");
    double mx = 1; for (int i = 1; i < n; i++) {
        double c = fabs(D->area[i].after + D->area[i].before - D->area[i-1].after - D->area[i-1].before); if (c > mx && D->area[i].date > ymd_to_day(2023,1,1)) mx = c; }
    for (int r = 0; r < rows && fa.top + r < n; r++) {
        int i = n - 1 - fa.top - r, yy = y + 1 + r, Y, M, Dd; const Area *a = &D->area[i]; day_to_ymd(a->date, &Y, &M, &Dd);
        t_put(1, yy, S_NORM, fmt("%.3s %d%s", MONTHS[M-1], Y, i == n - 1 ? " *" : ""));
        t_putr(12, yy, 13, S_NORM, num(lround(a->after + a->before))); t_putr(25, yy, 9, S_NORM, dec1(a->pct));
        if (i) {
            const Area *b = a - 1; double c = a->after + a->before - b->after - b->before; int dd = a->date - b->date;
            uint32_t st = c > 0 ? S_RED : S_GREEN;
            t_putr(34, yy, 11, st, numsign(lround(c))); t_putr(45, yy, 10, st, dd > 0 ? dec1(c / dd) : "–");
            int bw = W - 70; if (bw > 60) bw = 60;
            if (bw > 8) { int l = (int)(fabs(c) / mx * bw); bool cut = l > bw; if (cut) l = bw;
                t_fill(68, yy, l, st, 0x2588); if (cut) t_cell(68 + l, yy, st, 0x25B6); }
        }
        t_putr(55, yy, 11, S_DIM, num(lround(a->unknown)));
        if (fa.top + r == fa.cur) t_restyle(0, yy, 67, S_SEL);
    }
    scrollbar(W - 1, y + 1, rows, &fa, n);
}
static void draw_events(void) {
    int n = D->nevent, y = top_y(), fh = H >= 30 ? 6 : 4, rows = bot_y() - y - fh; list_fit(&fe, n, rows);
    if (!n) { t_put(1, y, S_DIM, "Events have not been fetched yet."); return; }
    for (int i = 0; i < rows && fe.top + i < n; i++) {
        const Event *e = &D->event[n - 1 - fe.top - i];
        t_put(1, y + i, S_DIM, fdate(e->date)); t_putw(13, y + i, W - 15, S_NORM, e->text);
        if (fe.top + i == fe.cur) t_restyle(0, y + i, W - 1, S_SEL);
    }
    scrollbar(W - 1, y, rows, &fe, n);
    t_fill(0, y + rows, W, S_DIM, 0x2500);
    const Event *e = &D->event[n - 1 - fe.cur]; Lines l = wrap_text(e->text, W - 2);
    t_put(1, y + rows + 1, S_HEAD, stamp(e->t, true));
    for (int i = 0; i < l.n && i < fh - 1; i++) t_put(1, y + rows + 2 + i, S_NORM, l.v[i]);
    free_lines(&l);
}
static bool key_front(int k) {
    if (k == K_ENTER) { frsub = (frsub + 1) % 3; return true; }
    if (k == 'm' && frsub) {
        if (frsub == 1 && D->narea) map_show(D->area[D->narea - 1 - fa.cur].date);
        if (frsub == 2 && D->nevent) map_show(D->event[D->nevent - 1 - fe.cur].date);
        frsub = 0; return true;
    }
    return frsub == 0 ? map_key(k) : frsub == 1 ? list_key(&fa, k, D->narea) : list_key(&fe, k, D->nevent);
}

/* ---------------------------------------------------------------- 7 confirmed */
static List ol;
static void draw_oryx(void) {
    int n = D->noryx, y = top_y(); if (!n) { t_put(1, y, S_DIM, "Confirmed losses have not been fetched yet."); return; }
    bool wide = W >= 112; int foot = 3, rows = bot_y() - y - 1 - foot; list_fit(&ol, n, rows);
    static const char *h[5] = {"total","destr.","damag.","aband.","capt."};
    t_put(1, y, S_BOLD, "Visually confirmed (Oryx)"); t_put(wide ? 34 : 33, y, S_RED, "Russia"); t_put(wide ? 80 : 69, y, S_BLUE, "Ukraine");
    if (wide) t_putr(W - 20, y, 18, S_DIM, fdate(D->oryx_date));
    y++;
    t_put(1, y, S_DIM, fmt("as of %s", fdate(D->oryx_date)));
    int cw = wide ? 9 : 8, x1 = wide ? 32 : 27;
    for (int i = 0; i < 5; i++) { t_putr(x1 + i * cw, y, cw, S_DIM, h[i]); if (wide) t_putr(78 + i * 8, y, 8, S_DIM, h[i]); }
    if (!wide) { t_putr(67, y, 6, S_DIM, "total"); }
    t_putr(wide ? 118 : 73, y, 6, S_DIM, W >= 125 || !wide ? "ratio" : "");
    for (int i = 0; i < rows && ol.top + i < n; i++) {
        const Oryx *o = &D->oryx[ol.top + i]; int yy = y + 1 + i; uint32_t st = !strcmp(o->name, "All types") ? S_BOLD : S_NORM;
        t_putw(1, yy, x1 - 1, st, o->name);
        for (int k = 0; k < 5; k++) {
            t_putr(x1 + k * cw, yy, cw, st, o->has_ru ? num(k ? o->ru.d[k-1] : o->ru.total) : "–");
            if (wide) t_putr(78 + k * 8, yy, 8, st, o->has_ua ? num(k ? o->ua.d[k-1] : o->ua.total) : "–");
        }
        if (!wide) t_putr(67, yy, 6, st, o->has_ua ? (o->ua.total > 9999 ? fmt("%d", o->ua.total) : num(o->ua.total)) : "–");
        if ((!wide || W >= 125) && o->has_ru && o->has_ua && o->ua.total > 0 && o->ru.total != NA) t_putr(wide ? 118 : 73, yy, 6, S_DIM, dec1((double)o->ru.total / o->ua.total));
    }
    scrollbar(W - 1, y + 1, rows, &ol, n);
    /* Compare with Ukraine's claims in the categories that match each other. */
    static const int C[3] = {C_TANK, C_PLANE, C_HELI}; int x = 1; y = bot_y() - 1;
    t_put(1, y++, S_HEAD, "Confirmed share of the Russian losses claimed by the General Staff of Ukraine:");
    for (int i = 0; i < 3; i++) for (int k = 0; k < n; k++)
        if (!strcmp(D->oryx[k].name, CAT[C[i]]) && D->oryx[k].has_ru && D->nday)
            x = t_put(x, y, S_NORM, fmt("%s %s%%", CAT[C[i]], dec1(pct(D->oryx[k].ru.total, D->day[D->nday-1].tot[C[i]])))) + 3;
}

/* ---------------------------------------------------------------- 8 records */
static int rcat; static bool mstones;
static int cmp_inc(const void *a, const void *b) {
    const Day *x = &D->day[*(const int *)a], *y = &D->day[*(const int *)b];
    return x->inc[rcat] != y->inc[rcat] ? (y->inc[rcat] > x->inc[rcat]) - (y->inc[rcat] < x->inc[rcat]) : y->date - x->date;
}
static int cmp_psum(const void *a, const void *b) {
    const Period *x = a, *y = b; return (y->sum[rcat] > x->sum[rcat]) - (y->sum[rcat] < x->sum[rcat]);
}
static void draw_stones(void) {
    int y = top_y();
    t_put(1, y, S_HEAD, "Next milestones"); t_put(18, y++, S_DIM, "at the average pace of the last 30 days");
    t_putr(26, y, 11, S_DIM, "total"); t_putr(37, y, 11, S_DIM, "next"); t_putr(48, y, 9, S_DIM, "left"); t_putr(57, y, 8, S_DIM, "per day"); t_putr(65, y, 13, S_DIM, "expected");
    if (W >= 110) t_put(82, y, S_DIM, "previous");
    for (int c = 0; c < NC && y < bot_y(); c++) {
        Milestone m; if (!milestone(D, c, &m)) continue;
        y++; t_putw(1, y, 25, c ? S_NORM : S_BOLD, CAT[c]);
        t_putr(26, y, 11, S_NORM, num(m.total)); t_putr(37, y, 11, S_BOLD, num(m.next)); t_putr(48, y, 9, S_NORM, num(m.left));
        t_putr(57, y, 8, S_NORM, dec1(m.rate)); t_putr(65, y, 13, m.eta == NA ? S_DIM : S_YEL, fdate(m.eta));
        if (W >= 110 && m.passed_date != NA) t_put(82, y, S_DIM, fmt("%s on %s", num(m.passed), fdate(m.passed_date)));
    }
    if (y + 2 <= bot_y()) t_putw(1, y + 2, W - 2, S_DIM, "These are projections, not forecasts: the pace changes from week to week.");
}
static void draw_rec(void) {
    if (mstones) { draw_stones(); return; }
    int y = top_y(), n = 0, *ix = xcalloc((size_t)D->nday, sizeof *ix), last = D->nday - 1;
    for (int i = 0; i < D->nday; i++) if (D->day[i].inc[rcat] != NA && D->day[i].inc[rcat] > 0) ix[n++] = i;
    if (n) qsort(ix, (size_t)n, sizeof *ix, cmp_inc);
    int x = t_put(1, y, S_SEL, fmt(" ← %s → ", CAT[rcat]));
    x = t_put(x + 2, y, S_DIM, fmt("total %s", num(D->day[last].tot[rcat])));
    Milestone ms; if (milestone(D, rcat, &ms) && ms.eta != NA) t_put(x, y, S_DIM, fmt(" · %s expected %s", num(ms.next), fdate(ms.eta)));
    y += 2;
    t_put(1, y, S_HEAD, "Highest days");
    for (int i = 0; i < n && y + 1 + i <= bot_y(); i++) {
        t_putr(1, y + 1 + i, 4, S_DIM, fmt("%d.", i + 1)); t_put(6, y + 1 + i, S_NORM, period_name(&(Period){.start = D->day[ix[i]].date}, U_DAY, true));
        t_putr(22, y + 1 + i, 9, i ? S_NORM : S_YEL, num(D->day[ix[i]].inc[rcat]));
    }
    free(ix);
    int cx = 36, yy = y; Period *p; int m = build_periods(D, U_YEAR, &p);
    t_put(cx, yy, S_HEAD, "By year"); t_putr(cx + 12, yy, 13, S_DIM, "sum"); t_putr(cx + 25, yy, 12, S_DIM, "per day"); yy++;
    for (int i = m - 1; i >= 0 && yy <= bot_y(); i--, yy++) {
        t_put(cx, yy, S_NORM, fmt("%s%s", period_name(&p[i], U_YEAR, false), p[i].partial ? " *" : ""));
        t_putr(cx + 12, yy, 13, S_NORM, p[i].known[rcat] ? num(p[i].sum[rcat]) : "–");
        t_putr(cx + 25, yy, 12, S_NORM, p[i].known[rcat] ? dec1((double)p[i].sum[rcat] / p[i].known[rcat]) : "–");
    }
    free(p); yy++;
    static const int N[5] = {7, 30, 90, 365, 100000}; static const char *NN[5] = {"7 days","30 days","90 days","365 days","whole war"};
    if (yy + 1 <= bot_y()) t_put(cx, yy++, S_HEAD, "Most recent");
    for (int i = 0; i < 5 && yy <= bot_y(); i++, yy++) {
        t_put(cx, yy, S_NORM, NN[i]); long s = sum_last(D, rcat, last, N[i]);
        t_putr(cx + 12, yy, 13, S_NORM, num(s)); t_putr(cx + 25, yy, 12, S_NORM, dec1(avg(D, rcat, last, N[i])));
    }
    int cx2 = W >= 112 ? 80 : cx; if (W >= 112) yy = y; else yy++;
    if (yy + 1 <= bot_y()) {
        m = build_periods(D, U_MONTH, &p); if (m) qsort(p, (size_t)m, sizeof *p, cmp_psum);
        t_put(cx2, yy++, S_HEAD, "Highest months");
        for (int i = 0; i < m && i < (W >= 112 ? 12 : 10) && yy <= bot_y() && p[i].known[rcat]; i++, yy++) {
            t_put(cx2, yy, S_NORM, period_name(&p[i], U_MONTH, true)); t_putr(cx2 + 15, yy, 12, S_NORM, num(p[i].sum[rcat]));
        }
        free(p);
    }
}

/* ---------------------------------------------------------------- 9 news */
static List nl; static bool reading; static int rtop;
static void draw_news(void) {
    int n = D->nnews, y = top_y(), rows = bot_y() - y + 1;
    if (!n) { t_put(1, y, S_DIM, "News has not been fetched yet."); return; }
    list_fit(&nl, n, rows);
    if (reading) {
        const News *a = &D->news[nl.cur]; int w = W - 4 > 96 ? 96 : W - 4, k = 0;
        Lines t = wrap_text(a->title, w), b = wrap_text(a->body, w); int all = t.n + b.n + 4;
        clampi(&rtop, 0, all > rows ? all - rows : 0);
#define LINE(st, s) do { int q = y + k++ - rtop; if (q >= y && q <= bot_y()) t_put(2, q, st, s); } while (0)
        for (int i = 0; i < t.n; i++) LINE(S_BOLD, t.v[i]);
        LINE(S_DIM, fmt("%s · %s", a->src, stamp(a->t, true)));
        LINE(S_NORM, "");
        for (int i = 0; i < b.n; i++) LINE(S_NORM, b.v[i]);
        LINE(S_NORM, "");
        LINE(S_BLUE, a->link);
        free_lines(&t); free_lines(&b);
        return;
    }
    for (int i = 0; i < rows && nl.top + i < n; i++) {
        const News *a = &D->news[nl.top + i];
        t_putr(1, y + i, 12, S_DIM, stamp(a->t, false)); t_putw(15, y + i, 11, S_BLUE, a->src); t_putw(27, y + i, W - 29, S_NORM, a->title);
        if (nl.top + i == nl.cur) t_restyle(0, y + i, W - 1, S_SEL);
    }
    scrollbar(W - 1, y, rows, &nl, n);
}
static bool key_news(int k) {
    if (reading) {
        switch (k) {
        case K_ENTER: case K_ESC: case K_BS: reading = false; break;
        case K_UP: rtop--; break; case K_DOWN: rtop++; break;
        case K_PGUP: rtop -= H - 6; break; case K_PGDN: case ' ': rtop += H - 6; break;
        case K_HOME: rtop = 0; break;
        case K_LEFT: if (nl.cur) nl.cur--; rtop = 0; break;
        case K_RIGHT: if (nl.cur < D->nnews - 1) nl.cur++; rtop = 0; break;
        default: return false;
        }
        return true;
    }
    if (k == K_ENTER) { reading = D->nnews > 0; rtop = 0; return true; }
    return list_key(&nl, k, D->nnews);
}

/* ---------------------------------------------------------------- / search */
static char query[64]; static List sl; static bool from_find; static int old_sub;
static void draw_find(void) {
    Hit *h; int n = search(D, query, &h), y = top_y(), rows = bot_y() - y - 1; list_fit(&sl, n, rows);
    int x = t_put(1, y, S_HEAD, "Search "); x = t_put(x, y, S_BOLD, query);
    t_put(x + 2, y, S_DIM, n == 1 ? "1 match in news and front line events" : fmt("%s matches in news and front line events", num(n)));
    if (!n) t_put(1, y + 2, S_NORM, "Nothing found. Place names are in English, for example Pokrovsk.");
    for (int i = 0; i < rows && sl.top + i < n; i++) {
        const Hit *a = &h[sl.top + i]; int yy = y + 2 + i;
        t_putr(1, yy, 11, S_DIM, fdate((int)((a->t + 7200) / 86400)));
        t_putw(14, yy, 11, a->news ? S_BLUE : S_RED, a->news ? D->news[a->i].src : "Front line");
        t_putw(26, yy, W - 28, S_NORM, hit_text(D, a, query));
        if (sl.top + i == sl.cur) t_restyle(0, yy, W - 1, S_SEL);
    }
    scrollbar(W - 1, y + 2, rows, &sl, n);
    free(h);
}
static bool key_find(int k) {
    Hit *h; int n = search(D, query, &h); bool r = true;
    if (k == K_ENTER && n) {
        clampi(&sl.cur, 0, n - 1); from_find = true;
        if (h[sl.cur].news) { view = V_NEWS; nl.cur = h[sl.cur].i; reading = true; rtop = 0; }
        else { view = V_FRONT; old_sub = frsub; frsub = 2; fe.cur = D->nevent - 1 - h[sl.cur].i; }
    } else r = list_key(&sl, k, n);
    free(h);
    return r;
}

/* ---------------------------------------------------------------- ? help */
static int htop;
static const char *HELP =
"KEYS\n"
"1–9 or Tab: change view.  ?: this help.  q: quit.\n"
"Arrows, PgUp/PgDn, Home/End: browse.  Enter: open or switch subview.  Esc: back.\n"
"g: go to a date, for example 2024-08-06 or 6.8.2024 (day first).  r: fetch fresh data now.\n"
"/: search news and front line events. Enter opens a match, Esc returns to the results.\n"
"+ and −: longer or shorter periods (views 3, 4 and 5), zoom on the map.\n"
"Periods: a switches between sum and daily average.  Chart: up/down changes the category, c shows the running total.\n"
"Chart comparisons: m moving average, y the same period a year earlier, x another category (press again for the next one; it has its own scale).\n"
"Front line map: PgUp/PgDn go back and forward by a month, Home/End to the first and newest map. d chooses the changes to highlight: in a month, in a year or none. e zooms in on the eastern front, 0 shows the whole country. In the area and event lists m opens the map of that month.\n"
"Records: Enter shows the next milestones.\n"
"\n"
"HOW TO READ THE FIGURES\n"
"Losses are claims by the General Staff of Ukraine. They are estimates by a party to the war and have not been independently verified. Personnel losses include both killed and wounded, so the figure is not a death toll.\n"
"Each day's report is published in the morning and covers the previous 24 hours.\n"
"A negative day is a correction by the source to earlier figures. A dash means there is no data. An asterisk (*) marks a period still in progress.\n"
"In the overview, \"change\" compares the average of the last 30 days with the 30 days before them. \"Rank\" tells how high the day ranks in the whole war.\n"
"Confirmed losses (Oryx) are counted from photos and videos. They are a minimum: real losses are higher on both sides.\n"
"Air raid figures are based on reports by the Ukrainian Air Force, and the dataset is updated with a delay. A missing day does not prove that there were no attacks.\n"
"Occupied areas come from the DeepState map. The monthly change also includes later refinements to the map. The outline of the country is only approximate. Highlighted changes on the map include refinements too. Older maps are downloaded when first viewed, about 0.5 MB each.\n"
"UN civilian casualty figures include verified cases only, and the real number is higher. They were entered into the program by hand.\n"
"\n"
"SOURCES\n"
"Losses: General Staff of Ukraine, compiled by Petro Ivaniuk (github.com/PetroIvaniuk/2022-Ukraine-Russia-War-Dataset, MIT)\n"
"Newest daily report, if the dataset above lags behind: russianwarship.rip\n"
"Confirmed losses: Oryx, compiled by Lee Drake (github.com/leedrake5/Russia-Ukraine, MIT)\n"
"Air raids: CSIS Futures Lab (csis-ilab.github.io/js-missile-tracker)\n"
"Front line: DeepState (deepstatemap.live), unofficial API\n"
"Civilian casualties: UN Human Rights Office, OHCHR (ukraine.ohchr.org)\n"
"News: Ukrainska Pravda, Kyiv Independent, Ukrinform and Yle News\n";
static void draw_help(void) {
    int w = W - 4 > 100 ? 100 : W - 4, rows = bot_y() - top_y() + 1; Lines l = wrap_text(HELP, w);
    clampi(&htop, 0, l.n > rows ? l.n - rows : 0);
    for (int i = 0; i < rows && htop + i < l.n; i++) {
        const char *s = l.v[htop + i]; bool hd = !strcmp(s, "KEYS") || !strcmp(s, "SOURCES") || !strcmp(s, "HOW TO READ THE FIGURES");
        t_put(2, top_y() + i, hd ? S_HEAD : S_NORM, s);
    }
    free_lines(&l);
}

/* ---------------------------------------------------------------- frame */
static enum { P_NO, P_DATE, P_FIND } prompt; static char pbuf[64];
void v_draw(void) {
    static const char *LN[9] = {"Overview","Days","Periods","Chart","Air raids","Front line","Confirmed","Records","News"};
    static const char *SN[9] = {"Overview","Days","Periods","Chart","Raids","Front","Oryx","Records","News"};
    static const char *HK[NVIEW] = {
        "1–9 view  g go to date  / search  r refresh  ? help  q quit",
        "↑↓ day  ←→ columns  Enter details  g go to date  ? help  q quit",
        "↑↓ period  +/− period length  a sum/average  ←→ columns  Enter days",
        "↑↓ category  ←→ time  +/− period  c total  m average  y year ago  x compare",
        "↑↓ time  +/− period length  Enter day details  ? help", NULL,
        "↑↓ browse  ? help and sources", "←→ category  Enter milestones  ? help", "↑↓ story  Enter read  / search  ? help", "↑↓ scroll  Esc back",
        "↑↓ match  Enter open  / new search  Esc back"};
    map_want[0] = map_want[1] = 0;
    t_clear();
    if (W < 60 || H < 16) { t_put(0, 0, S_BOLD, "The window is too small."); t_put(0, 1, S_NORM, fmt("Now %d×%d, at least 60×16 needed.", W, H)); return; }
    t_fill(0, 0, W, S_BAR, ' ');
    int x = t_put(1, 0, ST(226, 24, BOLD), "DCWAR");
    x = t_put(x + 2, 0, S_BAR, W >= 100 ? "Russia's war of aggression against Ukraine" : "War in Ukraine");
    x = t_put(x, 0, S_BAR, fmt(" · day %s", num(today() - WAR_START + 1)));
    if (*v_status) { int w = W - x - 4; if (w > 0) t_putr(x + 3, 0, w, ST(252, 24, 0), v_status); }
    x = 0;
    for (int i = 0; i < 9; i++) x = t_put(x, 1, i == view ? S_SEL : S_DIM, fmt(" %d %s ", i + 1, W >= 104 ? LN[i] : SN[i])) - (W < 90 ? 1 : 0);

    if (!D->nday && view != V_HELP && view != V_NEWS && view != V_FIND) {
        t_put(2, 3, S_BOLD, "No data yet.");
        t_put(2, 4, S_NORM, *v_status ? "The first download takes about half a minute." : "Press r to download the data.");
    } else switch (view) {
        case V_OVER: draw_over(); break;   case V_DAYS: draw_days(); break;
        case V_PER: draw_per(); break;     case V_CHART: draw_chart(); break;
        case V_RAIDS: draw_raids(); break; case V_ORYX: draw_oryx(); break;
        case V_REC: draw_rec(); break;     case V_NEWS: draw_news(); break;
        case V_HELP: draw_help(); break;   case V_FIND: draw_find(); break;
        case V_FRONT: if (frsub == 0) map_draw(top_y(), bot_y()); else if (frsub == 1) draw_areas(); else draw_events(); break;
    }
    t_fill(0, H - 1, W, S_BAR, ' ');
    if (prompt) { x = t_put(1, H - 1, ST(226, 24, BOLD), prompt == P_FIND ? "Search: " : "Date (YYYY-MM-DD or D.M.YYYY): "); x = t_put(x, H - 1, S_BAR, pbuf); t_cell(x, H - 1, S_BAR, '_'); return; }
    const char *h = view == V_FRONT ? (frsub == 0 ? "PgUp/PgDn month  d changes  arrows move  +/− zoom  e east  0 all  Enter areas"
                  : frsub == 1 ? "↑↓ month  m map of the month  Enter events  ? help"
                  : from_find ? "↑↓ event  m map of the month  Esc search results" : "↑↓ event  m map of the month  / search  Enter map")
                  : view == V_NEWS && reading ? "↑↓ scroll  ←→ previous/next  Esc back"
                  : view == V_REC && mstones ? "Enter or Esc records  ? help"
                  : view == V_DAYS && daydet && W < 124 ? "← previous day  → next day  Esc list  g go to date" : HK[view];
    t_putw(1, H - 1, W - 2, S_BAR, h);
}

int v_key(int k) {
    if (prompt) {
        size_t n = strlen(pbuf);
        if (k == K_ESC) prompt = P_NO;
        else if (k == K_BS) { while (n && (pbuf[n-1] & 0xC0) == 0x80) n--; if (n) pbuf[n-1] = 0; }
        else if (k == K_ENTER && prompt == P_FIND) {
            prompt = P_NO;
            if (pbuf[strspn(pbuf, " ")]) { memcpy(query, pbuf, sizeof query); sl = (List){0, 0}; view = V_FIND; from_find = false; }
        } else if (k == K_ENTER) {
            int d = parse_user_date(pbuf); prompt = P_NO;
            if (d == NA) { if (n) snprintf(v_status, sizeof v_status, "Date not recognised"); }
            else { daysel = d; if (D->nday && d < D->day[0].date) daysel = D->day[0].date; view = V_DAYS; from_find = false; }
        } else if (n < (prompt == P_FIND ? sizeof pbuf - 1 : 15) &&
                   (prompt == P_FIND ? k >= ' ' && k < 256 && k != 127 : (k >= '0' && k <= '9') || k == '.' || k == '-' || k == '/')) {
            pbuf[n] = (char)k; pbuf[n+1] = 0;
        }
        return V_OK;
    }
    bool used = false;
    if (view == V_FRONT && k == '0') return key_front(k), V_OK;
    if (k == 'q' || k == 'Q') return V_QUIT;
    if (k == 'r') return V_REFRESH;
    if (k == 'g' && D->nday) { prompt = P_DATE; pbuf[0] = 0; return V_OK; }
    if (k == '/') { prompt = P_FIND; pbuf[0] = 0; return V_OK; }
    if (k >= '1' && k <= '9') { view = k - '1'; from_find = false; return V_OK; }
    if (k == K_TAB || k == K_BTAB) from_find = false;
    if (from_find && k == K_ESC && (view == V_FRONT || view == V_NEWS)) {
        if (view == V_FRONT) frsub = old_sub;
        view = V_FIND; reading = from_find = false; return V_OK;
    }
    if (view == V_FIND) {
        if (k == K_TAB || k == K_BTAB || k == K_ESC) { view = V_OVER; return V_OK; }
        if (key_find(k)) return V_OK;
    }
    if (k == K_TAB)  { view = view >= V_NEWS ? 0 : view + 1; return V_OK; }
    if (k == K_BTAB) { view = view == 0 || view > V_NEWS ? V_NEWS : view - 1; return V_OK; }
    if (k == '?' || k == 'h') { if (view != V_HELP) { prev_view = view; view = V_HELP; htop = 0; } else view = prev_view; return V_OK; }
    if (view == V_HELP) {
        if (k == K_ESC || k == K_ENTER) view = prev_view;
        else if (k == K_UP) htop--;
        else if (k == K_DOWN) htop++;
        else if (k == K_PGUP) htop -= H - 6;
        else if (k == K_PGDN || k == ' ') htop += H - 6;
        return V_OK;
    }
    if (view == V_NEWS) { key_news(k); if (!reading) from_find = false; return V_OK; }
    if (!D->nday) return V_OK;
    switch (view) {
    case V_DAYS: used = key_days(k); break;   case V_PER: used = key_per(k); break;
    case V_CHART: used = key_chart(k); break; case V_RAIDS: used = key_raids(k); break;
    case V_FRONT: used = key_front(k); break; case V_ORYX: used = list_key(&ol, k, D->noryx); break;
    case V_REC:
        if (k == K_ENTER) { mstones = !mstones; return V_OK; }
        if (mstones && k == K_ESC) { mstones = false; return V_OK; }
        if (k == K_LEFT || k == K_UP) rcat = (rcat + NC - 1) % NC;
        if (k == K_RIGHT || k == K_DOWN) rcat = (rcat + 1) % NC;
        break;
    }
    if (!used && k == K_ESC) view = V_OVER;
    return V_OK;
}
