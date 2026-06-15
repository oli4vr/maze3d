/* win32-ncurses.h — Drop-in Win32 GDI ncurses replacement for maze3d
 *
 * Provides the subset of the ncurses API used by maze3d, backed by
 * Win32 GDI.  Included in place of <ncurses.h> when building the
 * Windows GUI binary (maze3dx.exe) with -DWIN32_MODE.  No third-party
 * dependencies — uses only gdi32, msimg32, and user32 from Windows.   */

#ifndef WIN32_NCURSES_H
#define WIN32_NCURSES_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

extern int win_font_size;          /* set from --font-size N */
extern const char *win_font_name;  /* set from --font  NAME */

/* ── Opaque WINDOW type ──────────────────────────────────────────── */
typedef struct { int dummy; } WINDOW;
extern WINDOW *stdscr;

/* ── Colour / attribute encoding (matches ncurses layout) ────────── */
#define COLOR_PAIR(n)   ((n) << 8)
#define A_BOLD          0x01000000
#define A_REVERSE       0x02000000
#define A_ALTCHARSET    0x04000000

/* ── ACS mapping characters ──────────────────────────────────────── */
#define ACS_ULCORNER   ('l' | A_ALTCHARSET)
#define ACS_URCORNER   ('k' | A_ALTCHARSET)
#define ACS_LLCORNER   ('m' | A_ALTCHARSET)
#define ACS_LRCORNER   ('j' | A_ALTCHARSET)
#define ACS_HLINE      ('q' | A_ALTCHARSET)
#define ACS_VLINE      ('x' | A_ALTCHARSET)

/* ── Attribute helpers ───────────────────────────────────────────── */
#define attrset(a)   win_attrset(a)
#define attron(a)    win_attron(a)
#define attroff(a)   win_attroff(a)

/* ── Standard colour constants ───────────────────────────────────── */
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

/* ── Key codes ───────────────────────────────────────────────────── */
#define ERR         (-1)
#define KEY_UP      0403
#define KEY_DOWN    0402
#define KEY_LEFT    0404
#define KEY_RIGHT   0405
#define KEY_ENTER   0414
#define KEY_BACKSPACE 0407
#define KEY_TAB     0409
#define KEY_F(n)    (0410 + (n))

/* ─── OK/TRUE/FALSE ──────────────────────────────────────────────── */
#define OK  0
#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

/* ── Screen dimensions (updated by window resize) ────────────────── */
extern int win_rows, win_cols;
extern int COLORS;

#define getmaxyx(w, r, c)  do { (r) = win_rows; (c) = win_cols; } while (0)

/* ── Window lifecycle ────────────────────────────────────────────── */
int initscr(void);
int endwin(void);

/* ── Colour management ───────────────────────────────────────────── */
int start_color(void);
int use_default_colors(void);
int init_pair(short pair, short fg, short bg);

/* ── Terminal mode stubs ─────────────────────────────────────────── */
int curs_set(int visibility);
int noecho(void);
int keypad(WINDOW *win, int bf);
int nodelay(WINDOW *win, int bf);

/* ── Input ───────────────────────────────────────────────────────── */
int getch(void);

/* ── Output ──────────────────────────────────────────────────────── */
int mvaddch(int y, int x, int ch);
int mvaddstr(int y, int x, const char *str);
int mvwhline(WINDOW *win, int y, int x, int ch, int n);
int mvvline(int y, int x, int ch, int n);
int mvprintw(int y, int x, const char *fmt, ...);

/* ── Attribute state ─────────────────────────────────────────────── */
void win_attrset(int a);
void win_attron(int a);
void win_attroff(int a);

/* ── Screen refresh / timing ─────────────────────────────────────── */
int refresh(void);
int napms(int ms);

#ifdef __cplusplus
}
#endif

#endif /* WIN32_NCURSES_H */
