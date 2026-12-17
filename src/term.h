/* Terminal: a screen buffer that sends only what changed (fast over SSH). */
#ifndef TERM_H
#define TERM_H
#include <stdbool.h>
#include <stdint.h>

/* Style: foreground, background (0-255 or DEF) and attributes. */
#define DEF 256
#define ST(fg, bg, at) ((uint32_t)(fg) | (uint32_t)(bg) << 9 | (uint32_t)(at) << 18)
enum { BOLD = 1, REV = 2, UNDER = 4 };
#define S_NORM  ST(DEF, DEF, 0)
#define S_BOLD  ST(DEF, DEF, BOLD)
#define S_DIM   ST(244, DEF, 0)
#define S_HEAD  ST(33, DEF, BOLD)
#define S_RED   ST(167, DEF, 0)
#define S_GREEN ST(71, DEF, 0)
#define S_YEL   ST(184, DEF, 0)
#define S_BLUE  ST(33, DEF, 0)
#define S_SEL   ST(231, 25, BOLD)
#define S_BAR   ST(231, 24, 0)

enum { K_UP = 1000, K_DOWN, K_LEFT, K_RIGHT, K_PGUP, K_PGDN, K_HOME, K_END,
       K_ESC, K_ENTER, K_TAB, K_BTAB, K_BS };

extern int W, H;
extern volatile int t_resized, t_quit;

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
