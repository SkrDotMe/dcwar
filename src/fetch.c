#define _GNU_SOURCE
#include "fetch.h"
#include "json.h"
#include "util.h"
#include <ctype.h>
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

/* Hakee yhden osoitteen. Komentotulkkia ei käytetä, ja vanha tiedosto
 * korvataan vasta, kun uusi on kokonaan haettu ja näyttää oikealta. */
static bool get(const char *url, const char *name, const char *starts) {
    char tmp[4200]; snprintf(tmp, sizeof tmp, "%s.tmp", cache_path(name));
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
static const struct { const char *name, *url, *starts, *label; int ttl; } SRC[] = {
    {"personnel.json", LOSS "russia_losses_personnel.json", "[", "henkilöstötappiot", 3600},
    {"equipment.json", LOSS "russia_losses_equipment.json", "[", "kalustotappiot", 3600},
    {"latest.json", "https://russianwarship.rip/api/v2/statistics/latest", "{", "viimeisin päiväraportti", 1800},
    {"up.rss",   "https://www.pravda.com.ua/eng/rss/", "<", "Ukrainska Pravda", 900},
    {"ki.rss",   "https://kyivindependent.com/news-archive/rss/", "<", "Kyiv Independent", 900},
    {"ukrinform.rss", "https://www.ukrinform.net/rss/block-lastnews", "<", "Ukrinform", 900},
    {"yle.rss",  "https://feeds.yle.fi/uutiset/v1/recent.rss?publisherIds=YLE_UUTISET&concepts=18-34953", "<", "Yle", 900},
    {"history.json", "https://deepstatemap.live/api/history/public", "[", "rintaman tapahtumat", 3600},
    {"raids.csv",  CSIS "missiles_daily", "\"", "ilmaiskut", 21600},
    {"models.csv", CSIS "dat_expanded_preprocessed", "\"", "ilmaiskujen asetyypit", 21600},
};

static int deepstate(int fd) {
    int bad = 0;
    JDoc d = j_load(cache_path("history.json"));
    if (!d.root) return 1;
    /* Kuukauden viimeinen tilanne jokaisesta kuukaudesta; viimeisin on uusin. */
    long long ids[400]; int n = 0; char prev[8] = "";
    for (JNode *e = d.root->child; e; e = e->next) {
        const char *c = j_str(e, "createdAt"); JNode *id = j_get(e, "id");
        if (parse_iso(c) == NA || !id || id->t != J_NUM || !(id->n > 0 && id->n < 1e15)) continue;
        if (strncmp(prev, c, 7)) { if (n == 400) break; n++; memcpy(prev, c, 7); prev[7] = 0; }
        ids[n - 1] = (long long)id->n;
    }
    j_free(&d);
    if (!n) return 1;

    char name[64], url[160], old[32] = "", cur[32];
    snprintf(cur, sizeof cur, "%lld", ids[n - 1]);
    FILE *f = fopen(cache_path("map.id"), "r");
    if (f) { if (!fgets(old, sizeof old, f)) old[0] = 0; fclose(f); }
    if (strcmp(old, cur) || age("map.json") < 0) {
        dprintf(fd, "P rintamakartta\n");
        snprintf(url, sizeof url, "https://deepstatemap.live/api/history/%s/geojson", cur);
        if (get(url, "map.json", "{")) {
            if ((f = fopen(cache_path("map.id"), "w"))) { fputs(cur, f); fclose(f); }
        } else { bad++; dprintf(fd, "E rintamakartta\n"); }
    }
    for (int i = n - 1; i >= 0; i--) {
        snprintf(name, sizeof name, "areas_%lld.json", ids[i]);
        if (age(name) >= 0) continue;
        dprintf(fd, "P rintaman pinta-alat, %d jäljellä\n", i + 1);
        snprintf(url, sizeof url, "https://deepstatemap.live/api/history/%lld/areas", ids[i]);
        if (!get(url, name, "[")) { dprintf(fd, "E rintaman pinta-alat\n"); return bad + 1; }
        nanosleep(&(struct timespec){0, 150000000}, NULL);      /* ei kuormiteta palvelinta */
    }
    return bad;
}

int update_all(bool force, int fd) {
    int bad = 0, lock = open(cache_path("lock"), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB)) {
        dprintf(fd, "P toinen dcwar päivittää, odotetaan\n");
        while (flock(lock, LOCK_EX) && errno == EINTR) {}
        force = false;
    }
    for (size_t i = 0; i < sizeof SRC / sizeof *SRC; i++) {
        long a = age(SRC[i].name);
        if (!force && a >= 0 && a < SRC[i].ttl) continue;
        dprintf(fd, "P %s\n", SRC[i].label);
        if (!get(SRC[i].url, SRC[i].name, SRC[i].starts)) { bad++; dprintf(fd, "E %s\n", SRC[i].label); }
        if (i == 2) dprintf(fd, "L\n");
    }
    long a = age("oryx.csv");
    if (force || a < 0 || a > 21600) {
        /* Tiedosto on nimetty päivän mukaan, eikä tämän päivän versiota aina vielä ole. */
        dprintf(fd, "P kuvista vahvistetut tappiot\n");
        bool ok = false;
        for (int k = 0; k < 5 && !ok; k++) {
            int y, m, d; char url[200]; day_to_ymd(today() - k, &y, &m, &d);
            snprintf(url, sizeof url, "https://raw.githubusercontent.com/leedrake5/Russia-Ukraine/main/data/byType/%04d-%02d-%02d.csv", y, m, d);
            ok = get(url, "oryx.csv", "\"");
        }
        if (!ok) { bad++; dprintf(fd, "E kuvista vahvistetut tappiot\n"); }
    }
    dprintf(fd, "L\n");
    bad += deepstate(fd);
    dprintf(fd, "L\n");
    if (lock >= 0) close(lock);
    return bad;
}

pid_t update_start(bool force, int *fd) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return -1; }
    if (!pid) {
        setpgid(0, 0);                          /* emo voi lopettaa koko ryhmän */
        int s[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE, SIGWINCH};
        for (size_t i = 0; i < sizeof s / sizeof *s; i++) signal(s[i], SIG_DFL);
        close(p[0]);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        _exit(update_all(force, p[1]) ? 1 : 0);
    }
    setpgid(pid, pid);
    close(p[1]); fcntl(p[0], F_SETFL, O_NONBLOCK);
    *fd = p[0];
    return pid;
}
