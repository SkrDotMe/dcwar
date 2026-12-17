/* dcwar – statistics on Russia's war of aggression against Ukraine, in a terminal. */
#define _GNU_SOURCE
#include "data.h"
#include "fetch.h"
#include "term.h"
#include "views.h"
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define VERSION "1.0"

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
static int summary(void) {
    if (!D->nday) { fputs("dcwar: no data. Check the network connection and that curl is installed.\n", stderr); return 1; }
    int i = D->nday - 1; const Day *d = &D->day[i];
    printf("Russian losses %s (day %s of the war), as claimed by the General Staff of Ukraine\n\n", fdate(d->date), num(d->date - WAR_START + 1));
    pad("", 26, false); pad("day", 9, true); pad("30d avg", 10, true); pad("total", 12, true); putchar('\n');
    for (int c = 0; c < NC; c++) {
        pad(CAT[c], 26, false); pad(numsign(d->inc[c]), 9, true); pad(dec1(avg(D, c, i, 30)), 10, true); pad(num(d->tot[c]), 12, true); putchar('\n');
    }
    putchar('\n');
    if (D->narea) {
        const Area *a = &D->area[D->narea - 1];
        printf("Occupied area: %s km² (%s%%), DeepState %s\n", num(lround(a->after + a->before)), dec1(a->pct), fdate(a->date));
    }
    printf("Civilian casualties (UN, %s): %s killed, %s injured\n", UN_DATE, num(UN_KILLED), num(UN_INJURED));
    if (D->nnews) puts("\nLatest news:");
    for (int k = 0; k < D->nnews && k < 5; k++) { fputs("  - ", stdout); say(D->news[k].title); printf(" (%s)\n", D->news[k].src); }
    return 0;
}
static int csv(const char *unit) {
    static const char *U[NU] = {"day","week","month","quarter","year"};
    static const char *COL[NC] = {"personnel","tanks","armoured_vehicles","artillery","drones","vehicles_fuel_tanks","mlrs",
        "air_defence","cruise_missiles","aircraft","helicopters","special_equipment","ground_robots","ships","submarines"};
    int u = 0; while (u < NU && strcmp(U[u], unit)) u++;
    if (u == NU) { fputs("dcwar: unknown period. Choose one of: day, week, month, quarter, year\n", stderr); return 2; }
    Period *p; int n = build_periods(D, (Unit)u, &p); if (!n) { fputs("dcwar: no data.\n", stderr); free(p); return 1; }
    printf("start,end");
    for (int c = 0; c < NC; c++) printf(",%s", COL[c]);
    puts(",raids_launched,raids_intercepted");
    for (int i = 0; i < n; i++) {
        int y, m, d; day_to_ymd(p[i].start, &y, &m, &d); printf("%04d-%02d-%02d", y, m, d);
        day_to_ymd(p[i].end, &y, &m, &d); printf(",%04d-%02d-%02d", y, m, d);
        for (int c = 0; c < NC; c++) { putchar(','); if (p[i].known[c]) printf("%d", p[i].sum[c]); }
        if (p[i].rdays) printf(",%d,%d\n", p[i].rl, p[i].rd); else puts(",,");
    }
    free(p);
    return 0;
}
static void usage(void) {
    puts("Usage: dcwar [option]\n\n"
         "  (no option)           interactive view\n"
         "  --summary             latest situation as text (needs no terminal)\n"
         "  --csv [period]        losses as CSV: day, week, month, quarter, year\n"
         "  --update              fetch fresh data and exit (suits cron)\n"
         "  --offline             use only data already downloaded\n"
         "  --help, --version\n\n"
         "Data is stored in ~/.cache/dcwar (or $DCWAR_CACHE).");
}

