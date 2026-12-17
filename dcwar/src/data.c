#define _GNU_SOURCE
#include "data.h"
#include "fetch.h"
#include "json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *CAT[NC] = {"Henkilöstö","Panssarivaunut","Panssariajoneuvot","Tykistö","Dronet",
    "Ajoneuvot ja säiliöautot","Raketinheittimet","Ilmatorjunta","Risteilyohjukset","Lentokoneet",
    "Helikopterit","Erikoiskalusto","Maarobotit","Alukset","Sukellusveneet"};
const char *CATS[NC] = {"Henkil.","Panssv.","Panssaj.","Tykistö","Dronet","Ajoneuv.","Raketinh.",
    "Ilmatorj.","Ohjukset","Lentok.","Helikop.","Erikoisk.","Robotit","Alukset","Sukellusv."};
const char *UNIT[NU] = {"päivä","viikko","kuukausi","vuosineljännes","vuosi"};

#define PUSH(arr, n) (((n) & ((n) - 1)) == 0 ? \
    (void)((arr) = xrealloc((arr), sizeof *(arr) * (size_t)((n) ? (n) * 2 : 1))) : (void)0, \
    memset(&(arr)[n], 0, sizeof *(arr)), &(arr)[(n)++])

static int jint(const JNode *o, const char *k) {
    JNode *n = j_get(o, k);
    return n && n->t == J_NUM && fabs(n->n) < 2e9 ? (int)n->n : NA;
}

/* --- tappiot --- */
static int cmp_day(const void *a, const void *b) { return ((const Day *)a)->date - ((const Day *)b)->date; }
static void load_losses(Data *d) {
    static const char *KEY[NC] = {NULL,"tank","APC","field artillery","drone","vehicles and fuel tanks",
        "MRL","anti-aircraft warfare","cruise missiles","aircraft","helicopter","special equipment",
        "ground robotic systems","naval ship","submarines"};
    JDoc e = j_load(cache_path("equipment.json")), p = j_load(cache_path("personnel.json"));
    for (JNode *r = p.root ? p.root->child : NULL; r; r = r->next) {
        int dt = parse_iso(j_str(r, "date")); if (dt == NA) continue;
        Day *x = PUSH(d->day, d->nday); x->date = dt;
        for (int c = 0; c < NC; c++) x->tot[c] = x->inc[c] = NA;
        x->tot[C_PERS] = jint(r, "personnel");
    }
    if (d->nday) qsort(d->day, (size_t)d->nday, sizeof *d->day, cmp_day);
    int base = d->nday;
    for (JNode *r = e.root ? e.root->child : NULL; r; r = r->next) {
        int dt = parse_iso(j_str(r, "date")); if (dt == NA) continue;
        Day *x = base ? bsearch(&(Day){.date = dt}, d->day, (size_t)base, sizeof *d->day, cmp_day) : NULL;
        if (!x) {
            x = PUSH(d->day, d->nday); x->date = dt;
            for (int c = 0; c < NC; c++) x->tot[c] = x->inc[c] = NA;
        }
        for (int c = 1; c < NC; c++) x->tot[c] = jint(r, KEY[c]);
        if (x->tot[C_VEH] == NA) {      /* ennen 1.5.2022 kaksi erillistä luokkaa */
            int a = jint(r, "military auto"), b = jint(r, "fuel tank");
            if (a != NA && b != NA) x->tot[C_VEH] = a + b;
        }
        const char *g = j_str(r, "greatest losses direction");
        if (*g && !x->dir) x->dir = xstrdup(g);
    }
    if (d->nday) qsort(d->day, (size_t)d->nday, sizeof *d->day, cmp_day);
    /* Samat päivät pois, ettei mikään summaudu kahdesti. */
    int n = 0;
    for (int i = 0; i < d->nday; i++) {
        if (n && d->day[n-1].date == d->day[i].date) { free(d->day[i].dir); continue; }
        d->day[n++] = d->day[i];
    }
    d->nday = n;
    /* Uusin raportti voi näkyä toisessa rajapinnassa ennen päätietokantaa.
     * Lisätään se vain, jos se on täsmälleen seuraava päivä. */
    static const char *LK[NC] = {"personnel_units","tanks","armoured_fighting_vehicles","artillery_systems","uav_systems",
        "vehicles_fuel_tanks","mlrs","aa_warfare_systems","cruise_missiles","planes","helicopters","special_military_equip",
        "atgm_srbm_systems","warships_cutters","submarines"};
    JDoc l = j_load(cache_path("latest.json"));
    JNode *ld = j_get(l.root, "data"), *st = j_get(ld, "stats");
    if (n && st && parse_iso(j_str(ld, "date")) == d->day[n-1].date + 1 && jint(st, "personnel_units") >= d->day[n-1].tot[C_PERS]) {
        d->day = xrealloc(d->day, sizeof *d->day * (size_t)(n + 1));
        Day *x = &d->day[n]; memset(x, 0, sizeof *x); x->date = d->day[n-1].date + 1;
        for (int c = 0; c < NC; c++) { x->tot[c] = jint(st, LK[c]); x->inc[c] = NA; }
        d->nday = ++n;
    }
    j_free(&l);
    for (int i = 1; i < n; i++) for (int c = 0; c < NC; c++)
        if (d->day[i].tot[c] != NA && d->day[i-1].tot[c] != NA)
            d->day[i].inc[c] = d->day[i].tot[c] - d->day[i-1].tot[c];
    /* Sukellusveneluokka lisättiin vasta ensimmäisen tapauksen yhteydessä. */
    for (int i = 1; i < n; i++)
        if (d->day[i].tot[C_SUB] != NA && d->day[i-1].tot[C_SUB] == NA) d->day[i].inc[C_SUB] = d->day[i].tot[C_SUB];
    j_free(&e); j_free(&p);
}

