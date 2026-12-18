#define _GNU_SOURCE
#include "out.h"
#include "fetch.h"
#include "views.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *UKEY[NU] = {"day","week","month","quarter","year"};
static const char *KEY[NC] = {"personnel","tanks","armoured_vehicles","artillery","drones","vehicles_fuel_tanks","mlrs",
    "air_defence","cruise_missiles","aircraft","helicopters","special_equipment","ground_robots","ships","submarines"};

int out_unit(const char *s) { for (int u = 0; u < NU; u++) if (!strcmp(UKEY[u], s)) return u; return -1; }

/* ---------------------------------------------------------------- text helpers */
static void say(const char *s) {                /* print without control characters */
    uint32_t c; char b[4];
    while ((c = u_next(&s))) fwrite(b, 1, (size_t)u_put(c, b), stdout);
}
static void pad(const char *s, int w, bool right) {
    int n = w - u_len(s);
    if (right) while (n-- > 0) putchar(' ');
    say(s);
    if (!right) while (n-- > 0) putchar(' ');
}
static void para(const char *first, const char *s) {    /* wrapped, following lines indented */
    int in = u_len(first); Lines l = wrap_text(s, 78 - in);
    for (int i = 0; i < l.n; i++) { pad(i ? "" : first, in, false); say(l.v[i]); putchar('\n'); }
    free_lines(&l);
}
static const char *change(double a, double b) { return b > 0 ? fmt("%+.0f%%", 100 * (a - b) / b) : "–"; }
static const char *iso(int day) { int y, m, d; day_to_ymd(day, &y, &m, &d); return fmt("%04d-%02d-%02d", y, m, d); }
static double occupied(const Area *a) { return a->after + a->before; }
static int no_data(void) { fputs("dcwar: no data. Check the network connection and that curl is installed.\n", stderr); return 1; }

/* ---------------------------------------------------------------- JSON writer */
static int jdepth; static bool jfirst = true;
static void jnext(void) { if (!jfirst) putchar(','); jfirst = false; if (jdepth) { putchar('\n'); for (int i = 0; i < jdepth; i++) fputs("  ", stdout); } }
static void jstring(const char *s) {
    uint32_t c; char b[4]; putchar('"');
    while ((c = u_decode(&s))) {
        if (c == '"' || c == '\\') { putchar('\\'); putchar((int)c); }
        else if (c == '\n') fputs("\\n", stdout);
        /* Control and direction characters are escaped so that the output is safe in a terminal. */
        else if (c < 32 || (c >= 0x7F && c < 0xA0) || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF)
            printf("\\u%04x", (unsigned)c);
        else fwrite(b, 1, (size_t)u_put(c, b), stdout);
    }
    putchar('"');
}
static void jkey(const char *k) { jnext(); if (k) { jstring(k); fputs(": ", stdout); } }
static void jopen(const char *k, char c) { jkey(k); putchar(c); jdepth++; jfirst = true; }
static void jclose(char c) {
    jdepth--; if (!jfirst) { putchar('\n'); for (int i = 0; i < jdepth; i++) fputs("  ", stdout); }
    putchar(c); jfirst = false; if (!jdepth) putchar('\n');
}
static void jstr(const char *k, const char *s) { jkey(k); if (s && *s) jstring(s); else fputs("null", stdout); }
static void jint(const char *k, long v) { jkey(k); if (v == NA) fputs("null", stdout); else printf("%ld", v); }
static void jnum(const char *k, double v) { jkey(k); if (isfinite(v)) printf("%.2f", v); else fputs("null", stdout); }
static void jdate(const char *k, int d) { jstr(k, d == NA ? NULL : iso(d)); }
static void j_econ(const char *k, const double *v) {
    static const char *N[NE] = {"brent_usd", "roubles_per_usd", "key_rate_percent"};
    jopen(k, '{'); for (int e = 0; e < NE; e++) jnum(N[e], v[e]); jclose('}');
}
static void jbool(const char *k, bool v) { jkey(k); fputs(v ? "true" : "false", stdout); }
static void jtime(const char *k, time_t t) {
    struct tm tm; char b[32]; if (!t || !gmtime_r(&t, &tm)) { jstr(k, NULL); return; }
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm); jstr(k, b);
}

