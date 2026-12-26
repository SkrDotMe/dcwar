/* dcwar – statistics on Russia's war of aggression against Ukraine, in a terminal. */
#define _GNU_SOURCE
#include "data.h"
#include "dckit.h"
#include "fetch.h"
#include "map.h"
#include "out.h"
#include "term.h"
#include "views.h"
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define VERSION "1.2"

static void usage(void) {
    puts("Usage: dcwar [option]\n\n"
         "  (no option)           interactive view\n"
         "  --summary             latest situation as text (needs no terminal)\n"
         "  --report [period]     report on the last complete week (default), or on the\n"
         "                        last complete day, month, quarter or year\n"
         "  --milestones          next round numbers and when they are expected\n"
         "  --search TEXT         search news and front line events\n"
         "  --line                one line for a status bar; never waits for the network\n"
         "                        unless nothing has been downloaded yet\n"
         "  --csv [period]        losses as CSV: day, week, month, quarter, year\n"
         "  --json [topic]        JSON: summary, day, week, month, quarter, year, raids,\n"
         "                        front, events, oryx, milestones, news, alerts,\n"
         "                        weather, economy, all\n"
         "                        With another option: that output as JSON, for example\n"
         "                        --report week --json\n"
         "  --update              fetch data that is out of date and exit (suits cron)\n"
         "  --offline             use only data already downloaded\n"
         "  --theme NAME          colour theme of the interactive view, for this time\n"
         "  --help, --version\n\n"
         "Data is stored in ~/.cache/dcwar (or $DCWAR_CACHE).\n\n"
         "The key t shows the themes. Without a choice it is shared, that of all dc programs:");
    struct dk_config c; dk_load(&c); int col = 0, n = dk_theme_count();
    for (int i = 0; i < n; i++) {
        const char *s = dk_theme_get(i)->name; int l = (int)strlen(s) + 2;
        if (col + l > 76) col = 0;
        printf("%s%s%s", col ? " " : i ? "\n  " : "  ", s, i + 1 < n ? "," : "\n"); col += l;
    }
}

