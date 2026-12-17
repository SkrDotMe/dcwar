#define _GNU_SOURCE
#include "views.h"
#include "term.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Data *D;
char v_status[160];

enum { V_OVER, V_DAYS, V_PER, V_CHART, V_RAIDS, V_FRONT, V_ORYX, V_REC, V_NEWS, V_HELP, NVIEW };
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
static int  daysel = INT_MAX;                           /* valittu päivä */
static bool daydet;
static int  daycol;
static int  top_y(void) { return 2; }
static int  bot_y(void) { return H - 2; }               /* viimeinen sisältörivi */
static double pct(double a, double b) { return b > 0 ? 100 * a / b : NAN; }

static const char *stamp(time_t t, bool full) {
    struct tm tm; if (!t) return "";
    localtime_r(&t, &tm);
    return full ? fmt("%s %d.%d.%d klo %d.%02d", WD[(tm.tm_wday + 6) % 7], tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, tm.tm_hour, tm.tm_min)
                : fmt("%d.%d. %02d.%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
}

/* ---------------------------------------------------------------- 1 yleiskuva */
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
    int x = t_put(1, y, S_BOLD, fmt("Venäjän tappiot %s", fdate(d->date)));
    t_put(x + 1, y, S_DIM, fmt("· sodan %s. päivä · lähde: Ukrainan yleisesikunta", num(d->date - WAR_START + 1)));
    y++;
    int sw = W >= 90 ? (W - 76 < 30 ? W - 76 : 30) : 0;
    t_putr(26, y, 9, S_DIM, "päivä"); t_putr(35, y, 9, S_DIM, "ka 7 pv"); t_putr(44, y, 9, S_DIM, "ka 30 pv");
    t_putr(53, y, 9, S_DIM, "muutos"); t_putr(62, y, 12, S_DIM, "yhteensä");
    if (sw) t_putw(76, y, sw, S_DIM, "viime 30 päivää");
    for (int c = 0; c < NC; c++) {
        y++; if (y > bot_y()) return;
        double a = avg(D, c, i, 30), b = avg(D, c, i - 30, 30);
        t_putw(1, y, 25, c ? S_NORM : S_BOLD, CAT[c]);
        t_putr(26, y, 9, d->inc[c] > 0 ? S_YEL : S_DIM, numsign(d->inc[c]));
        t_putr(35, y, 9, S_NORM, dec1(avg(D, c, i, 7)));
        t_putr(44, y, 9, S_NORM, dec1(a));
        if (b > 0 && a >= 0) {
            double ch = 100 * (a - b) / b;
            t_putr(53, y, 9, ch > 5 ? S_RED : ch < -5 ? S_GREEN : S_DIM, fabs(ch) > 999 ? ">999 %" : fmt("%+.0f %%", ch));
        } else t_putr(53, y, 9, S_DIM, "–");
        t_putr(62, y, 12, c ? S_NORM : S_BOLD, num(d->tot[c]));
        if (sw) spark(76, y, sw, c, i);
    }
    y += H >= 25 ? 2 : 1;
    if (D->narea && y <= bot_y()) {
        const Area *a = &D->area[D->narea - 1], *b = D->narea > 1 ? a - 1 : NULL;
        x = t_put(1, y, S_HEAD, "Rintama   ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("miehitetty %s km² (%s %% Ukrainasta)%s · tilanne %s", num(lround(a->after + a->before)), dec1(a->pct),
            b ? fmt(", %s km² tässä kuussa", numsign(lround(a->after + a->before - b->after - b->before))) : "", fdate(a->date)));
        y++;
    }
    if (D->nraid && y <= bot_y()) {
        const Raid *r = &D->raid[D->nraid - 1]; long l = 0, t = 0; int from = r->date - 29;
        for (int k = D->nraid - 1; k >= 0 && D->raid[k].date >= from; k--) { l += D->raid[k].launched; t += D->raid[k].destroyed; }
        x = t_put(1, y, S_HEAD, "Ilmaiskut ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("30 päivässä %s laukaistu, torjuttu %s %% · data %s asti", num(l), dec1(pct((double)t, (double)l)), fdate(r->date)));
        y++;
    }
    if (y <= bot_y()) {
        x = t_put(1, y, S_HEAD, "Siviilit  ");
        t_putw(x, y, W - x - 1, S_NORM, fmt("YK vahvistanut: %s kuollutta, %s haavoittunutta (%s)", num(UN_KILLED), num(UN_INJURED), UN_DATE));
        y++;
    }
    /* Uutiset oikealle leveässä ikkunassa, muuten alle. */
    int nx = 1, ny = y + 1, nw = W - 2;
    if (W >= 150) { nx = 110; ny = top_y(); nw = W - 111; }
    if (ny + 1 <= bot_y() && D->nnews) {
        t_put(nx, ny++, S_HEAD, "Uusimmat uutiset");
        for (int k = 0; k < D->nnews && ny <= bot_y(); k++, ny++) {
            int q = t_put(nx, ny, S_DIM, stamp(D->news[k].t, false));
            t_putw(q + 1, ny, nx + nw - q - 1, S_NORM, D->news[k].title);
        }
    }
}