/* ---------------------------------------------------------------- JSON parts */
static void j_summary(const char *k) {
    int i = D->nday - 1; const Day *d = &D->day[i];
    jopen(k, '{'); jdate("date", d->date); jint("day_of_war", d->date - WAR_START + 1);
    jopen("losses", '{');
    for (int c = 0; c < NC; c++) {
        jopen(KEY[c], '{'); jint("day", d->inc[c]); jnum("average_7_days", avg(D, c, i, 7));
        jnum("average_30_days", avg(D, c, i, 30)); jint("total", d->tot[c]); jclose('}');
    }
    jclose('}');
    if (D->narea) {
        const Area *a = &D->area[D->narea - 1];
        jopen("front", '{'); jdate("date", a->date); jnum("occupied_km2", occupied(a)); jnum("occupied_percent", a->pct); jclose('}');
    }
    jkey("regions_under_air_alert");
    if (alerts_fresh(D)) { const Alert *a[NREGION]; int last, m = alert_list(D, a, &last); printf("%d", m - last); } else fputs("null", stdout);
    double v[NE]; for (int e = 0; e < NE; e++) v[e] = econ_last(D, e, today(), NULL);
    j_econ("economy", v);
    jopen("civilians_un_verified", '{'); jstr("published", UN_DATE); jint("killed", UN_KILLED); jint("injured", UN_INJURED); jclose('}');
    jclose('}');
}
static void j_period(const char *k, const Period *p) {
    jopen(k, '{'); jdate("start", p->start); jdate("end", p->end); jint("days", p->ndays); jbool("in_progress", p->partial);
    jopen("losses", '{'); for (int c = 0; c < NC; c++) jint(KEY[c], p->known[c] ? p->sum[c] : NA); jclose('}');
    jopen("totals", '{'); for (int c = 0; c < NC; c++) jint(KEY[c], p->tot[c]); jclose('}');
    if (p->rdays) { jopen("air_raids", '{'); jint("launched", p->rl); jint("intercepted", p->rd); jint("days_with_data", p->rdays); jclose('}'); }
    else { jstr("air_raids", NULL); }
    j_econ("economy_averages", p->ec);
    jclose('}');
}
static void j_periods(const char *k, Unit u) {
    Period *p; int n = build_periods(D, u, &p); jopen(k, '[');
    for (int i = 0; i < n; i++) j_period(NULL, &p[i]);
    jclose(']'); free(p);
}
static void j_area(const char *k, const Area *a) {
    jopen(k, '{'); jdate("date", a->date); jnum("occupied_km2", occupied(a)); jnum("occupied_percent", a->pct);
    jnum("occupied_since_2022_km2", a->after); jnum("occupied_before_2022_km2", a->before);
    jnum("unclear_km2", a->unknown); jnum("liberated_km2", a->freed); jclose('}');
}
static void j_event(const Event *e) { jopen(NULL, '{'); jtime("time", e->t); jstr("text", e->text); jclose('}'); }
static void j_news(const News *n) {
    jopen(NULL, '{'); jtime("time", n->t); jstr("source", n->src); jstr("title", n->title); jstr("text", n->body); jstr("link", n->link); jclose('}');
}
static void j_raids(const char *k) {
    jopen(k, '[');
    for (int i = 0; i < D->nraid; i++) {
        const Raid *r = &D->raid[i]; jopen(NULL, '{'); jdate("date", r->date); jint("launched", r->launched); jint("intercepted", r->destroyed);
        jopen("weapons", '[');
        for (int m = first_model(D, r->date); m < D->nmodel && D->model[m].date == r->date; m++) {
            jopen(NULL, '{'); jstr("type", D->model[m].model); jint("launched", D->model[m].launched); jint("intercepted", D->model[m].destroyed); jclose('}');
        }
        jclose(']'); jclose('}');
    }
    jclose(']');
}
static void j_side(const char *k, const OryxRow *r, bool has) {
    if (!has) { jstr(k, NULL); return; }
    jopen(k, '{'); jint("total", r->total); jint("destroyed", r->d[0]); jint("damaged", r->d[1]); jint("abandoned", r->d[2]); jint("captured", r->d[3]); jclose('}');
}
static void j_oryx(const char *k) {
    jopen(k, '{'); jdate("date", D->noryx ? D->oryx_date : NA); jopen("types", '[');
    for (int i = 0; i < D->noryx; i++) {
        const Oryx *o = &D->oryx[i]; jopen(NULL, '{'); jstr("name", o->name); j_side("russia", &o->ru, o->has_ru); j_side("ukraine", &o->ua, o->has_ua); jclose('}');
    }
    jclose(']'); jclose('}');
}
static void j_stone(const char *k, const Milestone *m) {
    jopen(k, '{'); jstr("category", KEY[m->cat]); jint("total", m->total); jint("next", m->next); jint("left", m->left);
    jnum("per_day", m->rate); jdate("expected", m->eta); jint("previous", m->passed); jdate("previous_reached", m->passed_date); jclose('}');
}
static void j_stones(const char *k) {
    jopen(k, '['); for (int c = 0; c < NC; c++) { Milestone m; if (milestone(D, c, &m)) j_stone(NULL, &m); } jclose(']');
}

