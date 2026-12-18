#define _GNU_SOURCE
#include "fetch.h"
#include "json.h"
#include "util.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char dir[3072];

static bool mkdirs(char *p) {
    for (char *s = p + 1; *s; s++) if (*s == '/') {
        *s = 0; int r = mkdir(p, 0700); *s = '/';
        if (r && errno != EEXIST) return false;
    }
    return !mkdir(p, 0700) || errno == EEXIST;
}
bool cache_init(void) {
    const char *e = getenv("DCWAR_CACHE"), *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    int n;
    if (e && *e == '/') n = snprintf(dir, sizeof dir, "%s", e);
    else if (x && *x == '/') n = snprintf(dir, sizeof dir, "%s/dcwar", x);
    else if (h && *h == '/') n = snprintf(dir, sizeof dir, "%s/.cache/dcwar", h);
    else return false;
    return n > 0 && n < (int)sizeof dir && mkdirs(dir);
}
const char *cache_path(const char *name) {
    static char b[4][4096]; static int i; i = (i + 1) % 4;
    snprintf(b[i], sizeof b[i], "%s/%s", dir, name); return b[i];
}
static long age(const char *name) {
    struct stat st; if (stat(cache_path(name), &st)) return -1;
    long a = (long)(time(NULL) - st.st_mtime); return a < 0 ? 0 : a;
}

/* Is it time to fetch this file? 1 = yes, 0 = it is fresh, -1 = it failed a moment
 * ago, so wait up to ten minutes. The slack is for the time a download takes:
 * without it, a file fetched every minute would miss every other round. */
enum { RETRY = 600 };
static long slack(long ttl) { return ttl > 300 ? ttl / 20 : 15; }
static int due(const char *name, long ttl, Upd how) {
    if (how == UP_FORCE) return 1;
    long a = age(name); if (a >= 0 && a < ttl - slack(ttl)) return 0;
    if (how == UP_START) return 1;
    long f = age(fmt("%s.fail", name));
    if (ttl > RETRY) ttl = RETRY;
    return f < 0 || f >= ttl - slack(ttl) ? 1 : -1;
}
static bool mark(const char *name, bool ok) {
    const char *p = cache_path(fmt("%s.fail", name));
    if (ok) { unlink(p); return true; }
    int f = open(p, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (f >= 0) { if (futimens(f, NULL)) {} close(f); }
    return false;
}

/* Fetches one URL. No shell is involved, and the old file is replaced
 * only once the new one is fully downloaded and looks right. */
static bool get(const char *url, const char *name, const char *starts) {
    char tmp[4200]; snprintf(tmp, sizeof tmp, "%s.%ld.tmp", cache_path(name), (long)getpid());
    pid_t pid = fork(); if (pid < 0) return false;
    if (!pid) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        execlp("curl", "curl", "-q", "-fsSL", "--proto", "=https", "--proto-redir", "=https",
               "--connect-timeout", "15", "--max-time", "90", "--max-filesize", "33554432",
               "--retry", "1", "--compressed", "-A", "dcwar/1.0", "-o", tmp, "--", url, (char *)NULL);
        _exit(127);
    }
    int st; while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return false;
    bool ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (ok) {
        FILE *f = fopen(tmp, "rb"); int c = EOF;
        if (f) { do c = fgetc(f); while (c != EOF && (isspace(c) || c == 0xEF || c == 0xBB || c == 0xBF)); fclose(f); }
        ok = c != EOF && strchr(starts, c);
    }
    if (ok) ok = !rename(tmp, cache_path(name));
    if (!ok) unlink(tmp);
    return ok;
}