/* ---------------------------------------------------------------- 2 päivät */
/* Päivän ilmaiskut ja rintaman tapahtumat tekstinä. */
static void day_notes(int x, int y, int w, int ymax, const Day *d) {
    if (d->dir && y <= ymax) t_putw(x, y++, w, S_NORM, fmt("Suurimmat tappiot suunnalla: %s", d->dir));
    const Raid *r = raid_at(D, d->date);
    if (y > ymax) return;
    if (r) {
        t_putw(x, y++, w, S_HEAD, fmt("Ilmaiskut: %s laukaistu, %s torjuttu (%s %%)", num(r->launched), num(r->destroyed), dec1(pct(r->destroyed, r->launched))));
        for (int i = first_model(D, d->date); i < D->nmodel && D->model[i].date == d->date && y <= ymax; i++)
            t_putw(x + 2, y++, w - 2, S_NORM, fmt("%s: %s / %s", D->model[i].model, num(D->model[i].launched), num(D->model[i].destroyed)));
    } else t_putw(x, y++, w, S_DIM, D->nraid && d->date > D->raid[D->nraid-1].date
            ? fmt("Ilmaiskut: data ulottuu vasta %s asti", fdate(D->raid[D->nraid-1].date)) : "Ilmaiskut: ei merkintää tältä päivältä");
    bool any = false;
    for (int i = 0; i < D->nevent && y <= ymax; i++) {
        if (D->event[i].date != d->date) continue;
        if (!any) { t_putw(x, y++, w, S_HEAD, "Rintama (DeepState)"); any = true; }
        Lines l = wrap_text(D->event[i].text, w - 2);
        for (int k = 0; k < l.n && y <= ymax; k++) t_putw(x + 2, y++, w - 2, S_NORM, l.v[k]);
        free_lines(&l);
    }
}
static void day_detail(int x, int w, int idx) {
    const Day *d = &D->day[idx]; int y = top_y();
    t_putw(x, y++, w, S_BOLD, fmt("%s %s · sodan %s. päivä", WD[weekday(d->date)], fdate(d->date), num(d->date - WAR_START + 1)));
    t_putr(x + 25, y, 9, S_DIM, "päivä"); t_putr(x + 34, y, 11, S_DIM, "yhteensä"); t_putr(x + 45, y, 10, S_DIM, "sija");
    for (int c = 0; c < NC; c++) {
        y++; if (y > bot_y()) return;
        int r = d->inc[c] > 0 ? rank_of(D, c, idx) : 0;
        t_putw(x, y, 25, c ? S_NORM : S_BOLD, CAT[c]);
        t_putr(x + 25, y, 9, d->inc[c] > 0 ? S_YEL : d->inc[c] < 0 && d->inc[c] != NA ? S_RED : S_DIM, numsign(d->inc[c]));
        t_putr(x + 34, y, 11, S_NORM, num(d->tot[c]));
        t_putr(x + 45, y, 10, r && r <= 10 ? S_YEL : S_DIM, r ? fmt("%d.", r) : "");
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
    t_put(1, y, S_DIM, "päivä");
    for (int c = 0; c < nc; c++) t_putr(15 + c * 10, y, 10, S_DIM, CATS[daycol + c]);
    for (int i = 0; i < rows && L.top + i < n; i++) {
        const Day *d = &D->day[n - 1 - L.top - i]; int yy = y + 1 + i, wd = weekday(d->date);
        t_put(1, yy, wd == 6 ? S_DIM : S_NORM, fmt("%s %s", WD[wd], fdate(d->date)));
        for (int c = 0; c < nc; c++) {
            int v = d->inc[daycol + c];
            t_putr(15 + c * 10, yy, 10, v == NA || !v ? S_DIM : v < 0 ? S_RED : S_NORM, v > 0 ? num(v) : numsign(v));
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
    if (det && k == K_LEFT) k = K_DOWN;                 /* vasen = vanhempi päivä */
    else if (det && k == K_RIGHT) k = K_UP;
    List l = { n - 1 - sel, 0 };
    if (!list_key(&l, k, n)) return false;
    daysel = D->day[n - 1 - l.cur].date;
    return true;
}

/* ---------------------------------------------------------------- 3 jaksot */
static Unit punit = U_MONTH; static bool pavg; static List pl; static int pcol;
static void draw_per(void) {
    Period *p; int n = build_periods(D, punit, &p), y = top_y(), x = 1;
    for (int u = U_WEEK; u < NU; u++) x = t_put(x, y, u == (int)punit ? S_SEL : S_DIM, fmt(" %s ", UNIT[u])) + 1;
    t_put(x + 1, y, S_DIM, pavg ? "keskiarvo päivässä" : "summa");
    y++;
    int nc = (W - 19) / 10, rows = bot_y() - y; if (nc > NC + 2) nc = NC + 2;
    clampi(&pcol, 0, NC + 2 - nc);
    t_put(1, y, S_DIM, "jakso");
    for (int c = 0; c < nc; c++) { int k = pcol + c; t_putr(16 + c * 10, y, 10, S_DIM, k < NC ? CATS[k] : k == NC ? "Ilmaisk." : "torj. %"); }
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
        Unit nu = (Unit)(k == '+' ? (punit > U_WEEK ? punit - 1 : punit) : (punit < U_YEAR ? punit + 1 : punit));
        if (nu != punit) {                              /* sama ajankohta pysyy valittuna */
            free(p); punit = nu; n = build_periods(D, punit, &p);
            for (int i = 0; i < n; i++) if (p[i].start <= at) pl.cur = n - 1 - i;
        }
    } else r = list_key(&pl, k, n);
    free(p);
    return r;
}

/* ---------------------------------------------------------------- 4 kaavio */
static Unit cunit = U_WEEK; static int cser, cdate = INT_MAX, cfirst; static bool ccum;
static long nice_max(long v) {
    long b = 1; if (v < 4) return 4;
    for (;; b *= 10) { if (v <= b) return b; if (v <= 2 * b) return 2 * b; if (v <= 4 * b) return 4 * b; if (v <= 6 * b) return 6 * b; if (v <= 8 * b) return 8 * b; }
}
static const char *ser_name(int s) { return s < NC ? CAT[s] : s == NC ? "Ilmaiskut: laukaistut" : "Ilmaiskut: torjutut"; }
static void draw_chart(void) {
    Period *p; int n = build_periods(D, cunit, &p), y0 = top_y(); if (!n) { free(p); return; }
    long *v = xcalloc((size_t)n, sizeof *v), run = 0;
    for (int i = 0; i < n; i++) {
        if (cser < NC) v[i] = ccum ? p[i].tot[cser] : p[i].known[cser] ? p[i].sum[cser] : NA;
        else { int q = cser == NC ? p[i].rl : p[i].rd; run += q; v[i] = p[i].rdays ? (ccum ? run : q) : NA; }
    }
    int sel = 0; for (int i = 0; i < n; i++) if (p[i].start <= cdate) sel = i;
    int x0 = 11, pw = W - x0 - 1, yt = y0 + 3, ph = bot_y() - 1 - yt; if (ph < 3 || pw < 10) { free(v); free(p); return; }
    int bw = pw / n; if (bw < 1) bw = 1; if (bw > 12) bw = 12;
    int gap = bw >= 3 ? 1 : 0, vis = pw / bw; if (vis > n) vis = n;
    if (cdate == INT_MAX) cfirst = n - vis;
    if (sel < cfirst) cfirst = sel;
    if (sel >= cfirst + vis) cfirst = sel - vis + 1;
    clampi(&cfirst, 0, n - vis);

    int x = t_put(1, y0, S_BOLD, ser_name(cser));
    x = t_put(x + 2, y0, S_DIM, ccum ? "kertymä" : "jakson summa") + 2;
    for (int u = U_DAY; u < NU; u++) x = t_put(x, y0, u == (int)cunit ? S_SEL : S_DIM, fmt(" %s ", UNIT[u]));
    x = t_put(1, y0 + 1, S_YEL, fmt("%s%s: ", period_name(&p[sel], cunit, true), p[sel].partial ? " (kesken)" : ""));
    x = t_put(x, y0 + 1, S_BOLD, num(v[sel]));
    if (!ccum && cunit != U_DAY && v[sel] != NA) {
        int k = cser < NC ? p[sel].known[cser] : p[sel].ndays;
        x = t_put(x, y0 + 1, S_DIM, fmt(" · %s päivässä", dec1((double)v[sel] / k)));
    }
    if (!ccum && sel && v[sel] != NA && v[sel-1] != NA && v[sel-1] > 0 && !p[sel].partial)
        t_put(x, y0 + 1, S_DIM, fmt(" · edelliseen %+.0f %%", 100.0 * (double)(v[sel] - v[sel-1]) / (double)v[sel-1]));

    long mx = 0; for (int i = cfirst; i < cfirst + vis; i++) if (v[i] != NA && v[i] > mx) mx = v[i];
    mx = nice_max(mx);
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
        const char *s = period_name(&p[j], cunit, false);
        if (bx >= next && bx + u_len(s) < W) { t_put(bx, yt + ph, S_DIM, s); next = bx + u_len(s) + 3; }
    }
    if (cfirst > 0) t_cell(x0, yt - 1, S_DIM, 0x2190);
    if (cfirst + vis < n) t_cell(W - 2, yt - 1, S_DIM, 0x2192);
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
    case '+': if (cunit > U_DAY) cunit--; break;
    case '-': if (cunit < U_YEAR) cunit++; break;
    case 'k': ccum = !ccum; break;
    case K_ENTER: if (n) { daysel = p[sel].end; view = V_DAYS; daydet = false; } break;
    default: r = false;
    }
    if (mv && n) { sel += mv; clampi(&sel, 0, n - 1); cdate = p[sel].start; }
    free(p);
    return r;
}

