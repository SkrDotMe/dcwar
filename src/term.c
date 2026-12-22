#define _GNU_SOURCE
#include "term.h"
#include "util.h"
#define DCKIT_IMPLEMENTATION
#include "dckit.h"
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

typedef struct { uint32_t ch, st; } Cell;
static Cell *cur, *old;
static struct termios saved;
static bool active;
bool t_mono;
int W = 80, H = 24;
volatile int t_resized, t_quit;

static void on_sig(int s) { if (s == SIGWINCH) t_resized = 1; else t_quit = 1; }

void t_size(void) {
    struct winsize w; t_resized = 0;
    if (!ioctl(1, TIOCGWINSZ, &w) && w.ws_col && w.ws_row) { W = w.ws_col; H = w.ws_row; }
    if (W > 500) W = 500;
    if (H > 200) H = 200;
    free(cur); free(old);
    cur = xcalloc((size_t)(W * H), sizeof *cur); old = xcalloc((size_t)(W * H), sizeof *old);
    t_clear();
}
static bool out(const char *b, size_t n) {
    while (n) {
        ssize_t r = write(1, b, n);
        if (r < 0) { if (errno == EINTR) continue; return false; }
        b += r; n -= (size_t)r;
    }
    return true;
}
bool t_init(void) {
    if (tcgetattr(0, &saved)) return false;
    struct termios t = saved; cfmakeraw(&t); t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on_sig;
    sigaction(SIGWINCH, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (tcsetattr(0, TCSAFLUSH, &t)) return false;
    active = true; atexit(t_end);
    t_size();
    return out("\x1b[?1049h\x1b[?25l\x1b[2J", 18);
}
void t_end(void) {
    if (!active) return;
    active = false;
    out("\x1b[0m\x1b[?25h\x1b[?1049l", 18);
    tcsetattr(0, TCSAFLUSH, &saved);
}
void t_clear(void) { for (int i = 0; i < W * H; i++) cur[i] = (Cell){' ', S_NORM}; }
void t_redraw(void) { memset(old, 0, (size_t)(W * H) * sizeof *old); }

/* The colours from C_DIM on: SGR parameters for text and for background. Those below
 * DEF, which the map uses, are the same in every theme. */
static char look[C_END - DEF][2][24];
void t_theme(const struct dk_theme *t, int bits, bool background) {
    enum { N = C_END - C_DIM };
    static const short own[N] = {244, 33, 167, 71, 184, 33, 231, 25, 231, 24, 226, 252, 33, 71, 167, 213, 214, 231};
    static const short term[N] = {8, 6, 1, 2, 3, 6, 15, 4, 15, 4, 11, 7, 12, 2, 1, 13, 14, 15};
    static const uint8_t role[N] = {DK_DIM, DK_ACCENT, DK_BAD, DK_GOOD, DK_WARN, DK_ACCENT, DK_SEL_FG, DK_SEL_BG, DK_TEXT, DK_PANEL,
                                    DK_ACCENT, DK_DIM, DK_S3, DK_GOOD, DK_BAD, DK_S4, DK_S6, DK_BRIGHT};
    t_mono = !bits; memset(look, 0, sizeof look);
    bool plain = t->kind == DK_DEFAULT, pal = !plain && (t->kind == DK_TERMINAL || bits < 8);
    for (int i = 0; i < N; i++) for (int bg = 0; bg < 2; bg++) {
        char *o = look[i + 1][bg]; size_t z = sizeof look[0][0]; int c = i + C_DIM;
        if (plain) { snprintf(o, z, "%d;5;%d", bg ? 48 : 38, own[i]); continue; }
        if (pal) { snprintf(o, z, "%d", (bg ? 40 : 30) + term[i] + (term[i] > 7 ? 52 : 0)); continue; }
        uint32_t v = t->c[role[i]];
        if (c >= C_COL1 && c <= C_COL3) v = dk_mix(v, t->c[DK_BG], 0.5);        /* so that the chosen one stands out */
        if (t->kind == DK_LIGHT && (c == C_OTHER || c == C_YEAR)) v = dk_mix(v, t->c[DK_BRIGHT], 0.3);
        if (c != C_BAR_BG || background) dk_sgr(o, z, v, bg, bits);
    }
    if (!plain && !pal) {
        dk_sgr(look[0][0], sizeof look[0][0], t->c[DK_TEXT], 0, bits);
        if (background) dk_sgr(look[0][1], sizeof look[0][1], t->c[DK_BG], 1, bits);
    }
    if (old) t_redraw();
}
static size_t color(char *b, int c, int bg) {
    if (c < DEF) return (size_t)sprintf(b, "\x1b[%d;5;%dm", bg ? 48 : 38, c);
    const char *s = look[c - DEF][bg];
    return *s ? (size_t)sprintf(b, "\x1b[%sm", s) : 0;
}
static size_t sgr(char *b, uint32_t st) {
    int fg = st & 511, bg = st >> 9 & 511, at = st >> 18; size_t n = 0;
    n += (size_t)sprintf(b + n, "\x1b[0");
    if (at & BOLD) n += (size_t)sprintf(b + n, ";1");
    if (at & UNDER) n += (size_t)sprintf(b + n, ";4");
    if ((at & REV) || (t_mono && bg != DEF)) n += (size_t)sprintf(b + n, ";7");
    b[n++] = 'm';
    /* Two sequences, because tmux passes over those longer than 64 bytes. */
    if (!t_mono) { n += color(b + n, fg, 0); n += color(b + n, bg, 1); }
    return n;
}
bool t_flush(void) {
    static char *b; static size_t cap;
    size_t need = (size_t)(W * H) * 96 + 96, n = 0;
    if (cap < need) { b = xrealloc(b, need); cap = need; }
    uint32_t st = UINT32_MAX; int px = -1, py = -1;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        Cell *c = &cur[y * W + x], *o = &old[y * W + x];
        if (c->ch == o->ch && c->st == o->st) continue;
        if (px != x || py != y) n += (size_t)sprintf(b + n, "\x1b[%d;%dH", y + 1, x + 1);
        if (c->st != st) { n += sgr(b + n, c->st); st = c->st; }
        n += (size_t)u_put(c->ch, b + n);
        *o = *c; px = x + 1; py = y;
        if (px == W) px = -1;       /* wrap state differs between terminals */
    }
    if (n) n += (size_t)sprintf(b + n, "\x1b[0m");
    return out(b, n);
}