#define LOSS "https://raw.githubusercontent.com/PetroIvaniuk/2022-Ukraine-Russia-War-Dataset/main/data/"
#define CSIS "https://docs.google.com/spreadsheets/d/1kb1nL2IgkOXmnSwkAoqnqVq05lXt0U0P1yRIvJk_0j4/gviz/tq?tqx=out:csv&sheet="
#define FRED "https://fred.stlouisfed.org/graph/fredgraph.csv?cosd=2022-01-01&id="
#define BIS  "https://stats.bis.org/api/v1/data/"
#define BISQ "/all?startPeriod=2022-01-01&detail=dataonly&format=csv"
static const struct { const char *name, *url, *starts, *label; int ttl; } SRC[] = {
    {"personnel.json", LOSS "russia_losses_personnel.json", "[", "personnel losses", 1800},
    {"equipment.json", LOSS "russia_losses_equipment.json", "[", "equipment losses", 1800},
    {"latest.json", "https://russianwarship.rip/api/v2/statistics/latest", "{", "latest daily report", 900},
    {"alerts.json", "https://ubilling.net.ua/aerialalerts/", "{", "air alerts", 60},
    {"up.rss",   "https://www.pravda.com.ua/eng/rss/", "<", "Ukrainska Pravda", 60},
    {"ki.rss",   "https://kyivindependent.com/news-archive/rss/", "<", "Kyiv Independent", 60},
    {"ukrinform.rss", "https://www.ukrinform.net/rss/block-lastnews", "<", "Ukrinform", 60},
    {"yle_news.rss", "https://feeds.yle.fi/uutiset/v1/recent.rss?publisherIds=YLE_NEWS", "<", "Yle News", 60},
    {"history.json", "https://deepstatemap.live/api/history/public", "[", "front line events", 3600},
    {"raids.csv",  CSIS "missiles_daily", "\"", "air raids", 3600},
    {"models.csv", CSIS "dat_expanded_preprocessed", "\"", "air raid weapon types", 3600},
    /* The places are in the same order as in load_weather (data.c). */
    {"weather.json", "https://api.open-meteo.com/v1/forecast?latitude=50.91,49.71,48.74,48.28,47.66,46.64"
        "&longitude=34.80,37.61,37.58,37.18,36.26,32.62&current=temperature_2m,precipitation,wind_speed_10m,weather_code"
        "&daily=temperature_2m_min,temperature_2m_max,precipitation_sum,wind_speed_10m_max,weather_code"
        "&forecast_days=2&timezone=Europe%2FKyiv&timeformat=unixtime&wind_speed_unit=ms", "[", "front line weather", 3600},
    {"brent.csv",   FRED "DCOILBRENTEU", "o\"", "oil price", 21600},
    {"rouble.csv",  BIS "WS_XRU/D.RU.RUB.A" BISQ, "F\"", "rouble exchange rate", 21600},
    {"keyrate.csv", BIS "WS_CBPOL/D.RU" BISQ, "F\"", "Russian key rate", 21600},
};

bool fetch_areas(long long id) {
    char name[64], url[160]; snprintf(name, sizeof name, "areas_%lld.json", id);
    snprintf(url, sizeof url, "https://deepstatemap.live/api/history/%lld/areas", id);
    return age(name) >= 0 || get(url, name, "[");
}
const char *map_file(long long id) { return cache_path(fmt("map_%lld.json", id)); }

static bool fetch_map(long long id) {
    char name[64], url[160]; snprintf(name, sizeof name, "map_%lld.json", id);
    snprintf(url, sizeof url, "https://deepstatemap.live/api/history/%lld/geojson", id);
    return age(name) >= 0 || get(url, name, "{");
}
/* Deletes maps that are no longer the last one of their month. */
static void prune_maps(const long long *ids, int n) {
    DIR *d = opendir(dir); if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        long long id; int end = 0; bool keep = false;
        if (sscanf(e->d_name, "map_%lld.json%n", &id, &end) != 1 || !end || e->d_name[end]) continue;
        for (int i = 0; i < n && !keep; i++) keep = ids[i] == id;
        if (!keep) unlink(cache_path(e->d_name));
    }
    closedir(d);
}
static int deepstate(Upd how, int fd) {
    int bad = 0, got = 0;
    JDoc d = j_load(cache_path("history.json"));
    if (!d.root) return 1;
    /* The last snapshot of every month; the final one is the newest. */
    long long ids[400]; int n = 0; char prev[8] = "";
    for (JNode *e = d.root->child; e; e = e->next) {
        const char *c = j_str(e, "createdAt"); JNode *id = j_get(e, "id");
        if (parse_iso(c) == NA || !id || id->t != J_NUM || !(id->n > 0 && id->n < 1e15)) continue;
        if (strncmp(prev, c, 7)) { if (n == 400) break; n++; memcpy(prev, c, 7); prev[7] = 0; }
        ids[n - 1] = (long long)id->n;
    }
    j_free(&d);
    if (!n) return 1;

    if (age(fmt("map_%lld.json", ids[n - 1])) < 0) {
        dprintf(fd, "P front line map\n");
        if (due("map", 0, how) > 0 && mark("map", fetch_map(ids[n - 1]))) { prune_maps(ids, n); dprintf(fd, "L\n"); }
        else { bad++; dprintf(fd, "E front line map\n"); }
    }
    for (int i = n - 1; i >= 0; i--) {
        if (age(fmt("areas_%lld.json", ids[i])) >= 0) continue;
        dprintf(fd, "P occupied areas, %d left\n", i + 1);
        if (due("areas", 0, how) < 0 || !mark("areas", fetch_areas(ids[i]))) { dprintf(fd, "E occupied areas\n"); bad++; break; }
        got++;
        nanosleep(&(struct timespec){0, 150000000}, NULL);      /* be gentle to the server */
    }
    if (got) dprintf(fd, "L\n");
    return bad;
}

