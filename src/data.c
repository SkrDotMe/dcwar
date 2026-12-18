#define _GNU_SOURCE
#include "data.h"
#include "fetch.h"
#include "json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *CAT[NC] = {"Personnel","Tanks","Armoured vehicles","Artillery","Drones",
    "Vehicles and fuel tanks","Rocket launchers (MLRS)","Air defence","Cruise missiles","Aircraft",
    "Helicopters","Special equipment","Ground robots","Ships","Submarines"};
const char *CATS[NC] = {"Personnel","Tanks","Armoured","Artillery","Drones","Vehicles","MLRS",
    "Air def.","Missiles","Aircraft","Helicop.","Special","Robots","Ships","Subs"};
const char *UNIT[NU] = {"day","week","month","quarter","year"};

const char *ECON[NE] = {"Brent crude, $/barrel","Roubles per US dollar","Russian key rate, %"};
const char *ECONS[NE] = {"Brent $","RUB/USD","Key rate"};

static int jint(const JNode *o, const char *k) {
    JNode *n = j_get(o, k);
    return n && n->t == J_NUM && fabs(n->n) < 2e9 ? (int)n->n : NA;
}

/* --- losses --- */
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
        if (x->tot[C_VEH] == NA) {      /* two separate categories before 1 May 2022 */
            int a = jint(r, "military auto"), b = jint(r, "fuel tank");
            if (a != NA && b != NA) x->tot[C_VEH] = a + b;
        }
        const char *g = j_str(r, "greatest losses direction");
        if (*g && !x->dir) x->dir = xstrdup(g);
    }
    if (d->nday) qsort(d->day, (size_t)d->nday, sizeof *d->day, cmp_day);
    /* Drop duplicate days so that nothing is counted twice. */
    int n = 0;
    for (int i = 0; i < d->nday; i++) {
        if (n && d->day[n-1].date == d->day[i].date) { free(d->day[i].dir); continue; }
        d->day[n++] = d->day[i];
    }
    d->nday = n;
    /* The newest report can appear in another API before the main dataset.
     * Add it only if it is exactly the next day. */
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
    /* The submarine category was added only with the first case. */
    for (int i = 1; i < n; i++)
        if (d->day[i].tot[C_SUB] != NA && d->day[i-1].tot[C_SUB] == NA) d->day[i].inc[C_SUB] = d->day[i].tot[C_SUB];
    j_free(&e); j_free(&p);
}

/* --- CSV --- */
/* Reads one record in place; returns the number of fields, or -1 at the end. */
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
    }
    free(b);
    if (d->nmodel) qsort(d->model, (size_t)d->nmodel, sizeof *d->model, cmp_model);
}

/* --- Russian economy --- */
static void load_econ(Data *d) {
    static const char *FILE[NE] = {"brent.csv", "rouble.csv", "keyrate.csv"};
    d->necon = today() - ECON_START + 2; if (d->necon < 1 || d->necon > 36500) d->necon = 0;
    for (int k = 0; k < NE; k++) {
        double *v = d->econ[k] = xcalloc((size_t)d->necon + 1, sizeof *v);
        for (int i = 0; i < d->necon; i++) v[i] = NAN;
        /* The date and the value are the last two columns in every file. */
        char *b = read_file(cache_path(FILE[k]), NULL), *p = b, *f[16], *e; int n;
        if (b) while ((n = csv_row(&p, f, 16)) >= 0) {
            int i = n < 2 ? NA : parse_iso(f[n-2]); if (i == NA) continue;
            double x = strtod(f[n-1], &e); i -= ECON_START;
            if (e != f[n-1] && x > 0 && x < 100000 && i >= 0 && i < d->necon) v[i] = x;
        }
        free(b);
    }
}
double econ_last(const Data *d, int k, int date, int *when) {
    int i = date - ECON_START; if (i >= d->necon) i = d->necon - 1;
    while (i >= 0 && isnan(d->econ[k][i])) i--;
    if (when) *when = i < 0 ? NA : ECON_START + i;
    return i < 0 ? NAN : d->econ[k][i];
}