/* ---------------------------------------------------------------- 5 ilmaiskut */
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
    if (!n) { t_put(1, y + 2, S_DIM, "Ilmaiskudataa ei ole vielä haettu."); free(p); return; }
    if (W >= 90) t_put(x + 1, y, S_DIM, fmt("CSIS, data %s asti", fdate(D->raid[D->nraid-1].date)));
    y++;
    int rows = bot_y() - y, lw = 40; list_fit(&rl, n, rows);
    t_put(1, y, S_DIM, "jakso"); t_putr(12, y, 10, S_DIM, "laukaistu"); t_putr(22, y, 9, S_DIM, "torjuttu"); t_putr(31, y, 7, S_DIM, "%");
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
    t_putw(x, y, nw, S_DIM, "asetyyppi"); t_putr(x + nw, y, 8, S_DIM, "lauk."); t_putr(x + nw + 8, y, 6, S_DIM, "torj."); t_putr(x + nw + 14, y, 6, S_DIM, "%");
    for (int i = 0; i < na; i++) {
        if (++y > bot_y()) break;
        if (y == bot_y() && i < na - 1) { t_putw(x, y, w, S_DIM, fmt("… ja %d muuta", na - i)); break; }
        t_putw(x, y, nw, S_NORM, a[i].m); t_putr(x + nw, y, 8, S_NORM, num(a[i].l));
        t_putr(x + nw + 8, y, 6, S_NORM, a[i].d > 9999 ? fmt("%d", a[i].d) : num(a[i].d)); t_putr(x + nw + 14, y, 6, S_DIM, dec1(pct(a[i].d, a[i].l)));
    }
    free(a); free(p);
}
static bool key_raids(int k) {
    if (k == '+' || k == '-') {
        Period *p; int n = raid_periods(&p), at = n ? p[n - 1 - (rl.cur < n ? rl.cur : n - 1)].end : 0; free(p);
        if (k == '+' && runit > U_DAY) runit--;
        if (k == '-' && runit < U_YEAR) runit++;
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

/* ---------------------------------------------------------------- 6 rintama */
static int frsub; static List fa, fe;
static double mz = 1, mlon = 31.2, mlat = 48.35;
/* Ukrainan karkea ääriviiva (world.geo.json, vapaa käyttö). */
static const double UA[][2] = {{31.79,52.10},{32.16,52.06},{32.41,52.29},{32.72,52.24},{33.75,52.34},{34.39,51.77},{34.14,51.57},{34.22,51.26},{35.02,51.21},{35.38,50.77},{35.36,50.58},{36.63,50.23},{37.39,50.38},{38.01,49.92},{38.59,49.93},{40.07,49.60},{40.08,49.31},{39.67,48.78},{39.90,48.23},{39.74,47.90},{38.77,47.83},{38.26,47.55},{38.22,47.10},{37.43,47.02},{36.76,46.70},{35.82,46.65},{34.96,46.27},{35.02,45.65},{35.51,45.41},{36.53,45.47},{36.33,45.11},{35.24,44.94},{33.88,44.36},{33.33,44.56},{33.55,45.03},{32.45,45.33},{32.63,45.52},{33.59,45.85},{33.30,46.08},{31.74,46.33},{31.68,46.71},{30.75,46.58},{30.38,46.03},{29.60,45.29},{29.15,45.46},{28.68,45.30},{28.23,45.49},{28.49,45.60},{28.66,45.94},{28.93,46.26},{28.86,46.44},{29.07,46.52},{29.17,46.38},{29.76,46.35},{30.02,46.42},{29.84,46.53},{29.91,46.67},{29.56,46.93},{29.42,47.35},{29.05,47.51},{29.12,47.85},{28.67,48.12},{28.26,48.16},{27.52,48.47},{26.86,48.37},{26.62,48.22},{26.20,48.22},{25.95,47.99},{25.21,47.89},{24.87,47.74},{24.40,47.98},{23.76,47.99},{23.14,48.10},{22.71,47.88},{22.64,48.15},{22.09,48.42},{22.28,48.83},{22.56,49.09},{22.78,49.03},{22.52,49.48},{23.43,50.31},{23.92,50.42},{24.03,50.71},{23.53,51.58},{24.01,51.62},{24.55,51.89},{25.33,51.91},{26.34,51.83},{27.45,51.59},{28.24,51.57},{28.62,51.43},{28.99,51.60},{29.25,51.37},{30.16,51.42},{30.56,51.32},{30.62,51.82},{30.93,52.04},{31.79,52.10}};
static const struct { const char *n; double la, lo; } CITY[] = {
    {"Kiova",50.45,30.52},{"Harkova",49.99,36.23},{"Odesa",46.48,30.73},{"Dnipro",48.47,35.04},{"Lviv",49.84,24.03},
    {"Donetsk",48.00,37.80},{"Zaporižžja",47.84,35.14},{"Herson",46.64,32.62},{"Luhansk",48.57,39.31},{"Mariupol",47.10,37.54},
    {"Sumy",50.91,34.80},{"Sevastopol",44.60,33.52},{"Kramatorsk",48.74,37.58},{"Pokrovsk",48.28,37.18},{"Tšernihiv",51.49,31.29},
    {"Mykolajiv",46.97,32.00},{"Melitopol",46.85,35.37},{"Kupjansk",49.71,37.61},{"Bahmut",48.59,38.00},{"Kostjantynivka",48.53,37.71},
    {"Huljaipole",47.66,36.26},{"Vovtšansk",50.29,36.94},{"Izjum",49.21,37.25},{"Lyman",48.99,37.80},{"Siversk",48.87,38.10},
    {"Toretsk",48.40,37.85},{"Simferopol",44.95,34.10},{"Poltava",49.59,34.55},{"Vinnytsja",49.23,28.47},{"Krementšuk",49.07,33.42},
    {"Dobropillja",48.47,37.08},{"Orihiv",47.57,35.79},{"Enerhodar",47.50,34.66},{"Berdjansk",46.76,36.80},{"Kertš",45.36,36.47}};
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double map_scale(int w, int h) {                 /* kuvapistettä / leveysaste */
    double a = w / 12.4, b = h / 8.5; return (a < b ? a : b) * mz;
}
static void fill_poly(uint8_t *px, int w, int h, double sc, double kx, const double (*const *ring)[2], const int *len, int nr, int cls) {
    static double *xs; static int cap;
    int tot = 0; double lo = 1e9, hi = -1e9;
    for (int r = 0; r < nr; r++) { tot += len[r]; for (int i = 0; i < len[r]; i++) { double la = ring[r][i][1]; if (la < lo) lo = la; if (la > hi) hi = la; } }
    if (cap < tot) { xs = xrealloc(xs, sizeof *xs * (size_t)tot); cap = tot; }
    for (int y = 0; y < h; y++) {
        double la = mlat - (y + 0.5 - h / 2.0) / sc; int n = 0;
        if (la < lo || la > hi) continue;
        for (int r = 0; r < nr; r++) for (int i = 0, j = len[r] - 1; i < len[r]; j = i++) {
            const double *a = ring[r][i], *b = ring[r][j];
            if ((a[1] > la) != (b[1] > la)) xs[n++] = ((a[0] + (la - a[1]) / (b[1] - a[1]) * (b[0] - a[0])) - mlon) * kx * sc + w / 2.0;
        }
        qsort(xs, (size_t)n, sizeof *xs, cmpd);
        for (int i = 0; i + 1 < n; i += 2) {
            double A = xs[i] < 0 ? 0 : xs[i], B = xs[i+1] > w ? w : xs[i+1];
            for (int x = (int)ceil(A - 0.5); x + 0.5 < B; x++) if (x >= 0 && x < w) px[y * w + x] = (uint8_t)cls;
        }
    }
}
static void draw_map(void) {
    int y0 = top_y() + 1, rows = bot_y() - y0 + 1, w = W, h = rows * 2; if (rows < 4) return;
    double sc = map_scale(w, h), kx = cos(48.4 * M_PI / 180);
    static const int COL[6] = {DEF, 160, 88, 179, 65, 238}; static const uint32_t SYM[6] = {' ', 0x2588, 0x2593, 0x2592, '+', 0xB7};
    const char *nc = getenv("NO_COLOR"); bool mono = nc && *nc;
    uint8_t *px = xcalloc((size_t)(w * h), 1);
    const double (*ua)[2] = UA; int ul = sizeof UA / sizeof *UA;
    fill_poly(px, w, h, sc, kx, &ua, &ul, 1, 5);
    static const int ORDER[4] = {P_FREE, P_UNK, P_OLD, P_OCC};
    for (int o = 0; o < 4; o++) for (int i = 0; i < D->npoly; i++)
        if (D->poly[i].cls == ORDER[o]) fill_poly(px, w, h, sc, kx, (const double (*const *)[2])D->poly[i].ring, D->poly[i].len, D->poly[i].nring, ORDER[o]);
    for (int y = 0; y < rows; y++) for (int x = 0; x < w; x++) {
        int a = px[2 * y * w + x], b = px[(2 * y + 1) * w + x];
        if (mono) t_cell(x, y0 + y, S_NORM, SYM[a && a != 5 ? a : b ? b : a]);
        else if (a) t_cell(x, y0 + y, ST(COL[a], COL[b], 0), 0x2580);
        else if (b) t_cell(x, y0 + y, ST(COL[b], DEF, 0), 0x2584);
    }
    bool *used = xcalloc((size_t)(w * rows), sizeof *used);
    for (size_t i = 0; i < sizeof CITY / sizeof *CITY; i++) {
        int x = (int)floor((CITY[i].lo - mlon) * kx * sc + w / 2.0), y = (int)floor(((mlat - CITY[i].la) * sc + h / 2.0) / 2);
        int l = u_len(CITY[i].n) + 1; bool ok = y >= 0 && y < rows && x >= 0 && x + l < w;
        for (int k = -1; ok && k <= l; k++) if (x + k >= 0 && x + k < w && used[y * w + x + k]) ok = false;
        if (!ok) continue;
        const char *s = CITY[i].n;
        for (int k = 0; k < l; k++) {
            int c = px[(2 * y + 1) * w + x + k]; used[y * w + x + k] = true;
            t_cell(x + k, y0 + y, ST(c || mono ? 231 : DEF, mono ? DEF : COL[c], BOLD), k ? u_next(&s) : 0x2022);
        }
    }
    free(used); free(px);
    int x = 1, y = top_y();
    const char *nm[4] = {"miehitetty 2022–", "ennen 2022", "epäselvä", "vapautettu"};
    for (int i = 0; i < 4; i++) { t_cell(x, y, mono ? S_NORM : ST(COL[i+1], DEF, 0), mono ? SYM[i+1] : 0x2588); x = t_put(x + 2, y, S_NORM, nm[i]) + 2; }
    if (D->nevent) t_put(x, y, S_DIM, fmt("%s", fdate(D->event[D->nevent-1].date)));
    if (!D->npoly) t_put(2, y0 + 1, S_YEL, " Rintamakarttaa ei ole vielä haettu. ");
}
static void draw_areas(void) {
    int n = D->narea, y = top_y(), rows = bot_y() - y; list_fit(&fa, n, rows);
    if (!n) { t_put(1, y, S_DIM, "Pinta-alatietoja ei ole vielä haettu."); return; }
    t_put(1, y, S_DIM, "kuukausi"); t_putr(12, y, 13, S_DIM, "miehitetty"); t_putr(25, y, 9, S_DIM, "% maasta"); t_putr(34, y, 11, S_DIM, "muutos km²");
    t_putr(45, y, 10, S_DIM, "km²/pv"); t_putr(55, y, 11, S_DIM, "epäselvä");
    double mx = 1; for (int i = 1; i < n; i++) {
        double c = fabs(D->area[i].after + D->area[i].before - D->area[i-1].after - D->area[i-1].before); if (c > mx && D->area[i].date > ymd_to_day(2023,1,1)) mx = c; }
    for (int r = 0; r < rows && fa.top + r < n; r++) {
        int i = n - 1 - fa.top - r, yy = y + 1 + r, Y, M, Dd; const Area *a = &D->area[i]; day_to_ymd(a->date, &Y, &M, &Dd);
        t_put(1, yy, S_NORM, fmt("%d/%d%s", M, Y, i == n - 1 ? " *" : ""));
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
    if (!n) { t_put(1, y, S_DIM, "Tapahtumia ei ole vielä haettu."); return; }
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
    if (frsub == 1) return list_key(&fa, k, D->narea);
    if (frsub == 2) return list_key(&fe, k, D->nevent);
    double st = 1.2 / mz;
    switch (k) {
    case K_LEFT: mlon -= st * 1.6; break; case K_RIGHT: mlon += st * 1.6; break;
    case K_UP: mlat += st; break;         case K_DOWN: mlat -= st; break;
    case '+': case '=': if (mz < 60) mz *= 1.5; break;
    case '-': if (mz > 1.01) mz /= 1.5; break;
    case '0': case K_HOME: mz = 1; mlon = 31.2; mlat = 48.35; break;
    case 'i': mz = 3; mlon = 37.2; mlat = 48.5; break;
    default: return false;
    }
    if (mlon < 22) mlon = 22;
    if (mlon > 41) mlon = 41;
    if (mlat < 44) mlat = 44;
    if (mlat > 53) mlat = 53;
    return true;
}

/* ---------------------------------------------------------------- 7 vahvistetut */
static List ol;
static void draw_oryx(void) {
    int n = D->noryx, y = top_y(); if (!n) { t_put(1, y, S_DIM, "Vahvistettuja tappioita ei ole vielä haettu."); return; }
    bool wide = W >= 112; int foot = 3, rows = bot_y() - y - 1 - foot; list_fit(&ol, n, rows);
    static const char *h[5] = {"yht.","tuhottu","vaur.","hylätty","kaapattu"};
    t_put(1, y, S_BOLD, "Kuvista vahvistetut (Oryx)"); t_put(wide ? 34 : 33, y, S_RED, "Venäjä"); t_put(wide ? 80 : 69, y, S_BLUE, wide ? "Ukraina" : "Ukr.");
    if (wide) t_putr(W - 20, y, 18, S_DIM, fdate(D->oryx_date));
    y++;
    t_put(1, y, S_DIM, fmt("tilanne %s", fdate(D->oryx_date)));
    int cw = wide ? 9 : 8, x1 = wide ? 32 : 27;
    for (int i = 0; i < 5; i++) { t_putr(x1 + i * cw, y, cw, S_DIM, wide || i < 4 ? h[i] : "kaap."); if (wide) t_putr(78 + i * 8, y, 8, S_DIM, i < 4 ? h[i] : "kaap."); }
    if (!wide) { t_putr(67, y, 6, S_DIM, "yht."); }
    t_putr(wide ? 118 : 73, y, 6, S_DIM, W >= 125 || !wide ? "suhde" : "");
    for (int i = 0; i < rows && ol.top + i < n; i++) {
        const Oryx *o = &D->oryx[ol.top + i]; int yy = y + 1 + i; uint32_t st = !strcmp(o->name, "Kaikki yhteensä") ? S_BOLD : S_NORM;
        t_putw(1, yy, x1 - 1, st, o->name);
        for (int k = 0; k < 5; k++) {
            t_putr(x1 + k * cw, yy, cw, st, o->has_ru ? num(k ? o->ru.d[k-1] : o->ru.total) : "–");
            if (wide) t_putr(78 + k * 8, yy, 8, st, o->has_ua ? num(k ? o->ua.d[k-1] : o->ua.total) : "–");
        }
        if (!wide) t_putr(67, yy, 6, st, o->has_ua ? (o->ua.total > 9999 ? fmt("%d", o->ua.total) : num(o->ua.total)) : "–");
        if ((!wide || W >= 125) && o->has_ru && o->has_ua && o->ua.total > 0 && o->ru.total != NA) t_putr(wide ? 118 : 73, yy, 6, S_DIM, dec1((double)o->ru.total / o->ua.total));
    }
    scrollbar(W - 1, y + 1, rows, &ol, n);
    /* Vertailu Ukrainan ilmoittamiin lukuihin niissä luokissa, jotka vastaavat toisiaan. */
    static const int C[3] = {C_TANK, C_PLANE, C_HELI}; int x = 1; y = bot_y() - 1;
    t_put(1, y++, S_HEAD, "Vahvistettujen osuus Ukrainan yleisesikunnan ilmoittamista Venäjän tappioista:");
    for (int i = 0; i < 3; i++) for (int k = 0; k < n; k++)
        if (!strcmp(D->oryx[k].name, CAT[C[i]]) && D->oryx[k].has_ru && D->nday)
            x = t_put(x, y, S_NORM, fmt("%s %s %%", CAT[C[i]], dec1(pct(D->oryx[k].ru.total, D->day[D->nday-1].tot[C[i]])))) + 3;
}

/* ---------------------------------------------------------------- 8 ennätykset */
static int rcat;
static int cmp_inc(const void *a, const void *b) {
    const Day *x = &D->day[*(const int *)a], *y = &D->day[*(const int *)b];
    return x->inc[rcat] != y->inc[rcat] ? (y->inc[rcat] > x->inc[rcat]) - (y->inc[rcat] < x->inc[rcat]) : y->date - x->date;
}
static int cmp_psum(const void *a, const void *b) {
    const Period *x = a, *y = b; return (y->sum[rcat] > x->sum[rcat]) - (y->sum[rcat] < x->sum[rcat]);
}
static void draw_rec(void) {
    int y = top_y(), n = 0, *ix = xcalloc((size_t)D->nday, sizeof *ix), last = D->nday - 1;
    for (int i = 0; i < D->nday; i++) if (D->day[i].inc[rcat] != NA && D->day[i].inc[rcat] > 0) ix[n++] = i;
    if (n) qsort(ix, (size_t)n, sizeof *ix, cmp_inc);
    int x = t_put(1, y, S_SEL, fmt(" ← %s → ", CAT[rcat]));
    t_put(x + 2, y, S_DIM, fmt("yhteensä %s", num(D->day[last].tot[rcat])));
    y += 2;
    t_put(1, y, S_HEAD, "Suurimmat päivät");
    for (int i = 0; i < n && y + 1 + i <= bot_y(); i++) {
        t_putr(1, y + 1 + i, 4, S_DIM, fmt("%d.", i + 1)); t_put(6, y + 1 + i, S_NORM, period_name(&(Period){.start = D->day[ix[i]].date}, U_DAY, true));
        t_putr(20, y + 1 + i, 10, i ? S_NORM : S_YEL, num(D->day[ix[i]].inc[rcat]));
    }
    free(ix);
    int cx = 36, yy = y; Period *p; int m = build_periods(D, U_YEAR, &p);
    t_put(cx, yy, S_HEAD, "Vuosittain"); t_putr(cx + 12, yy, 13, S_DIM, "summa"); t_putr(cx + 25, yy, 12, S_DIM, "päivässä"); yy++;
    for (int i = m - 1; i >= 0 && yy <= bot_y(); i--, yy++) {
        t_put(cx, yy, S_NORM, fmt("%s%s", period_name(&p[i], U_YEAR, false), p[i].partial ? " *" : ""));
        t_putr(cx + 12, yy, 13, S_NORM, p[i].known[rcat] ? num(p[i].sum[rcat]) : "–");
        t_putr(cx + 25, yy, 12, S_NORM, p[i].known[rcat] ? dec1((double)p[i].sum[rcat] / p[i].known[rcat]) : "–");
    }
    free(p); yy++;
    static const int N[5] = {7, 30, 90, 365, 100000}; static const char *NN[5] = {"7 päivää","30 päivää","90 päivää","365 päivää","koko sota"};
    if (yy + 1 <= bot_y()) t_put(cx, yy++, S_HEAD, "Viimeksi kuluneet");
    for (int i = 0; i < 5 && yy <= bot_y(); i++, yy++) {
        t_put(cx, yy, S_NORM, NN[i]); long s = sum_last(D, rcat, last, N[i]);
        t_putr(cx + 12, yy, 13, S_NORM, num(s)); t_putr(cx + 25, yy, 12, S_NORM, dec1(avg(D, rcat, last, N[i])));
    }
    int cx2 = W >= 112 ? 80 : cx; if (W >= 112) yy = y; else yy++;
    if (yy + 1 <= bot_y()) {
        m = build_periods(D, U_MONTH, &p); if (m) qsort(p, (size_t)m, sizeof *p, cmp_psum);
        t_put(cx2, yy++, S_HEAD, "Suurimmat kuukaudet");
        for (int i = 0; i < m && i < (W >= 112 ? 12 : 10) && yy <= bot_y() && p[i].known[rcat]; i++, yy++) {
            t_put(cx2, yy, S_NORM, period_name(&p[i], U_MONTH, true)); t_putr(cx2 + 15, yy, 12, S_NORM, num(p[i].sum[rcat]));
        }
        free(p);
    }
}

/* ---------------------------------------------------------------- 9 uutiset */
static List nl; static bool reading; static int rtop;
static void draw_news(void) {
    int n = D->nnews, y = top_y(), rows = bot_y() - y + 1;
    if (!n) { t_put(1, y, S_DIM, "Uutisia ei ole vielä haettu."); return; }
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

/* ---------------------------------------------------------------- ? ohje */
static int htop;
static const char *HELP =
"NÄPPÄIMET\n"
"1–9 tai Sarkain: vaihda näkymää.  ?: tämä ohje.  q: lopeta.\n"
"Nuolet, PgUp/PgDn, Home/End: selaa.  Enter: avaa tai vaihda alinäkymää.  Esc: takaisin.\n"
"g: siirry päivään, esimerkiksi 6.8.2024.  r: hae tuoreet tiedot heti.\n"
"+ ja −: tarkempi tai pidempi jakso (näkymät 3, 4 ja 5), kartassa zoomaus.\n"
"Jaksot: a vaihtaa summan ja päiväkeskiarvon välillä.  Kaavio: ylös/alas vaihtaa luokkaa, k näyttää kertymän.\n"
"Rintama: i kohdistaa itärintamaan, 0 näyttää koko maan.\n"
"\n"
"MITEN LUKUJA LUETAAN\n"
"Tappiot ovat Ukrainan yleisesikunnan ilmoittamia. Ne ovat sodan osapuolen arvioita, joita ei ole riippumattomasti vahvistettu. Henkilöstötappiot sisältävät kaatuneet ja haavoittuneet, joten luku ei ole kuolleiden määrä.\n"
"Päivän raportti julkaistaan aamulla ja kattaa edellisen vuorokauden.\n"
"Miinusmerkkinen päivä on lähteen tekemä korjaus aiempiin lukuihin. Viiva tarkoittaa, että tietoa ei ole. Tähti (*) tarkoittaa keskeneräistä jaksoa.\n"
"Yleiskuvan \"muutos\" vertaa viimeisten 30 päivän keskiarvoa sitä edeltäneisiin 30 päivään. \"Sija\" kertoo, kuinka suuri päivä oli koko sodassa.\n"
"Vahvistetut tappiot (Oryx) on laskettu valokuvista ja videoista. Ne ovat vähimmäismäärä: todelliset tappiot ovat suuremmat molemmilla puolilla.\n"
"Ilmaiskujen luvut perustuvat Ukrainan ilmavoimien ilmoituksiin, ja tietokanta päivittyy viiveellä. Päivän puuttuminen ei todista, ettei iskuja ollut.\n"
"Rintaman pinta-alat ovat DeepStaten kartasta. Kuukausimuutos sisältää myös kartan takautuvat tarkennukset. Kartan maan ääriviiva on karkea.\n"
"YK:n siviiliuhriluvut sisältävät vain vahvistetut tapaukset, ja todellinen määrä on suurempi. Ne on kirjattu ohjelmaan käsin.\n"
"\n"
"LÄHTEET\n"
"Tappiot: Ukrainan yleisesikunta, koonnut Petro Ivaniuk (github.com/PetroIvaniuk/2022-Ukraine-Russia-War-Dataset, MIT)\n"
"Uusin päiväraportti, jos edellinen ei ole vielä päivittynyt: russianwarship.rip\n"
"Vahvistetut tappiot: Oryx, koonnut Lee Drake (github.com/leedrake5/Russia-Ukraine, MIT)\n"
"Ilmaiskut: CSIS Futures Lab (csis-ilab.github.io/js-missile-tracker)\n"
"Rintama: DeepState (deepstatemap.live), epävirallinen rajapinta\n"
"Siviiliuhrit: YK:n ihmisoikeusvaltuutetun toimisto OHCHR (ukraine.ohchr.org)\n"
"Uutiset: Ukrainska Pravda, Kyiv Independent, Ukrinform ja Yle\n";
static void draw_help(void) {
    int w = W - 4 > 100 ? 100 : W - 4, rows = bot_y() - top_y() + 1; Lines l = wrap_text(HELP, w);
    clampi(&htop, 0, l.n > rows ? l.n - rows : 0);
    for (int i = 0; i < rows && htop + i < l.n; i++) {
        const char *s = l.v[htop + i]; bool hd = !strcmp(s, "NÄPPÄIMET") || !strcmp(s, "LÄHTEET") || !strcmp(s, "MITEN LUKUJA LUETAAN");
        t_put(2, top_y() + i, hd ? S_HEAD : S_NORM, s);
    }
    free_lines(&l);
}

/* ---------------------------------------------------------------- kehys */
static bool prompt; static char pbuf[16];
void v_draw(void) {
    static const char *LN[9] = {"Yleiskuva","Päivät","Jaksot","Kaavio","Ilmaiskut","Rintama","Vahvistetut","Ennätykset","Uutiset"};
    static const char *SN[9] = {"Yleis","Päivät","Jaksot","Kaavio","Ilma","Rintama","Oryx","Ennät.","Uutiset"};
    static const char *HK[NVIEW] = {
        "1–9 näkymä  g päivä  r päivitä  ? ohje  q lopeta",
        "↑↓ päivä  ←→ sarakkeet  Enter tiedot  g siirry päivään  ? ohje  q lopeta",
        "↑↓ jakso  +/− jakson pituus  a summa/keskiarvo  ←→ sarakkeet  Enter päivät",
        "↑↓ luokka  ←→ ajankohta  +/− jakson pituus  k kertymä  Enter päivät",
        "↑↓ ajankohta  +/− jakson pituus  Enter päivän tiedot  ? ohje", NULL,
        "↑↓ selaa  ? ohje ja lähteet", "←→ luokka  ? ohje", "↑↓ uutinen  Enter lue  ? ohje", "↑↓ selaa  Esc takaisin"};
    t_clear();
    if (W < 60 || H < 16) { t_put(0, 0, S_BOLD, "Ikkuna on liian pieni."); t_put(0, 1, S_NORM, fmt("Nyt %d×%d, tarvitaan 60×16.", W, H)); return; }
    t_fill(0, 0, W, S_BAR, ' ');
    int x = t_put(1, 0, ST(220, 24, BOLD), "DCWAR");
    x = t_put(x + 2, 0, S_BAR, W >= 100 ? "Venäjän hyökkäyssota Ukrainaan" : "Ukrainan sota");
    x = t_put(x, 0, S_BAR, fmt(" · %s. päivä", num(today() - WAR_START + 1)));
    if (*v_status) { int w = W - x - 4; if (w > 0) t_putr(x + 3, 0, w, ST(252, 24, 0), v_status); }
    x = 0;
    for (int i = 0; i < 9; i++) x = t_put(x, 1, i == view ? S_SEL : S_DIM, fmt(" %d %s ", i + 1, W >= 104 ? LN[i] : SN[i])) - (W < 90 ? 1 : 0);

    if (!D->nday && view != V_HELP && view != V_NEWS) {
        t_put(2, 3, S_BOLD, "Dataa ei ole vielä.");
        t_put(2, 4, S_NORM, *v_status ? "Ensimmäinen haku kestää noin puoli minuuttia." : "Paina r, niin tiedot haetaan verkosta.");
    } else switch (view) {
        case V_OVER: draw_over(); break;   case V_DAYS: draw_days(); break;
        case V_PER: draw_per(); break;     case V_CHART: draw_chart(); break;
        case V_RAIDS: draw_raids(); break; case V_ORYX: draw_oryx(); break;
        case V_REC: draw_rec(); break;     case V_NEWS: draw_news(); break;
        case V_HELP: draw_help(); break;
        case V_FRONT: if (frsub == 0) draw_map(); else if (frsub == 1) draw_areas(); else draw_events(); break;
    }
    t_fill(0, H - 1, W, S_BAR, ' ');
    if (prompt) { x = t_put(1, H - 1, ST(220, 24, BOLD), "Päivä (p.k.vvvv): "); x = t_put(x, H - 1, S_BAR, pbuf); t_cell(x, H - 1, S_BAR, '_'); return; }
    const char *h = view == V_FRONT ? (frsub == 0 ? "nuolet siirrä  +/− zoomaa  i itärintama  0 koko maa  Enter pinta-alat"
                  : frsub == 1 ? "↑↓ kuukausi  Enter tapahtumat  ? ohje" : "↑↓ tapahtuma  Enter kartta  ? ohje")
                  : view == V_NEWS && reading ? "↑↓ vieritä  ←→ edellinen/seuraava  Esc takaisin"
                  : view == V_DAYS && daydet && W < 124 ? "← edellinen päivä  → seuraava päivä  Esc luettelo  g siirry päivään" : HK[view];
    t_putw(1, H - 1, W - 2, S_BAR, h);
}

int v_key(int k) {
    if (prompt) {
        size_t n = strlen(pbuf);
        if (k == K_ESC) prompt = false;
        else if (k == K_BS) { if (n) pbuf[n-1] = 0; }
        else if (k == K_ENTER) {
            int d = parse_user_date(pbuf); prompt = false;
            if (d == NA) { if (n) snprintf(v_status, sizeof v_status, "Päivää ei tunnistettu"); }
            else { daysel = d; if (D->nday && d < D->day[0].date) daysel = D->day[0].date; view = V_DAYS; }
        } else if (n < sizeof pbuf - 1 && ((k >= '0' && k <= '9') || k == '.' || k == '-')) { pbuf[n] = (char)k; pbuf[n+1] = 0; }
        return V_OK;
    }
    bool used = false;
    if (view == V_FRONT && k == '0') return key_front(k), V_OK;
    if (k == 'q' || k == 'Q') return V_QUIT;
    if (k == 'r') return V_REFRESH;
    if (k == 'g' && D->nday) { prompt = true; pbuf[0] = 0; return V_OK; }
    if (k >= '1' && k <= '9') { view = k - '1'; return V_OK; }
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
    if (view == V_NEWS) { key_news(k); return V_OK; }
    if (!D->nday) return V_OK;
    switch (view) {
    case V_DAYS: used = key_days(k); break;   case V_PER: used = key_per(k); break;
    case V_CHART: used = key_chart(k); break; case V_RAIDS: used = key_raids(k); break;
    case V_FRONT: used = key_front(k); break; case V_ORYX: used = list_key(&ol, k, D->noryx); break;
    case V_REC:
        if (k == K_LEFT || k == K_UP) rcat = (rcat + NC - 1) % NC;
        else if (k == K_RIGHT || k == K_DOWN) rcat = (rcat + 1) % NC;
        used = true; break;
    }
    if (!used && k == K_ESC) view = V_OVER;
    return V_OK;
}