void t_cell(int x, int y, uint32_t st, uint32_t ch) {
    if (x >= 0 && x < W && y >= 0 && y < H) cur[y * W + x] = (Cell){ch, st};
}
int t_put(int x, int y, uint32_t st, const char *s) {
    uint32_t c; while (x < W && (c = u_next(&s))) t_cell(x++, y, st, c);
    return x;
}
int t_putw(int x, int y, int w, uint32_t st, const char *s) {
    if (w <= 0) return x;
    bool cut = u_len(s) > w; uint32_t c; int i = 0;
    while (i < w - (cut ? 1 : 0) && (c = u_next(&s))) t_cell(x + i++, y, st, c);
    if (cut) t_cell(x + i++, y, st, 0x2026);
    while (i < w) t_cell(x + i++, y, st, ' ');
    return x + w;
}
void t_putr(int x, int y, int w, uint32_t st, const char *s) {
    int n = u_len(s); if (n > w) { t_putw(x, y, w, st, s); return; }
    t_fill(x, y, w - n, st, ' ');
    t_put(x + w - n, y, st, s);
}
void t_fill(int x, int y, int w, uint32_t st, uint32_t ch) { for (int i = 0; i < w; i++) t_cell(x + i, y, st, ch); }
void t_over(int x, int y, uint32_t fg, uint32_t ch) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    Cell *c = &cur[y * W + x];
    uint32_t bg = c->ch == 0x2588 ? c->st & 511 : c->st >> 9 & 511;     /* a full block acts as a background */
    *c = (Cell){ch, ST(fg, bg, BOLD)};
}
void t_restyle(int x, int y, int w, uint32_t st) {
    for (int i = x; i < x + w; i++) if (i >= 0 && i < W && y >= 0 && y < H) cur[y * W + i].st = st;
}

/* --- keys --- */
static unsigned char kb[256]; static int kn, kp;
static int byte(int wait_ms) {
    if (kp < kn) return kb[kp++];
    struct pollfd p = {0, POLLIN, 0};
    int r = poll(&p, 1, wait_ms);
    if (r <= 0) return -2;
    ssize_t n = read(0, kb, sizeof kb);
    if (n <= 0) return n < 0 && (errno == EINTR || errno == EAGAIN) ? -2 : -1;
    kn = (int)n; kp = 1;
    return kb[0];
}
int t_key(void) {
    int c = byte(0);
    if (c == -2) return 0;
    if (c == -1) return -1;
    if (c == '\r' || c == '\n') return K_ENTER;
    if (c == '\t') return K_TAB;
    if (c == 127 || c == 8) return K_BS;
    if (c == 3) return 'q';
    if (c == 12) { t_redraw(); return K_HOME + 100; }   /* Ctrl-L: redraw */
    if (c != 27) return c;
    /* A slow connection can split the sequence, so wait briefly for the rest. */
    c = byte(120);
    if (c < 0) return K_ESC;
    if (c != '[' && c != 'O') return K_ESC;
    int par = 0, f;
    while ((f = byte(120)) >= 0 && f < 0x40) {
        if (f >= '0' && f <= '9') { if (par < 1000) par = par * 10 + f - '0'; }
        else if (f == ';') { while ((f = byte(120)) >= 0 && f < 0x40) {} break; }
    }
    switch (f) {
    case 'A': return K_UP;    case 'B': return K_DOWN;
    case 'C': return K_RIGHT; case 'D': return K_LEFT;
    case 'H': return K_HOME;  case 'F': return K_END;
    case 'Z': return K_BTAB;  case 'P': return K_F1;
    case '~': switch (par) {
        case 1: case 7: return K_HOME; case 4: case 8: return K_END;
        case 5: return K_PGUP; case 6: return K_PGDN; case 11: return K_F1; }
    }
    return K_HOME + 100;                                /* unknown: ignored */
}