/* --- CSV --- */
/* Lukee yhden tietueen paikallaan; palauttaa kenttien määrän tai -1 lopussa. */
static int csv_row(char **pp, char **f, int max) {
    char *p = *pp; int n = 0;
    if (!*p) return -1;
    for (;;) {
        char *o, *s;
        if (*p == '"') {
            s = o = ++p;
            while (*p) { if (*p == '"') { if (p[1] == '"') p++; else break; } *o++ = *p++; }
            if (*p) p++;
            while (*p && *p != ',' && *p != '\n') p++;
        } else { s = p; while (*p && *p != ',' && *p != '\n') p++; o = p; if (o > s && o[-1] == '\r') o--; }
        char sep = *p; if (sep) p++;
        *o = 0;
        if (n < max) f[n++] = s;
        if (sep != ',') break;
    }
    *pp = p;
    return n;
}
static int us_date(const char *s) {
    int m, d, y;
    if (sscanf(s, "%d/%d/%d", &m, &d, &y) == 3 && valid_ymd(y, m, d)) return ymd_to_day(y, m, d);
    return parse_iso(s);
}
static int cnt(const char *s) {
    char *e; double v = strtod(s, &e);
    return e == s || !(v >= 0) || v > 1e6 ? NA : (int)v;
}
static int cmp_raid(const void *a, const void *b) { return ((const Raid *)a)->date - ((const Raid *)b)->date; }
static int cmp_model(const void *a, const void *b) {
    const RaidModel *x = a, *y = b;
    return x->date != y->date ? x->date - y->date : (y->launched > x->launched) - (y->launched < x->launched);
}
static void load_raids(Data *d) {
    char *f[8], *p; int n;
    char *b = read_file(cache_path("raids.csv"), NULL);
    if ((p = b)) while ((n = csv_row(&p, f, 8)) >= 0) {
        int dt, l; if (n < 3 || (dt = us_date(f[0])) == NA || (l = cnt(f[1])) == NA) continue;
        Raid *r = PUSH(d->raid, d->nraid); r->date = dt; r->launched = l;
        r->destroyed = cnt(f[2]); if (r->destroyed == NA) r->destroyed = 0;
    }
    free(b);
    if (d->nraid) {
        qsort(d->raid, (size_t)d->nraid, sizeof *d->raid, cmp_raid);
        int k = 0;
        for (int i = 1; i < d->nraid; i++)
            if (d->raid[i].date == d->raid[k].date) { d->raid[k].launched += d->raid[i].launched; d->raid[k].destroyed += d->raid[i].destroyed; }
            else d->raid[++k] = d->raid[i];
        d->nraid = k + 1;
    }
    b = read_file(cache_path("models.csv"), NULL);
    if ((p = b)) while ((n = csv_row(&p, f, 8)) >= 0) {
        int dt, l; if (n < 4 || (dt = us_date(f[0])) == NA || (l = cnt(f[2])) == NA) continue;
        RaidModel *r = PUSH(d->model, d->nmodel); r->date = dt; r->launched = l;
        r->destroyed = cnt(f[3]); if (r->destroyed == NA) r->destroyed = 0;
        r->model = clean_html(f[1], strlen(f[1]));
        if (!strcmp(r->model, "Unknown UAV")) { free(r->model); r->model = xstrdup("Tuntematon drone"); }
        else if (!strcmp(r->model, "Reconnaissance UAV")) { free(r->model); r->model = xstrdup("Tiedusteludrone"); }
    }
    free(b);
    if (d->nmodel) qsort(d->model, (size_t)d->nmodel, sizeof *d->model, cmp_model);
}