static void j_alerts(const char *k) {
    jopen(k, '{'); jtime("time", D->alert_t); jbool("current", alerts_fresh(D)); jopen("regions", '[');
    for (int i = 0; i < D->nalert; i++) { const Alert *a = &D->alert[i]; jopen(NULL, '{'); jstr("name", a->name); jbool("alert", a->on); jtime("changed", a->since); jclose('}'); }
    jclose(']'); jclose('}');
}
static void j_weather(const char *k) {
    jopen(k, '[');
    for (int i = 0; i < D->nwx; i++) {
        const Weather *w = &D->wx[i]; jopen(NULL, '{'); jstr("place", w->place); jtime("time", w->t); jstr("conditions", w->sky);
        jnum("temperature_c", w->temp); jnum("wind_m_s", w->wind); jnum("precipitation_mm", w->rain);
        jopen("tomorrow", '{'); jstr("conditions", w->sky2); jnum("min_c", w->tmin); jnum("max_c", w->tmax); jnum("wind_m_s", w->wind2); jnum("precipitation_mm", w->rain2); jclose('}');
        jclose('}');
    }
    jclose(']');
}
static void j_economy(const char *k) {          /* one entry for each day that has a figure */
    jopen(k, '[');
    for (int i = 0; i < D->necon; i++) {
        double v[NE]; bool any = false; for (int e = 0; e < NE; e++) { v[e] = D->econ[e][i]; any |= isfinite(v[e]) != 0; }
        if (any) { jopen(NULL, '{'); jdate("date", ECON_START + i); j_econ("figures", v); jclose('}'); }
    }
    jclose(']');
}

const char *const TOPICS = "summary, day, week, month, quarter, year, raids, front, events, oryx, milestones, news, alerts, weather, economy, all";
bool out_topic(const char *t) {
    static const char *ONE[] = {"summary", "raids", "front", "events", "oryx", "milestones", "news", "alerts", "weather", "economy", "all"};
    for (size_t i = 0; i < sizeof ONE / sizeof *ONE; i++) if (!strcmp(t, ONE[i])) return true;
    return out_unit(t) >= 0;
}
int out_json(const char *t) {
    int u = out_unit(t); bool all = !strcmp(t, "all");
    if (!strcmp(t, "alerts")) { if (!D->nalert) return no_data(); j_alerts(NULL); return 0; }
    if (!strcmp(t, "weather")) { if (!D->nwx) return no_data(); j_weather(NULL); return 0; }
    if (!strcmp(t, "economy")) { j_economy(NULL); return 0; }
    if (!D->nday && strcmp(t, "news")) return no_data();
    if (!strcmp(t, "summary")) { j_summary(NULL); return 0; }
    if (!strcmp(t, "oryx")) { j_oryx(NULL); return 0; }
#define PART(name) (all || !strcmp(t, name))
    if (all) jopen(NULL, '{');
    if (all) j_summary("summary");
    if (all || u >= 0) j_periods(all ? "losses" : NULL, all ? U_DAY : (Unit)u);
    if (PART("raids")) j_raids(all ? "raids" : NULL);
    if (PART("front")) { jopen(all ? "front" : NULL, '['); for (int i = 0; i < D->narea; i++) j_area(NULL, &D->area[i]); jclose(']'); }
    if (PART("events")) { jopen(all ? "events" : NULL, '['); for (int i = 0; i < D->nevent; i++) j_event(&D->event[i]); jclose(']'); }
    if (all) j_oryx("oryx");
    if (PART("milestones")) j_stones(all ? "milestones" : NULL);
    if (PART("news")) { jopen(all ? "news" : NULL, '['); for (int i = 0; i < D->nnews; i++) j_news(&D->news[i]); jclose(']'); }
    if (all) { j_alerts("alerts"); j_weather("weather"); j_economy("economy"); jclose('}'); }
    return 0;
}