static pid_t upid = -1; static int ufd = -1; static int uerr; static char uerrs[100];
static Upd uhow; static bool uagain;            /* the user asked for a refresh during a timed update */
static void start(Upd how) {
    if (upid > 0) {
        if (how != UP_FORCE || uhow != UP_TIMER) return;
        uagain = true;
    } else {
        uerr = 0; uerrs[0] = 0; uhow = how;
        upid = update_start(how, &ufd);
        if (upid < 0) { snprintf(v_status, sizeof v_status, "could not start the update"); return; }
    }
    /* Timed updates run every minute, so they are silent unless something fails. */
    if (how != UP_TIMER) snprintf(v_status, sizeof v_status, "checking for updates…");
}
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
            else if (*s == 'P' && s[1]) { if (uhow != UP_TIMER) snprintf(v_status, sizeof v_status, "fetching: %s", s + 2); }
            else if (*s == 'E' && s[1]) { uerr++; if (!uerrs[0]) snprintf(uerrs, sizeof uerrs, "%s", s + 2); }
            s = e + 1;
        }
        n = strlen(s); memmove(b, s, n + 1);
        if (n == sizeof b - 1) n = 0;
    }
    if (load) v_data(data_load());
    if (done) {
        close(ufd); ufd = -1; n = 0;
        while (waitpid(upid, NULL, 0) < 0 && errno == EINTR) {}
        upid = -1;
        if (uagain) { uagain = false; start(UP_FORCE); return; }
        if (!uerr) { v_status[0] = 0; return; }
        if (uerr > 1) snprintf(v_status, sizeof v_status, "failed: %s and %d more", uerrs, uerr - 1);
        else snprintf(v_status, sizeof v_status, "failed: %s", uerrs);
    }
}
/* Fetches the maps that the last drawing lacked, one batch at a time. */
static pid_t mpid = -1; static int mfd = -1;
static void want_maps(void) {
    if (mpid > 0 || (!map_want[0] && !map_want[1])) return;
    long long ids[2] = {map_want[0], map_want[1]};
    /* The running update fetches the newest map anyway. */
    if (upid > 0 && D->nsnap) for (int i = 0; i < 2; i++) if (ids[i] == D->snap[D->nsnap - 1].id) ids[i] = 0;
    if (!ids[0] && !ids[1]) return;
    mpid = map_start(ids, 2, &mfd);
    if (mpid < 0) { mfd = -1; map_failed(ids[0]); map_failed(ids[1]); }
}
static void pump_maps(void) {
    static char b[256]; static size_t n; bool done = false;
    for (;;) {
        ssize_t r = read(mfd, b + n, sizeof b - n - 1);
        if (r < 0 && errno == EINTR) continue;
        if (r == 0) done = true;
        if (r <= 0) break;
        n += (size_t)r; b[n] = 0;
        char *s = b, *e;
        while ((e = strchr(s, '\n'))) { *e = 0; if (*s == 'F') map_failed(strtoll(s + 1, NULL, 10)); s = e + 1; }
        n = strlen(s); memmove(b, s, n + 1);
        if (n == sizeof b - 1) n = 0;
    }
    if (!done) return;
    close(mfd); mfd = -1; n = 0;
    while (waitpid(mpid, NULL, 0) < 0 && errno == EINTR) {}
    mpid = -1;
}
enum { CHECK = 60 };                            /* seconds between timed updates */
static int tui(bool net, const char *theme) {
    v_theme(theme);
    if (!t_init()) { fputs("dcwar: no usable terminal. Try: dcwar --summary\n", stderr); return 1; }
    map_offline = !net;
    v_draw(); if (!t_flush()) return 1;
    if (net) start(UP_START);
    time_t last = time(NULL); bool run = true, dirty = true;
    while (run && !t_quit) {
        if (t_resized) { t_size(); dirty = true; if (write(1, "\x1b[0m\x1b[2J", 8) < 0) break; }
        if (dirty) { v_draw(); if (!t_flush()) break; dirty = false; if (net) want_maps(); }
        struct pollfd p[3] = {{0, POLLIN, 0}, {ufd, POLLIN, 0}, {mfd, POLLIN, 0}};   /* -1 is ignored */
        long left = last + CHECK - time(NULL);
        int r = poll(p, 3, left < 1 ? 1000 : left < 30 ? (int)left * 1000 : 30000);
        if (r < 0 && errno != EINTR) break;
        if (r < 0) continue;
        if (ufd >= 0 && p[1].revents) { pump(); dirty = true; }
        if (mfd >= 0 && p[2].revents) { pump_maps(); dirty = true; }
        if (p[0].revents) {
            int k;
            while (run && (k = t_key())) {
                dirty = true;
                if (k < 0) { run = false; break; }
                int a = v_key(k);
                if (a == V_QUIT) run = false;
                if (a == V_REFRESH) { map_failed(0); if (net) start(UP_FORCE); else snprintf(v_status, sizeof v_status, "network disabled (--offline)"); }
            }
        }
        if (net && upid < 0 && time(NULL) - last >= CHECK) { last = time(NULL); start(UP_TIMER); dirty = true; }
    }
    if (upid > 0) { kill(-upid, SIGTERM); waitpid(upid, NULL, 0); }
    if (mpid > 0) { kill(-mpid, SIGTERM); waitpid(mpid, NULL, 0); }
    t_end();
    return 0;
}