/* --- rintama --- */
static int cmp_event(const void *a, const void *b) {
    const Event *x = a, *y = b; return (x->t > y->t) - (x->t < y->t);
}
static void load_front(Data *d) {
    JDoc h = j_load(cache_path("history.json"));
    for (JNode *e = h.root ? h.root->child : NULL; e; e = e->next) {
        const char *c = j_str(e, "createdAt"); int H = 0, M = 0, dt = parse_iso(c);
        JNode *id = j_get(e, "id");
        if (dt == NA || !id || id->t != J_NUM || !(id->n > 0 && id->n < 1e15)) continue;
        sscanf(c + 10, "T%2d:%2d", &H, &M);
        const char *t = j_str(e, "descriptionEn"); if (!*t) t = j_str(e, "description");
        time_t tt = (time_t)dt * 86400 + H * 3600 + M * 60;
        if (*t) {
            Event *v = PUSH(d->event, d->nevent);
            v->t = tt; v->date = (int)((tt + 7200) / 86400);    /* Kiovan talviaika */
            v->text = clean_html(t, strlen(t));
        }
        long long iid = (long long)id->n;
        JDoc a = j_load(cache_path(fmt("areas_%lld.json", iid)));
        if (!a.root) continue;
        Area *x = PUSH(d->area, d->narea); x->date = dt; x->id = iid;
        for (JNode *r = a.root->child; r; r = r->next) {
            const char *ty = j_str(r, "type"), *pc = j_str(r, "percent");
            JNode *v = j_get(r, "area"); double ar = v && v->t == J_NUM ? v->n : 0;
            if (!strcmp(ty, "occupied_after_24_02_2022")) { x->after = ar; x->pct += strtod(pc, NULL); }
            else if (!strcmp(ty, "occupied_to_24_02_2022")) { x->before = ar; x->pct += strtod(pc, NULL); }
            else if (!strcmp(ty, "liberated")) x->freed = ar;
            else if (!strcmp(ty, "unspecified")) x->unknown = ar;
        }
        j_free(&a);
        if (x->after + x->before <= 0) d->narea--;
    }
    j_free(&h);
    if (d->nevent) qsort(d->event, (size_t)d->nevent, sizeof *d->event, cmp_event);
    /* Samasta kuukaudesta vain viimeinen tilanne. */
    int k = 0;
    for (int i = 0; i < d->narea; i++) {
        if (k && period_start(d->area[k-1].date, U_MONTH) == period_start(d->area[i].date, U_MONTH)) k--;
        d->area[k++] = d->area[i];
    }
    d->narea = k;

    JDoc g = j_load(cache_path("map.json"));
    JNode *fs = j_get(g.root, "features");
    for (JNode *f = fs ? fs->child : NULL; f; f = f->next) {
        JNode *geo = j_get(f, "geometry"), *co = j_get(geo, "coordinates");
        const char *fill = j_str(j_get(f, "properties"), "fill");
        int cls = !strcmp(fill, "#a52714") ? P_OCC : !strcmp(fill, "#880e4f") ? P_OLD :
                  !strcmp(fill, "#bcaaa4") ? P_UNK : !strcmp(fill, "#0f9d58") ? P_FREE : 0;
        if (!cls || !co || strcmp(j_str(geo, "type"), "Polygon")) continue;
        Poly *q = PUSH(d->poly, d->npoly); q->cls = cls;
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
    j_free(&g);
}

/* --- kuvista vahvistetut tappiot (Oryx) --- */
static const char *oryx_fi(const char *s) {
    static const char *T[][2] = {{"All Types","Kaikki yhteensä"},{"Tanks","Panssarivaunut"},
        {"Armoured Fighting Vehicles","Panssaroidut taisteluajoneuvot"},{"Infantry Fighting Vehicles","Rynnäkköpanssarivaunut"},
        {"Armoured Personnel Carriers","Miehistönkuljetusvaunut"},{"Mine-Resistant Ambush Protected","Miinasuojatut ajoneuvot"},
        {"Infantry Mobility Vehicles","Jalkaväen ajoneuvot"},{"Command Posts And Communications Stations","Komento- ja viestiasemat"},
        {"Engineering Vehicles And Equipment","Pioneerikalusto"},{"Unmanned Ground Vehicles","Maarobotit"},
        {"Self-Propelled Anti-Tank Missile Systems","Itseliikkuvat pst-ohjukset"},
        {"Artillery Support Vehicles And Equipment","Tykistön tukikalusto"},{"Towed Artillery","Vedettävä tykistö"},
        {"Artillery and Missile Support Vehicles And Equipment","Tykistön tukikalusto"},{"Rocket and Missile Artillery","Raketti- ja ohjustykistö"},
        {"Self-Propelled Artillery","Itseliikkuva tykistö"},{"Multiple Rocket Launchers","Raketinheittimet"},
        {"Anti-Aircraft Guns","Ilmatorjuntatykit"},{"Self-Propelled Anti-Aircraft Guns","Itseliikkuvat it-tykit"},
        {"Surface-To-Air Missile Systems","Ilmatorjuntaohjukset"},{"Radars","Tutkat"},{"Radars And Communications Equipment","Tutkat ja viestikalusto"},
        {"Jammers And Deception Systems","Häirintälaitteet"},{"Aircraft","Lentokoneet"},{"Helicopters","Helikopterit"},
        {"Unmanned Combat Aerial Vehicles","Taisteludronet"},{"Reconnaissance Unmanned Aerial Vehicles","Tiedusteludronet"},
        {"Naval Ships","Alukset ja sukellusveneet"},{"Naval Ships and Submarines","Alukset ja sukellusveneet"},{"Logistics Trains","Huoltojunat"},
        {"Trucks, Vehicles and Jeeps","Kuorma-autot ja ajoneuvot"},{"Trucks and similar vehicles","Kuorma-autot ja ajoneuvot"},
        {"Trucks, Vehicles, and Jeeps","Kuorma-autot ja ajoneuvot"}};
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcasecmp(T[i][0], s)) return T[i][1];
    return s;
}
static void load_oryx(Data *d) {
    char *b = read_file(cache_path("oryx.csv"), NULL), *p = b, *f[12]; int n;
    d->oryx_date = NA;
    if (b) while ((n = csv_row(&p, f, 12)) >= 0) {
        if (n < 10 || !strncmp(f[2], "Losses of", 9)) continue;
        bool ru = !strcmp(f[1], "Russia"); if (!ru && strcmp(f[1], "Ukraine")) continue;
        char *en = clean_html(f[2], strlen(f[2])); const char *nm = oryx_fi(en); Oryx *o = NULL;
        for (int i = 0; i < d->noryx; i++) if (!strcmp(d->oryx[i].name, nm)) o = &d->oryx[i];
        if (!o) { o = PUSH(d->oryx, d->noryx); o->name = xstrdup(nm); }
        free(en);
        OryxRow *r = ru ? &o->ru : &o->ua; *(ru ? &o->has_ru : &o->has_ua) = true;
        static const int ix[4] = {3, 6, 4, 5};
        for (int i = 0; i < 4; i++) r->d[i] = cnt(f[ix[i]]);
        r->total = cnt(f[7]); d->oryx_date = parse_iso(f[9]);
    }
    free(b);
}