/* --- air alerts --- */
/* "2026-12-18 13:11:09" in Kyiv. Summer time: last Sunday of March to last Sunday of October, 01:00 UTC. */
static time_t kyiv_time(const char *s) {
    int Y, M, Dd, h, m, sec;
    if (sscanf(s, "%d-%d-%d %d:%d:%d", &Y, &M, &Dd, &h, &m, &sec) != 6 || !valid_ymd(Y, M, Dd) || h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 60) return 0;
    time_t t = (time_t)ymd_to_day(Y, M, Dd) * 86400 + h * 3600 + m * 60 + sec - 7200;
    int a = ymd_to_day(Y, 3, 31), b = ymd_to_day(Y, 10, 31); a -= (weekday(a) + 1) % 7; b -= (weekday(b) + 1) % 7;
    return t >= (time_t)a * 86400 + 3600 && t - 3600 < (time_t)b * 86400 + 3600 ? t - 3600 : t;
}
static void load_alerts(Data *d) {
    /* The name in the source, the name shown, and the city that stands for the region on the map. */
    static const char *R[NREGION][3] = {
        {"Вінницька область","Vinnytsia","Vinnytsia"},{"Волинська область","Volyn","Lutsk"},{"Дніпропетровська область","Dnipropetrovsk","Dnipro"},
        {"Донецька область","Donetsk","Donetsk"},{"Житомирська область","Zhytomyr","Zhytomyr"},{"Закарпатська область","Zakarpattia","Uzhhorod"},
        {"Запорізька область","Zaporizhzhia","Zaporizhzhia"},{"Івано-Франківська область","Ivano-Frankivsk","Ivano-Frankivsk"},
        {"Київська область","Kyiv region","Bila Tserkva"},{"Кіровоградська область","Kirovohrad","Kropyvnytskyi"},{"Луганська область","Luhansk","Luhansk"},
        {"Львівська область","Lviv","Lviv"},{"Миколаївська область","Mykolaiv","Mykolaiv"},{"Одеська область","Odesa","Odesa"},
        {"Полтавська область","Poltava","Poltava"},{"Рівненська область","Rivne","Rivne"},{"Сумська область","Sumy","Sumy"},
        {"Тернопільська область","Ternopil","Ternopil"},{"Харківська область","Kharkiv","Kharkiv"},{"Херсонська область","Kherson","Kherson"},
        {"Хмельницька область","Khmelnytskyi","Khmelnytskyi"},{"Черкаська область","Cherkasy","Cherkasy"},{"Чернівецька область","Chernivtsi","Chernivtsi"},
        {"Чернігівська область","Chernihiv","Chernihiv"},{"м. Київ","Kyiv city","Kyiv"},{"Севастополь","Sevastopol","Sevastopol"}};
    JDoc j = j_load(cache_path("alerts.json")); JNode *st = j_get(j.root, "states");
    d->alert_t = kyiv_time(j_str(j.root, "cachedat"));
    if (st && d->alert_t) for (int i = 0; i < NREGION; i++) {
        JNode *r = j_get(st, R[i][0]), *on = j_get(r, "alertnow"); if (!on || on->t != J_BOOL) continue;
        Alert *a = &d->alert[d->nalert++]; a->name = R[i][1]; a->city = R[i][2]; a->on = on->n != 0;
        if (a->on) a->since = kyiv_time(j_str(r, "changed"));
    }
    j_free(&j);
}
bool alerts_fresh(const Data *d) { time_t a = time(NULL) - d->alert_t; return d->nalert && a < 600 && a > -600; }
static int cmp_alert(const void *a, const void *b) {
    const Alert *x = *(const Alert *const *)a, *y = *(const Alert *const *)b; return (y->since > x->since) - (y->since < x->since);
}
int alert_list(const Data *d, const Alert *out[NREGION], int *lasting) {
    int n = 0; *lasting = 0;
    for (int i = 0; i < d->nalert; i++) if (d->alert[i].on) { out[n++] = &d->alert[i]; *lasting += d->alert_t - d->alert[i].since > 30 * 86400; }
    if (n) qsort(out, (size_t)n, sizeof *out, cmp_alert);
    return n;
}
const char *alert_text(const Data *d) {
    static char b[512]; const Alert *a[NREGION]; int last, n = alert_list(d, a, &last) - last; size_t k;
    if (n < 1) { snprintf(b, sizeof b, "none right now%s", last ? fmt(" (%d long-running not counted)", last) : ""); return b; }
    k = (size_t)snprintf(b, sizeof b, "%d region%s: ", n, n > 1 ? "s" : "");
    for (int i = 0; i < n; i++) k += (size_t)snprintf(b + k, sizeof b - k, "%s%s", i ? ", " : "", a[i]->name);    /* all 26 fit */
    return b;
}