static const char *value(int argc, char **argv, int *i) {     /* optional value of an option */
    return *i + 1 < argc && argv[*i + 1][0] != '-' ? argv[++*i] : NULL;
}
int main(int argc, char **argv) {
    enum { TUI, SUM, CSV, REP, STONES, FIND, LINE, TOPIC, UPD } mode = TUI;
    bool net = true, json = false; const char *unit = NULL, *topic = NULL, *q = NULL, *theme = NULL, *v;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; int m = -1;
        if (!strcmp(a, "--summary")) m = SUM;
        else if (!strcmp(a, "--csv")) { m = CSV; if ((v = value(argc, argv, &i))) unit = v; }
        else if (!strcmp(a, "--report")) { m = REP; if ((v = value(argc, argv, &i))) unit = v; }
        else if (!strcmp(a, "--milestones")) m = STONES;
        else if (!strcmp(a, "--search")) {
            m = FIND; if (i + 1 < argc) q = argv[++i];
            if (!q || !q[strspn(q, " ")]) { fputs("dcwar: --search needs a text\n", stderr); return 2; }
        }
        else if (!strcmp(a, "--line")) m = LINE;
        else if (!strcmp(a, "--json")) { json = true; if ((v = value(argc, argv, &i))) { topic = v; m = TOPIC; } }
        else if (!strcmp(a, "--update")) m = UPD;
        else if (!strcmp(a, "--offline")) net = false;
        else if (!strcmp(a, "--theme") && i + 1 < argc) theme = argv[++i];
        else if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { puts("dcwar " VERSION); return 0; }
        else { fprintf(stderr, "dcwar: unknown option. See: dcwar --help\n"); return 2; }
        if (m >= 0 && mode != TUI) { fputs("dcwar: these options cannot be combined. See: dcwar --help\n", stderr); return 2; }
        if (m >= 0) mode = m;
    }
    struct dk_config shared; dk_load(&shared);          /* the user's own themes */
    if (theme && dk_choice_find(theme) == DK_NO_THEME) { fprintf(stderr, "dcwar: there is no theme called %s. See: dcwar --help\n", theme); return 2; }
    int u = unit ? out_unit(unit) : mode == REP ? U_WEEK : U_DAY;
    if (u < 0) { fputs("dcwar: unknown period. Choose one of: day, week, month, quarter, year\n", stderr); return 2; }
    if (json && (mode == TUI || mode == SUM || mode == LINE)) { mode = TOPIC; topic = "summary"; }
    if (json && mode == CSV) { mode = TOPIC; topic = unit ? unit : "day"; }
    if (json && mode == UPD) { fputs("dcwar: --update has no JSON output\n", stderr); return 2; }
    if (mode == TOPIC && !out_topic(topic)) { fprintf(stderr, "dcwar: unknown topic. Choose one of: %s\n", TOPICS); return 2; }
    if (!cache_init()) { fputs("dcwar: cannot create the cache directory\n", stderr); return 1; }
    const char *term = getenv("TERM");
    if (mode == TUI && (!isatty(0) || !isatty(1) || !term || !strcmp(term, "dumb"))) mode = SUM;
    if (mode == LINE && !access(cache_path("personnel.json"), R_OK)) net = false;
    if (mode != TUI && net) {
        int p = isatty(2) ? 2 : -1, bad = 0;
        if (p == 2) fputs("Fetching data…\n", stderr);
        bad = update_all(mode == UPD && p < 0 ? UP_TIMER : UP_START, -1);   /* go easy on failing sources in cron */
        if (mode == UPD) { if (bad) fprintf(stderr, "dcwar: %d sources failed to update\n", bad); return bad ? 1 : 0; }
    }
    D = data_load();
    int rc = 0;
    switch (mode) {
    case SUM: rc = out_summary(); break;            case CSV: rc = out_csv((Unit)u); break;
    case REP: rc = out_report((Unit)u, net, json); break;
    case STONES: rc = out_milestones(json); break;  case FIND: rc = out_search(q, json); break;
    case LINE: rc = out_line(); break;              case TOPIC: rc = out_json(topic); break;
    default: rc = tui(net, theme);
    }
    data_free(D);
    if (fflush(stdout) || ferror(stdout)) { perror("dcwar"); return 1; }
    return rc;
}