/* Removes temporary files left behind by interrupted downloads. */
static void sweep(void) {
    DIR *d = opendir(dir); if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        size_t n = strlen(e->d_name);
        if (n > 4 && !strcmp(e->d_name + n - 4, ".tmp") && age(e->d_name) > 600) unlink(cache_path(e->d_name));
    }
    closedir(d);
}
int update_all(Upd how, int fd) {
    int bad = 0, got = 0, lock = open(cache_path("lock"), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB)) {
        dprintf(fd, "P waiting for another dcwar to update\n");
        while (flock(lock, LOCK_EX) && errno == EINTR) {}
        if (how == UP_FORCE) how = UP_START;
    }
    sweep();
    unlink(cache_path("map.json")); unlink(cache_path("map.id"));       /* left by version 1.0 */
    for (size_t i = 0; i < sizeof SRC / sizeof *SRC; i++) {
        int go = due(SRC[i].name, SRC[i].ttl, how);
        if (go > 0) {
            dprintf(fd, "P %s\n", SRC[i].label);
            if (mark(SRC[i].name, get(SRC[i].url, SRC[i].name, SRC[i].starts))) got++; else go = -1;
        }
        if (go < 0) { bad++; dprintf(fd, "E %s\n", SRC[i].label); }
        if (i == 3 && got) { dprintf(fd, "L\n"); got = 0; }
    }
    int go = due("oryx.csv", 21600, how);
    if (go > 0) {
        /* The file is named by date, and today's version may not exist yet. */
        dprintf(fd, "P visually confirmed losses\n");
        bool ok = false;
        for (int k = 0; k < 5 && !ok; k++) {
            int y, m, d; char url[200]; day_to_ymd(today() - k, &y, &m, &d);
            snprintf(url, sizeof url, "https://raw.githubusercontent.com/leedrake5/Russia-Ukraine/main/data/byType/%04d-%02d-%02d.csv", y, m, d);
            ok = get(url, "oryx.csv", "\"");
        }
        if (mark("oryx.csv", ok)) got++; else go = -1;
    }
    if (go < 0) { bad++; dprintf(fd, "E visually confirmed losses\n"); }
    if (got) dprintf(fd, "L\n");
    bad += deepstate(how, fd);
    if (lock >= 0) close(lock);
    return bad;
}

/* Forks a child with default signals and no terminal. Returns 0 in the child,
 * where *fd is the write end of the pipe; in the parent it is the read end. */
static pid_t child(int *fd) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return -1; }
    if (!pid) {
        setpgid(0, 0);                          /* the parent can stop the whole group */
        int s[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGWINCH};
        for (size_t i = 0; i < sizeof s / sizeof *s; i++) signal(s[i], SIG_DFL);
        close(p[0]);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        *fd = p[1];
        return 0;
    }
    setpgid(pid, pid);
    close(p[1]); fcntl(p[0], F_SETFL, O_NONBLOCK);
    *fd = p[0];
    return pid;
}
pid_t update_start(Upd how, int *fd) {
    pid_t pid = child(fd);
    if (!pid) _exit(update_all(how, *fd) ? 1 : 0);
    return pid;
}
pid_t map_start(const long long *ids, int n, int *fd) {
    pid_t pid = child(fd); if (pid) return pid;
    for (int i = 0; i < n; i++) if (ids[i]) dprintf(*fd, "%c %lld\n", fetch_map(ids[i]) ? 'M' : 'F', ids[i]);
    _exit(0);
}
