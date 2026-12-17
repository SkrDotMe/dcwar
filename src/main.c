/* dcwar – Venäjän Ukrainaan kohdistaman hyökkäyssodan tilastot päätteessä. */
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

static void say(const char *s) {                /* tulostus ilman ohjausmerkkejä */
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
    if (!D->nday) { fputs("dcwar: dataa ei ole. Tarkista verkkoyhteys ja että curl on asennettu.\n", stderr); return 1; }
    int i = D->nday - 1; const Day *d = &D->day[i];
    printf("Venäjän tappiot %s (sodan %s. päivä), Ukrainan yleisesikunnan ilmoitus\n\n", fdate(d->date), num(d->date - WAR_START + 1));
    pad("", 26, false); pad("päivä", 9, true); pad("ka 30 pv", 10, true); pad("yhteensä", 12, true); putchar('\n');
    for (int c = 0; c < NC; c++) {
        pad(CAT[c], 26, false); pad(numsign(d->inc[c]), 9, true); pad(dec1(avg(D, c, i, 30)), 10, true); pad(num(d->tot[c]), 12, true); putchar('\n');
    }
    putchar('\n');
    if (D->narea) {
        const Area *a = &D->area[D->narea - 1];
        printf("Miehitetty alue: %s km² (%s %%), DeepState %s\n", num(lround(a->after + a->before)), dec1(a->pct), fdate(a->date));
    }
    printf("Siviiliuhrit (YK, %s): %s kuollutta, %s haavoittunutta\n", UN_DATE, num(UN_KILLED), num(UN_INJURED));
    if (D->nnews) puts("\nUusimmat uutiset:");
    for (int k = 0; k < D->nnews && k < 5; k++) { fputs("  - ", stdout); say(D->news[k].title); printf(" (%s)\n", D->news[k].src); }
    return 0;
}
static int csv(const char *unit) {
    static const char *U[NU] = {"paiva","viikko","kuukausi","neljannes","vuosi"};
    static const char *COL[NC] = {"henkilosto","panssarivaunut","panssariajoneuvot","tykisto","dronet","ajoneuvot","raketinheittimet",
        "ilmatorjunta","risteilyohjukset","lentokoneet","helikopterit","erikoiskalusto","maarobotit","alukset","sukellusveneet"};
    int u = 0; while (u < NU && strcmp(U[u], unit)) u++;
    if (u == NU) { fputs("dcwar: tuntematon jakso. Vaihtoehdot: paiva, viikko, kuukausi, neljannes, vuosi\n", stderr); return 2; }
    Period *p; int n = build_periods(D, (Unit)u, &p); if (!n) { fputs("dcwar: dataa ei ole.\n", stderr); free(p); return 1; }
    printf("alku,loppu");
    for (int c = 0; c < NC; c++) printf(",%s", COL[c]);
    puts(",ilmaiskut_laukaistu,ilmaiskut_torjuttu");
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
    puts("Käyttö: dcwar [valinta]\n\n"
         "  (ei valintaa)         selattava näkymä\n"
         "  --tiivistelma         viimeisin tilanne tekstinä (ei vaadi päätettä)\n"
         "  --csv [jakso]         tappiot CSV-muodossa: paiva, viikko, kuukausi, neljannes, vuosi\n"
         "  --paivita             hae tuoreet tiedot ja lopeta (sopii croniin)\n"
         "  --ei-verkkoa          käytä vain jo haettuja tietoja\n"
         "  --ohje, --versio\n\n"
         "Tiedot tallentuvat hakemistoon ~/.cache/dcwar (tai $DCWAR_CACHE).");
}

static pid_t upid = -1; static int ufd = -1; static int uerr; static char uerrs[100];
static void start(bool force) {
    if (upid > 0) return;
    uerr = 0; uerrs[0] = 0;
    upid = update_start(force, &ufd);
    snprintf(v_status, sizeof v_status, upid > 0 ? "tarkistetaan tietoja…" : "päivitys ei käynnistynyt");
}
static void reload(void) { Data *n = data_load(); data_free(D); D = n; }
/* Lukee päivitysprosessin viestit. */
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
            else if (*s == 'P' && s[1]) snprintf(v_status, sizeof v_status, "haetaan: %s", s + 2);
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
        if (uerr > 1) snprintf(v_status, sizeof v_status, "ei saatu: %s ja %d muuta", uerrs, uerr - 1);
        else snprintf(v_status, sizeof v_status, "ei saatu: %s", uerrs);
    }
}
static int tui(bool net) {
    if (!t_init()) { fputs("dcwar: pääte ei vastaa. Käytä ssh:ssa valitsinta -t tai kokeile: dcwar --tiivistelma\n", stderr); return 1; }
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
                if (a == V_REFRESH) { if (net) start(true); else snprintf(v_status, sizeof v_status, "verkko ei käytössä (--ei-verkkoa)"); }
            }
        }
        if (net && upid < 0 && time(NULL) - last > 600) { last = time(NULL); start(false); dirty = true; }
    }
    if (upid > 0) { kill(-upid, SIGTERM); waitpid(upid, NULL, 0); }
    t_end();
    return 0;
}

int main(int argc, char **argv) {
    enum { TUI, SUM, CSV, UPD } mode = TUI; bool net = true; const char *unit = "paiva";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--tiivistelma")) mode = SUM;
        else if (!strcmp(a, "--csv")) { mode = CSV; if (i + 1 < argc && argv[i+1][0] != '-') unit = argv[++i]; }
        else if (!strcmp(a, "--paivita")) mode = UPD;
        else if (!strcmp(a, "--ei-verkkoa")) net = false;
        else if (!strcmp(a, "--ohje") || !strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--versio") || !strcmp(a, "--version")) { puts("dcwar " VERSION); return 0; }
        else { fprintf(stderr, "dcwar: tuntematon valinta. Katso: dcwar --ohje\n"); return 2; }
    }
    if (!cache_init()) { fputs("dcwar: välimuistihakemistoa ei voi luoda\n", stderr); return 1; }
    const char *term = getenv("TERM");
    if (mode == TUI && (!isatty(0) || !isatty(1) || !term || !strcmp(term, "dumb"))) mode = SUM;
    if (mode != TUI && net) {
        int p = isatty(2) ? 2 : -1, bad = 0;
        if (p == 2) fputs("Haetaan tietoja…\n", stderr);
        bad = update_all(mode == UPD, -1);
        if (mode == UPD) { if (bad) fprintf(stderr, "dcwar: %d lähdettä ei päivittynyt\n", bad); return bad ? 1 : 0; }
    }
    D = data_load();
    int rc = mode == SUM ? summary() : mode == CSV ? csv(unit) : tui(net);
    data_free(D);
    return rc;
}