/* --- front line weather --- */
static double jdbl(const JNode *n) { return n && n->t == J_NUM && fabs(n->n) < 1e11 ? n->n : NAN; }
static const char *sky(double code) {           /* WMO weather codes */
    int c = isnan(code) ? -1 : (int)code;
    return c < 0 ? "–" : c == 0 ? "clear" : c == 1 ? "mostly clear" : c == 2 ? "part cloudy" : c == 3 ? "overcast" : c < 50 ? "fog" : c < 56 ? "drizzle" : c < 58 ? "icy drizzle"
         : c < 66 ? "rain" : c < 68 ? "icy rain" : c < 78 ? "snow" : c < 83 ? "showers" : c < 87 ? "snow showers" : "thunder";
}
static void load_weather(Data *d) {
    static const char *P[NPLACE] = {"Sumy", "Kupiansk", "Kramatorsk", "Pokrovsk", "Huliaipole", "Kherson"};     /* north to south */
    JDoc j = j_load(cache_path("weather.json")); int i = 0;
    for (JNode *e = j.root && j.root->t == J_ARR ? j.root->child : NULL; e && i < NPLACE; e = e->next, i++) {
        JNode *c = j_get(e, "current"), *y = j_get(e, "daily"); Weather *w = &d->wx[i]; double t = jdbl(j_get(c, "time"));
        if (isnan(t) || isnan(jdbl(j_get(c, "temperature_2m")))) break;
        w->place = P[i]; w->t = (time_t)t; w->temp = jdbl(j_get(c, "temperature_2m")); w->wind = jdbl(j_get(c, "wind_speed_10m"));
        w->rain = jdbl(j_get(c, "precipitation")); w->sky = sky(jdbl(j_get(c, "weather_code")));
#define TOMORROW(key) jdbl((y && j_get(y, key) && j_get(y, key)->child) ? j_get(y, key)->child->next : NULL)
        w->tmin = TOMORROW("temperature_2m_min"); w->tmax = TOMORROW("temperature_2m_max"); w->rain2 = TOMORROW("precipitation_sum");
        w->wind2 = TOMORROW("wind_speed_10m_max"); w->sky2 = sky(TOMORROW("weather_code"));
        d->nwx = i + 1;
    }
    j_free(&j);
}