/* ---------------------------------------------------------------- summary, CSV, status line */
int out_summary(void) {
    if (!D->nday) return no_data();
    int i = D->nday - 1; const Day *d = &D->day[i];
    printf("Russian losses %s (day %s of the war), as claimed by the General Staff of Ukraine\n\n", fdate(d->date), num(d->date - WAR_START + 1));
    pad("", 26, false); pad("day", 9, true); pad("30d avg", 10, true); pad("total", 12, true); putchar('\n');
    for (int c = 0; c < NC; c++) {
        pad(CAT[c], 26, false); pad(numsign(d->inc[c]), 9, true); pad(dec1(avg(D, c, i, 30)), 10, true); pad(num(d->tot[c]), 12, true); putchar('\n');
    }
    putchar('\n');
    if (D->narea) {
        const Area *a = &D->area[D->narea - 1];
        printf("Occupied area: %s km² (%s%%), DeepState %s\n", num(lround(occupied(a))), dec1(a->pct), fdate(a->date));
    }
    printf("Civilian casualties (UN, %s): %s killed, %s injured\n", fdate(parse_iso(UN_DATE)), num(UN_KILLED), num(UN_INJURED));
    if (alerts_fresh(D)) printf("Air alerts: %s\n", alert_text(D));
    double v[NE]; for (int e = 0; e < NE; e++) v[e] = econ_last(D, e, today(), NULL);
    if (isfinite(v[E_BRENT]) && isfinite(v[E_RUB]) && isfinite(v[E_RATE]))
        printf("Russian economy: Brent crude $%.2f, %.2f roubles per dollar, key rate %.2f%%\n", v[E_BRENT], v[E_RUB], v[E_RATE]);
    for (int k = 0; k < D->nwx; k++) printf("%s%s %.0f °C, %s%s", k ? "; " : "Weather: ", D->wx[k].place, D->wx[k].temp, D->wx[k].sky, k == D->nwx - 1 ? "\n" : "");
    if (D->nnews) puts("\nLatest news:");
    for (int k = 0; k < D->nnews && k < 5; k++) { fputs("  - ", stdout); say(D->news[k].title); printf(" (%s)\n", D->news[k].src); }
    return 0;
}
int out_csv(Unit u) {
    Period *p; int n = build_periods(D, u, &p); if (!n) { free(p); return no_data(); }
    printf("start,end");
    for (int c = 0; c < NC; c++) printf(",%s", KEY[c]);
    puts(",raids_launched,raids_intercepted,brent_usd,roubles_per_usd,key_rate_percent");
    for (int i = 0; i < n; i++) {
        printf("%s,%s", iso(p[i].start), iso(p[i].end));
        for (int c = 0; c < NC; c++) { putchar(','); if (p[i].known[c]) printf("%d", p[i].sum[c]); }
        if (p[i].rdays) printf(",%d,%d", p[i].rl, p[i].rd); else fputs(",,", stdout);
        for (int e = 0; e < NE; e++) { putchar(','); if (isfinite(p[i].ec[e])) printf("%.2f", p[i].ec[e]); }
        putchar('\n');
    }
    free(p);
    return 0;
}
int out_line(void) {
    if (!D->nday) return no_data();
    const Day *d = &D->day[D->nday - 1];
    static const struct { int c; const char *n; } L[] = {{C_PERS,"personnel"},{C_TANK,"tanks"},{C_APC,"armoured"},{C_ART,"artillery"},{C_DRONE,"drones"}};
    printf("%.*s:", (int)strlen(fdate(d->date)) - 5, fdate(d->date));
    for (size_t i = 0; i < sizeof L / sizeof *L; i++) printf("%s %s %s", i ? " ·" : "", numsign(d->inc[L[i].c]), L[i].n);
    const Alert *a[NREGION]; int last, n = alert_list(D, a, &last) - last;
    if (n && alerts_fresh(D)) printf(" · air alert in %d region%s", n, n > 1 ? "s" : "");
    putchar('\n');
    return 0;
}
int out_milestones(bool json) {
    if (!D->nday) return no_data();
    if (json) { j_stones(NULL); return 0; }
    puts("Next milestones at the average pace of the last 30 days\n");
    pad("", 26, false); pad("total", 11, true); pad("next", 11, true); pad("left", 10, true); pad("expected", 14, true); putchar('\n');
    for (int c = 0; c < NC; c++) {
        Milestone m; if (!milestone(D, c, &m)) continue;
        pad(CAT[c], 26, false); pad(num(m.total), 11, true); pad(num(m.next), 11, true); pad(num(m.left), 10, true); pad(fdate(m.eta), 14, true); putchar('\n');
    }
    return 0;
}
int out_search(const char *q, bool json) {
    Hit *h; int n = search(D, q, &h);
    if (json) {
        jopen(NULL, '{'); jstr("query", q); jopen("news", '['); for (int i = 0; i < n; i++) if (h[i].news) j_news(&D->news[h[i].i]); jclose(']');
        jopen("events", '['); for (int i = 0; i < n; i++) if (!h[i].news) j_event(&D->event[h[i].i]); jclose(']'); jclose('}');
    } else for (int i = 0; i < n; i++) {
        pad(fdate((int)((h[i].t + 7200) / 86400)), 13, false); pad(h[i].news ? D->news[h[i].i].src : "Front line", 13, false);
        say(hit_text(D, &h[i], q)); putchar('\n');
    }
    free(h);
    if (!n && !json) fputs("dcwar: nothing found\n", stderr);
    return n ? 0 : 1;                           /* like grep */
}

