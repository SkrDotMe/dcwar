/* Terminal: a screen buffer that sends only what changed (fast over SSH). */
#ifndef TERM_H
#define TERM_H
#include <stdbool.h>
#include <stdint.h>

/* Style: foreground, background (0-255 or DEF) and attributes. */
#define DEF 256
#define ST(fg, bg, at) ((uint32_t)(fg) | (uint32_t)(bg) << 9 | (uint32_t)(at) << 18)
enum { BOLD = 1, REV = 2, UNDER = 4 };
/* Colours of the theme; term.c has them for each kind of theme. */
enum { C_DIM = DEF + 1, C_HEAD, C_RED, C_GREEN, C_YEL, C_BLUE, C_SEL_FG, C_SEL_BG,
       C_BAR_FG, C_BAR_BG, C_TITLE, C_NOTE,             /* the bars at the top and bottom */
       C_COL1, C_COL2, C_COL3,                          /* columns: losses, economy, raids */
       C_OTHER, C_YEAR, C_AVG, C_END };                 /* what is drawn over them */
#define S_NORM  ST(DEF, DEF, 0)
#define S_BOLD  ST(DEF, DEF, BOLD)
#define S_DIM   ST(C_DIM, DEF, 0)
#define S_HEAD  ST(C_HEAD, DEF, BOLD)
#define S_RED   ST(C_RED, DEF, 0)
#define S_GREEN ST(C_GREEN, DEF, 0)
#define S_YEL   ST(C_YEL, DEF, 0)
#define S_BLUE  ST(C_BLUE, DEF, 0)
#define S_SEL   ST(C_SEL_FG, C_SEL_BG, BOLD)
#define S_BAR   ST(C_BAR_FG, C_BAR_BG, 0)

enum { K_UP = 1000, K_DOWN, K_LEFT, K_RIGHT, K_PGUP, K_PGDN, K_HOME, K_END,
       K_ESC, K_ENTER, K_TAB, K_BTAB, K_BS, K_F1 };

extern int W, H;
extern volatile int t_resized, t_quit;

struct dk_theme;
void t_theme(const struct dk_theme *t, int bits, bool background);  /* bits: 0, 4, 8 or 24 */
extern bool t_mono;                 /* no colours */
bool t_init(void);
void t_end(void);
void t_size(void);
void t_clear(void);
void t_redraw(void);                /* forget the old content, redraw everything */
bool t_flush(void);                 /* false = connection lost */
int  t_key(void);                   /* 0 = no key, -1 = end of input */

void t_cell(int x, int y, uint32_t st, uint32_t ch);
int  t_put(int x, int y, uint32_t st, const char *s);              /* returns the new x */
int  t_putw(int x, int y, int w, uint32_t st, const char *s);      /* left-aligned, truncated */
void t_putr(int x, int y, int w, uint32_t st, const char *s);      /* right edge at x+w */
void t_fill(int x, int y, int w, uint32_t st, uint32_t ch);
void t_over(int x, int y, uint32_t fg, uint32_t ch);               /* keeps what is behind */
void t_restyle(int x, int y, int w, uint32_t st);                  /* selected row */
#endif