/* --- front line --- */
static int cmp_event(const void *a, const void *b) {
    const Event *x = a, *y = b; return (x->t > y->t) - (x->t < y->t);
}
bool area_read(long long id, int date, Area *x) {
    JDoc a = j_load(cache_path(fmt("areas_%lld.json", id)));
    memset(x, 0, sizeof *x); x->date = date; x->id = id;
    if (!a.root) return false;
    for (JNode *r = a.root->child; r; r = r->next) {
        const char *ty = j_str(r, "type"), *pc = j_str(r, "percent");
        JNode *v = j_get(r, "area"); double ar = v && v->t == J_NUM ? v->n : 0;
        if (!strcmp(ty, "occupied_after_24_02_2022")) { x->after = ar; x->pct += strtod(pc, NULL); }
        else if (!strcmp(ty, "occupied_to_24_02_2022")) { x->before = ar; x->pct += strtod(pc, NULL); }
        else if (!strcmp(ty, "liberated")) x->freed = ar;
        else if (!strcmp(ty, "unspecified")) x->unknown = ar;
    }
    j_free(&a);
    return x->after + x->before > 0;
}
static int cmp_snap(const void *a, const void *b) {
    const Snap *x = a, *y = b; return (x->t > y->t) - (x->t < y->t);
}
static void load_front(Data *d) {
    JDoc h = j_load(cache_path("history.json"));
    for (JNode *e = h.root ? h.root->child : NULL; e; e = e->next) {
        const char *c = j_str(e, "createdAt"); int hh = 0, mm = 0, dt = parse_iso(c);
        JNode *id = j_get(e, "id");
        if (dt == NA || !id || id->t != J_NUM || !(id->n > 0 && id->n < 1e15)) continue;
        sscanf(c + 10, "T%2d:%2d", &hh, &mm);
        time_t tt = (time_t)dt * 86400 + hh * 3600 + mm * 60;
        Snap *s = PUSH(d->snap, d->nsnap); s->date = dt; s->t = tt; s->id = (long long)id->n;
        const char *t = j_str(e, "descriptionEn");
        if (!*t && *j_str(e, "description")) t = "Map updated (no description in English).";
        if (*t) {
            Event *v = PUSH(d->event, d->nevent);
            v->t = tt; v->date = (int)((tt + 7200) / 86400);    /* Kyiv winter time */
            v->text = clean_html(t, strlen(t));
        }
    }
    j_free(&h);
    if (d->nevent) qsort(d->event, (size_t)d->nevent, sizeof *d->event, cmp_event);
    if (d->nsnap) qsort(d->snap, (size_t)d->nsnap, sizeof *d->snap, cmp_snap);
    for (int i = 0; i < d->nsnap; i++) {
        if (i + 1 < d->nsnap && period_start(d->snap[i+1].date, U_MONTH) == period_start(d->snap[i].date, U_MONTH)) continue;
        *PUSH(d->mend, d->nmend) = i;
        Area a; if (area_read(d->snap[i].id, d->snap[i].date, &a)) *PUSH(d->area, d->narea) = a;
    }
}