static pid_t upid = -1; static int ufd = -1; static int uerr; static char uerrs[100];
static void start(bool force) {
    if (upid > 0) return;
    uerr = 0; uerrs[0] = 0;
    upid = update_start(force, &ufd);
    snprintf(v_status, sizeof v_status, upid > 0 ? "checking for updates…" : "could not start the update");
}
static void reload(void) { Data *n = data_load(); data_free(D); D = n; }
/* Reads messages from the update process. */
static void pump(void) {
    static char b[1024]; static size_t n; bool load = false, done = false;
    for (;;) {
        ssize_t r = read(ufd, b + n, sizeof b - n - 1);
        if (r < 0 && errno == EINTR) continue;
        if (r == 0) done = true;
        if (r <= 0) break;
        n += (size_t)r; b[n] = 0;
        char *s = b, *e;
        while ((e = strchr(s, '\n'))) {
            *e = 0;
            if (*s == 'L') load = true;
            else if (*s == 'P' && s[1]) snprintf(v_status, sizeof v_status, "fetching: %s", s + 2);
            else if (*s == 'E' && s[1]) { uerr++; if (!uerrs[0]) snprintf(uerrs, sizeof uerrs, "%s", s + 2); }
            s = e + 1;
        }
        n = strlen(s); memmove(b, s, n + 1);
        if (n == sizeof b - 1) n = 0;
    }
    if (load) reload();
    if (done) {
        close(ufd); ufd = -1; n = 0;
        while (waitpid(upid, NULL, 0) < 0 && errno == EINTR) {}
        upid = -1;
        if (!uerr) { v_status[0] = 0; return; }
        if (uerr > 1) snprintf(v_status, sizeof v_status, "failed: %s and %d more", uerrs, uerr - 1);
        else snprintf(v_status, sizeof v_status, "failed: %s", uerrs);
    }
}
static int tui(bool net) {
    if (!t_init()) { fputs("dcwar: no usable terminal. Try: dcwar --summary\n", stderr); return 1; }
    v_draw(); if (!t_flush()) return 1;
    if (net) start(false);
    time_t last = time(NULL); bool run = true, dirty = true;
    while (run && !t_quit) {
        if (t_resized) { t_size(); dirty = true; if (write(1, "\x1b[0m\x1b[2J", 8) < 0) break; }
        if (dirty) { v_draw(); if (!t_flush()) break; dirty = false; }
        struct pollfd p[2] = {{0, POLLIN, 0}, {ufd, POLLIN, 0}};
        int r = poll(p, ufd >= 0 ? 2 : 1, 30000);
        if (r < 0 && errno != EINTR) break;
        if (r < 0) continue;
        if (ufd >= 0 && p[1].revents) { pump(); dirty = true; }
        if (p[0].revents) {
            int k;
            while (run && (k = t_key())) {
                dirty = true;
                if (k < 0) { run = false; break; }
                int a = v_key(k);
                if (a == V_QUIT) run = false;
                if (a == V_REFRESH) { if (net) start(true); else snprintf(v_status, sizeof v_status, "network disabled (--offline)"); }
            }
        }
        if (net && upid < 0 && time(NULL) - last > 600) { last = time(NULL); start(false); dirty = true; }
    }
    if (upid > 0) { kill(-upid, SIGTERM); waitpid(upid, NULL, 0); }
    t_end();
    return 0;
}

int main(int argc, char **argv) {
    enum { TUI, SUM, CSV, UPD } mode = TUI; bool net = true; const char *unit = "day";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--summary")) mode = SUM;
        else if (!strcmp(a, "--csv")) { mode = CSV; if (i + 1 < argc && argv[i+1][0] != '-') unit = argv[++i]; }
        else if (!strcmp(a, "--update")) mode = UPD;
        else if (!strcmp(a, "--offline")) net = false;
        else if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { puts("dcwar " VERSION); return 0; }
        else { fprintf(stderr, "dcwar: unknown option. See: dcwar --help\n"); return 2; }
    }
    if (!cache_init()) { fputs("dcwar: cannot create the cache directory\n", stderr); return 1; }
    const char *term = getenv("TERM");
    if (mode == TUI && (!isatty(0) || !isatty(1) || !term || !strcmp(term, "dumb"))) mode = SUM;
    if (mode != TUI && net) {
        int p = isatty(2) ? 2 : -1, bad = 0;
        if (p == 2) fputs("Fetching data…\n", stderr);
        bad = update_all(mode == UPD, -1);
        if (mode == UPD) { if (bad) fprintf(stderr, "dcwar: %d sources failed to update\n", bad); return bad ? 1 : 0; }
    }
    D = data_load();
    int rc = mode == SUM ? summary() : mode == CSV ? csv(unit) : tui(net);
    data_free(D);
    return rc;
}