/* ---------------------------------------------------------------- report */
static bool area_on(int before, bool net, Area *a) {    /* the last map before the date */
    int i = snap_before(D, before); if (i < 0) return false;
    if (net) fetch_areas(D->snap[i].id);
    return area_read(D->snap[i].id, D->snap[i].date, a);
}
int out_report(Unit u, bool net, bool json) {
    Period *p; int n = build_periods(D, u, &p), i = n - 1; if (!n) { free(p); return no_data(); }
    if (i && p[i].partial) i--;                 /* the last complete period */
    const Period *a = &p[i], *b = i ? a - 1 : NULL; bool full = b && i > 1;     /* the first period is cut short */
    Area x, y; bool hy = area_on(a->end + 1, net, &y), hx = hy && area_on(a->start, net, &x);
    int top = -1, e0 = 0, e1, nev;
    for (int k = 0; k < D->nday; k++) if (D->day[k].date >= a->start && D->day[k].date <= a->end && D->day[k].inc[C_PERS] != NA
        && (top < 0 || D->day[k].inc[C_PERS] > D->day[top].inc[C_PERS])) top = k;
    while (e0 < D->nevent && D->event[e0].date < a->start) e0++;
    for (e1 = e0; e1 < D->nevent && D->event[e1].date <= a->end;) e1++;
    nev = e1 - e0;

    if (json) {
        jopen(NULL, '{'); jstr("unit", UKEY[u]); jstr("title", period_name(a, u, true));
        j_period("period", a); if (b) j_period("previous", b); else jstr("previous", NULL);
        if (top >= 0) { jopen("highest_day", '{'); jdate("date", D->day[top].date); jint("personnel", D->day[top].inc[C_PERS]); jclose('}'); }
        if (hx) { jopen("front", '{'); j_area("start", &x); j_area("end", &y); jnum("change_km2", occupied(&y) - occupied(&x)); jclose('}'); } else jstr("front", NULL);
        jopen("milestones_reached", '[');
        for (int c = 0; c < NC; c++) { Milestone m; if (milestone(D, c, &m) && m.passed_date != NA && m.passed_date >= a->start && m.passed_date <= a->end) j_stone(NULL, &m); }
        jclose(']');
        j_stones("milestones"); jopen("events", '['); for (int k = e0; k < e1; k++) j_event(&D->event[k]); jclose(']');
        jclose('}'); free(p); return 0;
    }
    const char *t = period_name(a, u, true);
    printf("War in Ukraine: %s%s\n\nRussian losses, as claimed by the General Staff of Ukraine\n\n", t, a->partial ? " (in progress)" : "");
    pad("", 26, false); pad(UKEY[u], 10, true); pad("previous", 10, true); pad("change", 9, true); pad("per day", 10, true); pad("total", 12, true); putchar('\n');
    for (int c = 0; c < NC; c++) {
        bool k = a->known[c], o = b && b->known[c];
        pad(CAT[c], 26, false); pad(k ? num(a->sum[c]) : "–", 10, true); pad(o ? num(b->sum[c]) : "–", 10, true);
        pad(k && o && full ? change(a->sum[c], b->sum[c]) : "–", 9, true);
        pad(k ? dec1((double)a->sum[c] / a->known[c]) : "–", 10, true); pad(num(a->tot[c]), 12, true); putchar('\n');
    }
    putchar('\n');
    if (top >= 0 && u != U_DAY) printf("Highest personnel losses: %s, %s\n", num(D->day[top].inc[C_PERS]), period_name(&(Period){.start = D->day[top].date}, U_DAY, true));
    if (hx) {
        double d = occupied(&y) - occupied(&x);
        printf("Occupied area: %s km² (%s%%), change %s km² from %s to %s\n", num(lround(occupied(&y))), dec1(y.pct), numsign(lround(d)), fdate(x.date), fdate(y.date));
    }
    if (a->rdays) printf("Air raids: %s launched, %s intercepted (%s%%)%s\n", num(a->rl), num(a->rd), dec1(a->rl ? 100.0 * a->rd / a->rl : NAN),
        a->rdays < a->ndays && D->raid[D->nraid-1].date < a->end ? fmt(", data only until %s", fdate(D->raid[D->nraid-1].date)) : "");
    else if (D->nraid && D->raid[D->nraid-1].date < a->start) printf("Air raids: no data yet, the dataset ends on %s\n", fdate(D->raid[D->nraid-1].date));
    bool any = false;
    for (int c = 0; c < NC; c++) {
        Milestone m; if (!milestone(D, c, &m) || m.passed_date == NA || m.passed_date < a->start || m.passed_date > a->end) continue;
        if (!any) puts("\nMilestones reached");
        any = true; printf("  %s: %s on %s\n", CAT[c], num(m.passed), fdate(m.passed_date));
    }
    any = false;
    for (int c = 0; c < NC; c++) {
        Milestone m; if (!milestone(D, c, &m) || m.eta == NA || m.eta > today() + 31) continue;
        if (!any) puts("\nMilestones expected within a month");
        any = true; printf("  %s: %s around %s\n", CAT[c], num(m.next), fdate(m.eta));
    }
    if (nev) {
        enum { MAXEV = 20 };
        printf("\nFront line events (DeepState)%s\n", nev > MAXEV ? fmt(", latest %d of %d", MAXEV, nev) : "");
        for (int k = nev > MAXEV ? e1 - MAXEV : e0; k < e1; k++) {
            const char *f = fdate(D->event[k].date); para(fmt("  %6.*s  ", (int)strlen(f) - 5, f), D->event[k].text);
        }
    }
    free(p);
    return 0;
}