/* --- visually confirmed losses (Oryx) --- */
/* The two countries' tables name some categories differently. */
static const char *oryx_name(const char *s) {
    static const char *T[][2] = {{"All Types","All types"},
        {"Armoured Fighting Vehicles","Armoured fighting vehicles"},{"Infantry Fighting Vehicles","Infantry fighting vehicles"},
        {"Armoured Personnel Carriers","Armoured pers. carriers"},{"Mine-Resistant Ambush Protected","MRAP vehicles"},
        {"Infantry Mobility Vehicles","Infantry mobility vehicles"},{"Command Posts And Communications Stations","Command and comms posts"},
        {"Engineering Vehicles And Equipment","Engineering vehicles"},{"Unmanned Ground Vehicles","Unmanned ground vehicles"},
        {"Self-Propelled Anti-Tank Missile Systems","Self-propelled ATGMs"},
        {"Artillery Support Vehicles And Equipment","Artillery support vehicles"},
        {"Artillery and Missile Support Vehicles And Equipment","Artillery support vehicles"},
        {"Towed Artillery","Towed artillery"},{"Self-Propelled Artillery","Self-propelled artillery"},
        {"Multiple Rocket Launchers","Rocket/missile artillery"},{"Rocket and Missile Artillery","Rocket/missile artillery"},
        {"Anti-Aircraft Guns","Anti-aircraft guns"},{"Self-Propelled Anti-Aircraft Guns","Self-propelled AA guns"},
        {"Surface-To-Air Missile Systems","Surface-to-air missiles"},{"Radars And Communications Equipment","Radars and comms equipment"},
        {"Jammers And Deception Systems","Jammers"},{"Unmanned Combat Aerial Vehicles","Combat drones"},
        {"Reconnaissance Unmanned Aerial Vehicles","Reconnaissance drones"},
        {"Naval Ships","Ships and submarines"},{"Naval Ships and Submarines","Ships and submarines"},{"Logistics Trains","Logistics trains"},
        {"Trucks, Vehicles and Jeeps","Trucks and other vehicles"},{"Trucks and similar vehicles","Trucks and other vehicles"},
        {"Trucks, Vehicles, and Jeeps","Trucks and other vehicles"}};
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcasecmp(T[i][0], s)) return T[i][1];
    return s;
}
static void load_oryx(Data *d) {
    char *b = read_file(cache_path("oryx.csv"), NULL), *p = b, *f[12]; int n;
    d->oryx_date = NA;
    if (b) while ((n = csv_row(&p, f, 12)) >= 0) {
        if (n < 10 || !strncmp(f[2], "Losses of", 9)) continue;
        bool ru = !strcmp(f[1], "Russia"); if (!ru && strcmp(f[1], "Ukraine")) continue;
        char *en = clean_html(f[2], strlen(f[2])); const char *nm = oryx_name(en); Oryx *o = NULL;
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

/* --- news --- */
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
    load_econ(d); load_alerts(d); load_weather(d);
    load_feed(d, "up.rss", "Ukr. Pravda", NULL);
    load_feed(d, "ki.rss", "Kyiv Indep.", NULL);
    load_feed(d, "ukrinform.rss", "Ukrinform", NULL);
    load_feed(d, "yle_news.rss", "Yle News", "Ukrain");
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
    for (int k = 0; k < NE; k++) free(d->econ[k]);
    free(d->day); free(d->raid); free(d->model); free(d->area); free(d->event);
    free(d->oryx); free(d->news); free(d->snap); free(d->mend); free(d);
}

/* --- periods and statistics --- */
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
    Period *a = NULL; int n = 0, key = NA, r = 0, en[NE] = {0};
    for (int i = 0; i < d->nday; i++) {
        const Day *x = &d->day[i]; int k = period_start(x->date, u);
        if (k != key) {
            Period *q = PUSH(a, n); key = k; q->start = x->date;
            for (int c = 0; c < NC; c++) q->tot[c] = NA;
            for (int e = 0; e < NE; e++) { q->ec[e] = NAN; en[e] = 0; }
        }
        Period *p = &a[n-1]; p->end = x->date; p->ndays++;
        for (int c = 0; c < NC; c++) {
            if (x->inc[c] != NA) { p->sum[c] += x->inc[c]; p->known[c]++; }
            else if (i == 0 && x->tot[c] != NA) { p->sum[c] += x->tot[c]; p->known[c]++; }  /* the first report of the war */
            if (x->tot[c] != NA) p->tot[c] = x->tot[c];
        }
        while (r < d->nraid && d->raid[r].date < x->date) r++;
        if (r < d->nraid && d->raid[r].date == x->date) {
            p->rl += d->raid[r].launched; p->rd += d->raid[r].destroyed; p->rdays++;
        }
        int o = x->date - ECON_START;
        if (o >= 0 && o < d->necon) for (int e = 0; e < NE; e++) {
            double v = d->econ[e][o]; if (isnan(v)) continue;
            p->ec[e] = en[e]++ ? p->ec[e] + (v - p->ec[e]) / en[e] : v;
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
                  return lng ? fmt("week %d, %d (%.*s – %.*s)", w, y, (int)strlen(fdate(p->start)) - 5, fdate(p->start),
                             (int)strlen(fdate(p->end)) - 5, fdate(p->end)) : fmt("W%d %d", w, y);
    case U_MONTH: return lng ? fmt("%s %d", MONTHS[m-1], y) : fmt("%.3s %d", MONTHS[m-1], y);
    case U_QUART: return lng ? fmt("quarter %d, %d", (m-1)/3+1, y) : fmt("Q%d %d", (m-1)/3+1, y);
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
        int v = i ? d->day[i].inc[c] : d->day[0].tot[c];     /* the first report is a running total */
        if (v != NA) { s += v; k++; }
    }
    return k ? (double)s / k : NAN;
}
long sum_last(const Data *d, int c, int idx, int n) {
    long s = 0; int k = 0;
    for (int i = idx; i > idx - n && i >= 0; i--) {
        int v = i ? d->day[i].inc[c] : d->day[0].tot[c];     /* the first report is a running total */
        if (v != NA) { s += v; k++; }
    }
    return k ? s : NA;
}
int rank_of(const Data *d, int c, int idx) {
    int v = d->day[idx].inc[c], r = 1; if (v == NA) return 0;
    for (int i = 0; i < d->nday; i++) if (d->day[i].inc[c] != NA && d->day[i].inc[c] > v) r++;
    return r;
}
bool milestone(const Data *d, int c, Milestone *m) {
    memset(m, 0, sizeof *m); m->cat = c; m->eta = m->passed_date = NA;
    int last = d->nday - 1; if (last < 0 || d->day[last].tot[c] == NA || d->day[last].tot[c] <= 0) return false;
    m->total = d->day[last].tot[c];
    int step = 1; while (step < m->total / 100) step *= 10;
    if (step * 100 <= m->total) step *= 10;
    if (step < 10) step = 10;
    m->passed = m->total / step * step; m->next = m->passed + step; m->left = m->next - m->total;
    m->rate = avg(d, c, last, 30);
    if (m->rate > 0 && m->left / m->rate < 3650) m->eta = d->day[last].date + (int)ceil(m->left / m->rate);
    if (m->passed) for (int i = 0; i <= last; i++)
        if (d->day[i].tot[c] != NA && d->day[i].tot[c] >= m->passed) { m->passed_date = d->day[i].date; break; }
    return true;
}
int snap_before(const Data *d, int date) {
    int r = -1; for (int i = 0; i < d->nsnap && d->snap[i].date < date; i++) r = i;
    return r;
}
static bool matches(const char *q, const char *a, const char *b) {
    char w[128]; bool any = false;
    while (*q) {
        size_t n = strcspn(q, " "); if (n >= sizeof w) return false;
        if (n) {
            memcpy(w, q, n); w[n] = 0; any = true;
            if (!strcasestr(a, w) && !(b && strcasestr(b, w))) return false;
        }
        q += n + (q[n] == ' ');
    }
    return any;
}
static int cmp_hit(const void *a, const void *b) { const Hit *x = a, *y = b; return (y->t > x->t) - (y->t < x->t); }
int search(const Data *d, const char *q, Hit **out) {
    Hit *h = NULL; int n = 0;
    for (int i = 0; i < d->nnews; i++) if (matches(q, d->news[i].title, d->news[i].body)) *PUSH(h, n) = (Hit){d->news[i].t, true, i};
    for (int i = 0; i < d->nevent; i++) if (matches(q, d->event[i].text, NULL)) *PUSH(h, n) = (Hit){d->event[i].t, false, i};
    if (n) qsort(h, (size_t)n, sizeof *h, cmp_hit);
    *out = h;
    return n;
}
const char *hit_text(const Data *d, const Hit *h, const char *q) {
    if (h->news) return d->news[h->i].title;
    const char *t = d->event[h->i].text, *m; char w[128];
    q += strspn(q, " "); size_t n = strcspn(q, " "); if (!n || n >= sizeof w) return t;
    memcpy(w, q, n); w[n] = 0; m = strcasestr(t, w);
    if (!m || m - t < 24) return t;
    m -= 20; while (m > t && m[-1] != ' ') m--;
    return m;
}
const Raid *raid_at(const Data *d, int date) {
    return d->nraid ? bsearch(&(Raid){.date = date}, d->raid, (size_t)d->nraid, sizeof *d->raid, cmp_raid) : NULL;
}
int first_model(const Data *d, int date) {
    int lo = 0, hi = d->nmodel;
    while (lo < hi) { int m = (lo + hi) / 2; if (d->model[m].date < date) lo = m + 1; else hi = m; }
    return lo;
}
