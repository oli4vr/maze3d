/* win-ncurses.h — Drop-in X11 ncurses replacement for maze3d WIN_MODE
 *
 * Provides the subset of the ncurses API used by maze3d, backed by
 * X11/Xlib and Xft.  Intended to be included in place of <ncurses.h>
 * when building the X11 binary (maze3dx) with -DWIN_MODE.
 *
 * Not a general-purpose ncurses reimplementation — only the calls
 * actually used by this codebase are stubbed.                        */

#ifndef WIN_NCURSES_H
#define WIN_NCURSES_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xft/Xft.h>

extern int win_font_size;          /* set from --font-size N in maze3dx.c */
extern const char *win_font_name;  /* set from --font  NAME in maze3dx.c */

/* ── Opaque WINDOW type (we only ever use stdscr) ──────────────── */
typedef struct { int dummy; } WINDOW;
extern WINDOW *stdscr;

/* ── Colour / attribute encoding (matches ncurses layout) ──────── */
/* Pair number in bits 8-15, attribute flags in high bits           */
#define COLOR_PAIR(n)   ((n) << 8)
#define A_BOLD          0x01000000
#define A_REVERSE       0x02000000
#define A_ALTCHARSET    0x04000000

/* ── ACS (alternate character set) — mapped to Unicode ────────── */
/* VT100 mapping characters store the index in the lower byte       */
/* and A_ALTCHARSET is set so mvaddch/mvwhline/mvvline know to      */
/* look up the Unicode box-drawing glyph via acs_map().             */
#define ACS_ULCORNER   ('l' | A_ALTCHARSET)
#define ACS_URCORNER   ('k' | A_ALTCHARSET)
#define ACS_LLCORNER   ('m' | A_ALTCHARSET)
#define ACS_LRCORNER   ('j' | A_ALTCHARSET)
#define ACS_HLINE      ('q' | A_ALTCHARSET)
#define ACS_VLINE      ('x' | A_ALTCHARSET)

/* ── Attribute helpers (expanded as direct function calls) ──────── */
/* These let us reuse existing attrset/attron/attroff call sites     */
#define attrset(a)   win_attrset(a)
#define attron(a)    win_attron(a)
#define attroff(a)   win_attroff(a)

/* ── Standard colour constants ──────────────────────────────────── */
enum {
    COLOR_BLACK   = 0,
    COLOR_RED     = 1,
    COLOR_GREEN   = 2,
    COLOR_YELLOW  = 3,
    COLOR_BLUE    = 4,
    COLOR_MAGENTA = 5,
    COLOR_CYAN    = 6,
    COLOR_WHITE   = 7,
};

/* ── Key codes (subset of ncurses KEY_*) ────────────────────────── */
#define ERR         (-1)
#define KEY_UP      0403
#define KEY_DOWN    0402
#define KEY_LEFT    0404
#define KEY_RIGHT   0405
#define KEY_ENTER   0414
#define KEY_BACKSPACE 0407
#define KEY_TAB     0409
#define KEY_F(n)    (0410 + (n))

/* ─── OK/TRUE/FALSE constants ───────────────────────────────────── */
#define OK  0
#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

/* ── Screen dimensions (updated by window resize) ───────────────── */
extern int win_rows, win_cols;
extern int COLORS;

#define getmaxyx(w, r, c)  do { (r) = win_rows; (c) = win_cols; } while (0)

/* ── Window lifecycle ───────────────────────────────────────────── */
int initscr(void);
int endwin(void);

/* ── Colour management ──────────────────────────────────────────── */
int start_color(void);
int use_default_colors(void);
int init_pair(short pair, short fg, short bg);

/* ── Terminal mode stubs ────────────────────────────────────────── */
int curs_set(int visibility);
int noecho(void);
int keypad(WINDOW *win, int bf);
int nodelay(WINDOW *win, int bf);

/* ── Input ──────────────────────────────────────────────────────── */
int getch(void);

/* ── Output ─────────────────────────────────────────────────────── */
int mvaddch(int y, int x, int ch);
int mvaddstr(int y, int x, const char *str);
int mvwhline(WINDOW *win, int y, int x, int ch, int n);
int mvvline(int y, int x, int ch, int n);
int mvprintw(int y, int x, const char *fmt, ...);

/* ── Attribute state ────────────────────────────────────────────── */
void win_attrset(int a);
void win_attron(int a);
void win_attroff(int a);

/* ── Screen refresh / timing ────────────────────────────────────── */
int refresh(void);
int napms(int ms);

#ifdef __cplusplus
}
#endif

#endif /* WIN_NCURSES_H */