/* --- uutiset --- */
static time_t rss_time(const char *s) {
    static const char *MO = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int D, Y, h, m, sec = 0; char mon[4], z[8] = ""; const char *c = strchr(s, ','); if (c) s = c + 1;
    if (sscanf(s, " %d %3s %d %d:%d:%d %7s", &D, mon, &Y, &h, &m, &sec, z) < 5) return 0;
    const char *q = strstr(MO, mon); if (!q || strlen(mon) != 3) return 0;
    int mo = (int)(q - MO) / 3 + 1; if (!valid_ymd(Y, mo, D)) return 0;
    int off = 0;
    if (z[0] == '+' || z[0] == '-') { int v = atoi(z + 1); off = (v / 100 * 60 + v % 100) * (z[0] == '-' ? -60 : 60); }
    return (time_t)ymd_to_day(Y, mo, D) * 86400 + h * 3600 + m * 60 + sec - off;
}
static char *rss_field(const char *it, size_t n, const char *tag) {
    char open[40], shut[40]; snprintf(open, sizeof open, "<%s", tag); snprintf(shut, sizeof shut, "</%s>", tag);
    const char *s = it, *end = it + n;
    while ((s = memmem(s, (size_t)(end - s), open, strlen(open)))) {
        s += strlen(open); if (*s == '>' || *s == ' ') break;
    }
    if (!s || !(s = memchr(s, '>', (size_t)(end - s)))) return xstrdup("");
    s++;
    const char *e = memmem(s, (size_t)(end - s), shut, strlen(shut)); if (!e) return xstrdup("");
    while (s < e && (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')) s++;
    if (e - s > 12 && !memcmp(s, "<![CDATA[", 9)) {
        s += 9; const char *c = memmem(s, (size_t)(e - s), "]]>", 3); if (c) e = c;
        return clean_html(s, (size_t)(e - s));
    }
    char *one = clean_html(s, (size_t)(e - s)), *two = clean_html(one, strlen(one));
    free(one); return two;
}
static int cmp_news(const void *a, const void *b) {
    const News *x = a, *y = b; return (y->t > x->t) - (y->t < x->t);
}
static void load_feed(Data *d, const char *file, const char *src, const char *need) {
    char *b = read_file(cache_path(file), NULL); if (!b) return;
    char *p = b;
    while ((p = strstr(p, "<item"))) {
        char *e = strstr(p, "</item>"); if (!e) break;
        size_t n = (size_t)(e - p);
        if (!need || memmem(p, n, need, strlen(need))) {
            char *dt = rss_field(p, n, "pubDate"), *full = rss_field(p, n, "content:encoded");
            News x = {.t = rss_time(dt), .src = src, .title = rss_field(p, n, "title"),
                      .body = rss_field(p, n, "description"), .link = rss_field(p, n, "link")};
            free(dt);
            if (strlen(full) > strlen(x.body)) { free(x.body); x.body = full; } else free(full);
            if (*x.title) *PUSH(d->news, d->nnews) = x;
            else { free(x.title); free(x.body); free(x.link); }
        }
        p = e;
    }
    free(b);
}

Data *data_load(void) {
    Data *d = xcalloc(1, sizeof *d);
    load_losses(d); load_raids(d); load_front(d); load_oryx(d);
    load_feed(d, "up.rss", "Ukr. Pravda", NULL);
    load_feed(d, "ki.rss", "Kyiv Indep.", NULL);
    load_feed(d, "ukrinform.rss", "Ukrinform", NULL);
    load_feed(d, "yle.rss", "Yle", "Ukraina");
    if (d->nnews) qsort(d->news, (size_t)d->nnews, sizeof *d->news, cmp_news);
    return d;
}
void data_free(Data *d) {
    if (!d) return;
    for (int i = 0; i < d->nday; i++) free(d->day[i].dir);
    for (int i = 0; i < d->nmodel; i++) free(d->model[i].model);
    for (int i = 0; i < d->nevent; i++) free(d->event[i].text);
    for (int i = 0; i < d->noryx; i++) free(d->oryx[i].name);
    for (int i = 0; i < d->nnews; i++) { free(d->news[i].title); free(d->news[i].body); free(d->news[i].link); }
    for (int i = 0; i < d->npoly; i++) {
        for (int k = 0; k < d->poly[i].nring; k++) free(d->poly[i].ring[k]);
        free(d->poly[i].ring); free(d->poly[i].len);
    }
    free(d->day); free(d->raid); free(d->model); free(d->area); free(d->event);
    free(d->oryx); free(d->news); free(d->poly); free(d);
}

/* --- jaksot ja tunnusluvut --- */
int period_start(int day, Unit u) {
    int y, m, d; day_to_ymd(day, &y, &m, &d);
    switch (u) {
    case U_WEEK:  return day - weekday(day);
    case U_MONTH: return ymd_to_day(y, m, 1);
    case U_QUART: return ymd_to_day(y, (m - 1) / 3 * 3 + 1, 1);
    case U_YEAR:  return ymd_to_day(y, 1, 1);
    default:      return day;
    }
}
static int period_end(int day, Unit u) {
    static const int L[NU] = {1, 7, 32, 93, 367};
    return u == U_DAY ? day : u == U_WEEK ? day - weekday(day) + 6
         : period_start(period_start(day, u) + L[u], u) - 1;
}
int build_periods(const Data *d, Unit u, Period **out) {
    Period *a = NULL; int n = 0, key = NA, r = 0;
    for (int i = 0; i < d->nday; i++) {
        const Day *x = &d->day[i]; int k = period_start(x->date, u);
        if (k != key) {
            Period *q = PUSH(a, n); key = k; q->start = x->date;
            for (int c = 0; c < NC; c++) q->tot[c] = NA;
        }
        Period *p = &a[n-1]; p->end = x->date; p->ndays++;
        for (int c = 0; c < NC; c++) {
            if (x->inc[c] != NA) { p->sum[c] += x->inc[c]; p->known[c]++; }
            else if (i == 0 && x->tot[c] != NA) { p->sum[c] += x->tot[c]; p->known[c]++; }  /* sodan ensimmäinen raportti */
            if (x->tot[c] != NA) p->tot[c] = x->tot[c];
        }
        while (r < d->nraid && d->raid[r].date < x->date) r++;
        if (r < d->nraid && d->raid[r].date == x->date) {
            p->rl += d->raid[r].launched; p->rd += d->raid[r].destroyed; p->rdays++;
        }
    }
    if (n) a[n-1].partial = a[n-1].end < period_end(a[n-1].end, u);
    *out = a;
    return n;
}
const char *period_name(const Period *p, Unit u, bool lng) {
    int y, m, d, w; day_to_ymd(p->start, &y, &m, &d);
    switch (u) {
    case U_WEEK:  iso_week(p->start, &y, &w);
                  return lng ? fmt("viikko %d/%d (%s–%s)", w, y, fdate(p->start), fdate(p->end)) : fmt("vko %d/%d", w, y);
    case U_MONTH: return lng ? fmt("%s %d", MONTHS[m-1], y) : fmt("%d/%d", m, y);
    case U_QUART: return lng ? fmt("%d. neljännes %d", (m-1)/3+1, y) : fmt("Q%d/%d", (m-1)/3+1, y);
    case U_YEAR:  return fmt("%d", y);
    default:      return lng ? fmt("%s %s", WD[weekday(p->start)], fdate(p->start)) : fdate(p->start);
    }
}
int day_index(const Data *d, int date) {
    int lo = 0, hi = d->nday;
    while (lo < hi) { int m = (lo + hi) / 2; if (d->day[m].date <= date) lo = m + 1; else hi = m; }
    return lo - 1;
}
double avg(const Data *d, int c, int idx, int n) {
    long s = 0; int k = 0;
    for (int i = idx; i > idx - n && i >= 0; i--) {
        int v = i ? d->day[i].inc[c] : d->day[0].tot[c];     /* ensimmäinen raportti on kertymä */
        if (v != NA) { s += v; k++; }
    }
    return k ? (double)s / k : NAN;
}
long sum_last(const Data *d, int c, int idx, int n) {
    long s = 0; int k = 0;
    for (int i = idx; i > idx - n && i >= 0; i--) {
        int v = i ? d->day[i].inc[c] : d->day[0].tot[c];     /* ensimmäinen raportti on kertymä */
        if (v != NA) { s += v; k++; }
    }
    return k ? s : NA;
}
int rank_of(const Data *d, int c, int idx) {
    int v = d->day[idx].inc[c], r = 1; if (v == NA) return 0;
    for (int i = 0; i < d->nday; i++) if (d->day[i].inc[c] != NA && d->day[i].inc[c] > v) r++;
    return r;
}
const Raid *raid_at(const Data *d, int date) {
    return d->nraid ? bsearch(&(Raid){.date = date}, d->raid, (size_t)d->nraid, sizeof *d->raid, cmp_raid) : NULL;
}
int first_model(const Data *d, int date) {
    int lo = 0, hi = d->nmodel;
    while (lo < hi) { int m = (lo + hi) / 2; if (d->model[m].date < date) lo = m + 1; else hi = m; }
    return lo;
}
