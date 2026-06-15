/* win-ncurses.c — X11/Xft ncurses replacement backend
 *
 * Implements the subset of ncurses that maze3d uses, rendering to an
 * X11 window via Xft (freetype + fontconfig).  Colour pairs are
 * backed by the xterm-256 colour space used by the game's texture
 * pipeline.                                                           */

#include "win-ncurses.h"
#include <locale.h>
#include <unistd.h>
#include <stdarg.h>
#include <X11/extensions/Xrender.h>

/* ── X11 globals ────────────────────────────────────────────────── */
static Display *display   = NULL;
static Window  window     = 0;
static int     screen;
static Visual *visual;
static Colormap cmap;
static GC     gc;
static Pixmap pixmap       = 0;
static XftDraw *xft_draw   = NULL;
static XftFont *font        = NULL;

static int cell_w, cell_h;          /* pixel size of one terminal cell */
static int win_w, win_h;            /* pixel size of the X11 window    */
#define BORDER 2                    /* pixels of padding around cells  */

int win_rows = 25, win_cols = 80;   /* terminal dimensions (cells)    */
int COLORS   = 256;                 /* we advertise 256 colours        */

/* ── Colour pair system ──────────────────────────────────────────── */
/* Each pair (fg, bg) is stored as two XftColor handles.              */
typedef struct {
    XftColor fg;
    XftColor bg;
    int      used;
} WinPair;
static WinPair pairs[512];          /* ncurses typically supports 256 */
static int num_pairs = 0;

/* ── Screen buffer ────────────────────────────────────────────────── */
/* One Cell per character position.  refresh() renders the whole buf.  */
typedef struct {
    char text[8];                   /* UTF-8 sequence + NUL            */
    int  pair;                      /* colour-pair index (-1 = unused) */
    int  attrs;                     /* A_BOLD | A_REVERSE              */
} Cell;
static Cell *screen_buf = NULL;
static int   buf_rows = 0, buf_cols = 0;

/* ── Current attribute state (set via attrset/attron/attroff) ──────── */
static int cur_attrs = 0;           /* full attribute value (colour pair + flags) */

/* ── ACS (Alternate Character Set) lookup ──────────────────────────── */
/* Each VT100 mapping character maps to a Unicode code point.          */
static int acs_map(unsigned char c) {
    switch (c) {
        case 'l': return 0x250C;  /* ┌ upper-left  corner */
        case 'k': return 0x2510;  /* ┐ upper-right corner */
        case 'm': return 0x2514;  /* └ lower-left  corner */
        case 'j': return 0x2518;  /* ┘ lower-right corner */
        case 'q': return 0x2500;  /* ─ horizontal line    */
        case 'x': return 0x2502;  /* │ vertical line      */
        default:  return c;
    }
}

/* unicode_to_utf8: Write the UTF-8 encoding of `code` into `out[8]`. */
static char *unicode_to_utf8(int code, char out[8]) {
    if (code < 0x80) {
        out[0] = (unsigned char)code;
        out[1] = '\0';
    } else if (code < 0x800) {
        out[0] = 0xC0 | (code >> 6);
        out[1] = 0x80 | (code & 0x3F);
        out[2] = '\0';
    } else {
        out[0] = 0xE0 | (code >> 12);
        out[1] = 0x80 | ((code >> 6) & 0x3F);
        out[2] = 0x80 | (code & 0x3F);
        out[3] = '\0';
    }
    return out;
}

/* chtype_to_utf8: Convert a chtype (int) to a UTF-8 string, handling
 * ACS characters via acs_map() when A_ALTCHARSET is set.             */
static const char *chtype_to_utf8(int ch, char out[8]) {
    if (ch & A_ALTCHARSET) {
        int unicode = acs_map((unsigned char)(ch & 0xFF));
        return unicode_to_utf8(unicode, out);
    }
    out[0] = (unsigned char)(ch & 0xFF);
    out[1] = '\0';
    return out;
}

/* ── X11 event state ──────────────────────────────────────────────── */
static Atom wm_delete_window;
static volatile int redraw_requested = 0;

/* ── X11 forward declarations ─────────────────────────────────────── */
static int  xkey_to_ncurses(XKeyEvent *ev);
static void alloc_xft_color(int xterm_idx, XftColor *xc);
static void handle_configure(int width, int height);
static void create_window(void);

/* ═══════════════════════════════════════════════════════════════════
 *                          COLOUR HELPERS
 * ═══════════════════════════════════════════════════════════════════ */

/* xterm_to_rgb: Convert an xterm-256 colour index to 8-bit RGB.     */
static void xterm_to_rgb(int xt, unsigned char *r,
                         unsigned char *g, unsigned char *b) {
    if (xt < 16) {
        static const unsigned char ansi[16][3] = {
            {0,0,0}, {128,0,0}, {0,128,0}, {128,128,0},
            {0,0,128}, {128,0,128}, {0,128,128}, {192,192,192},
            {128,128,128}, {255,0,0}, {0,255,0}, {255,255,0},
            {0,0,255}, {255,0,255}, {0,255,255}, {255,255,255},
        };
        *r = ansi[xt][0]; *g = ansi[xt][1]; *b = ansi[xt][2];
    } else if (xt < 232) {
        int n = xt - 16;
        *r = (n / 36) * 51;
        *g = ((n / 6) % 6) * 51;
        *b = (n % 6) * 51;
    } else {
        int v = (xt - 232) * 11;
        *r = *g = *b = (unsigned char)v;
    }
}

/* alloc_xft_color: Create an XftColor from an xterm-256 index.      */
static void alloc_xft_color(int xterm_idx, XftColor *xc) {
    unsigned char r, g, b;
    xterm_to_rgb(xterm_idx, &r, &g, &b);
    XRenderColor xrc = { (unsigned short)(r * 257),
                         (unsigned short)(g * 257),
                         (unsigned short)(b * 257),
                         65535 };
    XftColorAllocValue(display, visual, cmap, &xrc, xc);
}

/* free_xft_color: Release an XftColor resource.                     */
static void free_xft_color(XftColor *xc) {
    XftColorFree(display, visual, cmap, xc);
}

/* ═══════════════════════════════════════════════════════════════════
 *                          WINDOW MANAGEMENT
 * ═══════════════════════════════════════════════════════════════════ */

static void create_window(void) {
    screen  = DefaultScreen(display);
    visual  = DefaultVisual(display, screen);
    cmap    = DefaultColormap(display, screen);

    /* Font name/size from globals (set via --font / --font-size in maze3dx.c) */
    char fontspec[256];
    int fs = win_font_size;
    if (fs < 6)  fs = 6;
    if (fs > 72) fs = 72;
    if (win_font_name)
        snprintf(fontspec, sizeof(fontspec), "%s:size=%d", win_font_name, fs);
    else
        snprintf(fontspec, sizeof(fontspec), "DejaVu Sans Mono:size=%d", fs);

    font = XftFontOpenName(display, screen, fontspec);
    if (!font) {
        font = XftFontOpenName(display, screen, "monospace:size=12");
    }
    if (!font) {
        fprintf(stderr, "win-ncurses: cannot open any font\n");
        exit(1);
    }

    /* Measure cell dimensions */
    XGlyphInfo ext;
    XftTextExtentsUtf8(display, font, (const FcChar8 *)"M", 1, &ext);
    cell_w = ext.xOff;
    cell_h = font->ascent + font->descent;
    if (cell_w < 1)  cell_w = 1;
    if (cell_h < 1)  cell_h = 1;

    win_cols = 100;
    win_rows = 40;
    win_w = win_cols * cell_w + 2 * BORDER;
    win_h = win_rows * cell_h + 2 * BORDER;

    /* Create the X11 window */
    Window root = RootWindow(display, screen);
    XSetWindowAttributes attrs;
    attrs.background_pixel = BlackPixel(display, screen);
    attrs.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask
                     | StructureNotifyMask | ButtonPressMask;
    window = XCreateWindow(display, root,
                           0, 0, win_w, win_h, 0,
                           DefaultDepth(display, screen),
                           InputOutput, visual,
                           CWBackPixel | CWEventMask, &attrs);

    XStoreName(display, window, "Maze3D");
    XMapWindow(display, window);

    /* Request maximized window via EWMH */
    Atom net_wm_state = XInternAtom(display, "_NET_WM_STATE", False);
    Atom vert = XInternAtom(display, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    Atom horz = XInternAtom(display, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    if (net_wm_state && vert && horz) {
        XEvent e = {0};
        e.type = ClientMessage;
        e.xclient.window = window;
        e.xclient.message_type = net_wm_state;
        e.xclient.format = 32;
        e.xclient.data.l[0] = 1; /* _NET_WM_STATE_ADD */
        e.xclient.data.l[1] = (long)vert;
        e.xclient.data.l[2] = (long)horz;
        XSendEvent(display, RootWindow(display, screen), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &e);
    }

    /* Request focus via EWMH */
    Atom active = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
    if (active) {
        XEvent e = {0};
        e.type = ClientMessage;
        e.xclient.window = window;
        e.xclient.message_type = active;
        e.xclient.format = 32;
        e.xclient.data.l[0] = 1; /* requestor kind: 1 = application */
        e.xclient.data.l[1] = CurrentTime;
        XSendEvent(display, RootWindow(display, screen), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &e);
    }

    /* Handle window close button */
    wm_delete_window = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display, window, &wm_delete_window, 1);

    /* Graphics context */
    gc = XCreateGC(display, window, 0, NULL);

    /* Backing pixmap */
    pixmap = XCreatePixmap(display, window, win_w, win_h,
                           DefaultDepth(display, screen));
    xft_draw = XftDrawCreate(display, pixmap, visual, cmap);

    /* Allocate the initial screen buffer */
    buf_rows = win_rows;
    buf_cols = win_cols;
    screen_buf = calloc(win_rows * win_cols, sizeof(Cell));

    /* Wait for MapNotify so the window is visible before drawing */
    XEvent ev;
    do { XNextEvent(display, &ev); } while (ev.type != MapNotify);
    XPutBackEvent(display, &ev);
}

/* handle_configure: Recalculate cell counts after a window resize.  */
static void handle_configure(int width, int height) {
    if (width < 1 || height < 1) return;
    win_w = width;
    win_h = height;

    int new_cols = (width  - 2 * BORDER) / cell_w;
    int new_rows = (height - 2 * BORDER) / cell_h;
    if (new_cols < 1) new_cols = 1;
    if (new_rows < 1) new_rows = 1;

    /* Reallocate buffer */
    free(screen_buf);
    buf_rows = new_rows;
    buf_cols = new_cols;
    win_rows = new_rows;
    win_cols = new_cols;
    screen_buf = calloc(buf_rows * buf_cols, sizeof(Cell));

    /* Re-create backing pixmap */
    if (pixmap) XFreePixmap(display, pixmap);
    pixmap = XCreatePixmap(display, window, win_w, win_h,
                           DefaultDepth(display, screen));
    if (xft_draw) XftDrawDestroy(xft_draw);
    xft_draw = XftDrawCreate(display, pixmap, visual, cmap);
}

/* ═══════════════════════════════════════════════════════════════════
 *                         NCURSES API
 * ═══════════════════════════════════════════════════════════════════ */

/* ── Lifecycle ──────────────────────────────────────────────────── */

int initscr(void) {
    setlocale(LC_ALL, "");
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "win-ncurses: cannot open X display\n");
        exit(1);
    }
    create_window();
    init_pair(0, 7, 0);   /* default pair (white on black) — needed for A_REVERSE without explicit COLOR_PAIR */
    return 0;
}

int endwin(void) {
    if (!display) return 0;
    free(screen_buf);
    screen_buf = NULL;
    if (xft_draw)  XftDrawDestroy(xft_draw);
    if (font)      XftFontClose(display, font);
    if (pixmap)    XFreePixmap(display, pixmap);
    if (gc)        XFreeGC(display, gc);
    for (int i = 1; i < num_pairs; i++) {
        if (pairs[i].used) {
            free_xft_color(&pairs[i].fg);
            free_xft_color(&pairs[i].bg);
        }
    }
    if (window)    XDestroyWindow(display, window);
    XCloseDisplay(display);
    display = NULL;
    return 0;
}

/* ── Colour ─────────────────────────────────────────────────────── */

int start_color(void)          { return 0; }
int use_default_colors(void)   { return 0; }

int init_pair(short pair, short fg, short bg) {
    if (pair < 0 || pair >= 512) return ERR;
    if (fg < 0) fg = 0;
    if (bg < 0) bg = 0;
    if (fg > 255) fg = 255;
    if (bg > 255) bg = 255;

    if (pairs[pair].used)
        free_xft_color(&pairs[pair].fg);
    if (pairs[pair].used)
        free_xft_color(&pairs[pair].bg);

    alloc_xft_color(fg, &pairs[pair].fg);
    alloc_xft_color(bg, &pairs[pair].bg);
    pairs[pair].used = 1;

    if (pair + 1 > num_pairs) num_pairs = pair + 1;
    return 0;
}

/* ── Terminal mode stubs ────────────────────────────────────────── */

int curs_set(int visibility)   { (void)visibility; return 0; }
int noecho(void)               { return 0; }
int keypad(WINDOW *win, int bf) { (void)win; (void)bf; return 0; }
int nodelay(WINDOW *win, int bf) { (void)win; (void)bf; return 0; }

static WINDOW stdscr_instance;
WINDOW *stdscr = &stdscr_instance;

/* ── Attribute state ────────────────────────────────────────────── */

void win_attrset(int a)  { cur_attrs = a; }
void win_attron(int a)   { cur_attrs |= a; }
void win_attroff(int a)  { cur_attrs &= ~a; }

/* ── Buffer output ──────────────────────────────────────────────── */

/* render_cell_at: Store a UTF-8 character at (y,x) with current attrs. */
static void render_cell_at(int y, int x, const char *utf8) {
    if (y < 0 || y >= buf_rows || x < 0 || x >= buf_cols) return;
    Cell *c = &screen_buf[y * buf_cols + x];
    strncpy(c->text, utf8, sizeof(c->text) - 1);
    c->text[sizeof(c->text) - 1] = '\0';
    c->pair  = (cur_attrs >> 8) & 0xFF;
    c->attrs = cur_attrs & (A_BOLD | A_REVERSE);
}

int mvaddch(int y, int x, int ch) {
    char utf8[8];
    chtype_to_utf8(ch, utf8);
    render_cell_at(y, x, utf8);
    return 0;
}

int mvaddstr(int y, int x, const char *str) {
    const unsigned char *p = (const unsigned char *)str;
    int col = x;
    while (*p) {
        int len;
        if      (*p < 0x80) len = 1;
        else if (*p < 0xC0) len = 1;   /* stray continuation byte */
        else if (*p < 0xE0) len = 2;
        else if (*p < 0xF0) len = 3;
        else                len = 4;
        char utf8[8];
        for (int i = 0; i < len && p[i]; i++) utf8[i] = (char)p[i];
        utf8[len] = '\0';
        render_cell_at(y, col, utf8);
        col++;
        p += len;
    }
    return 0;
}

int mvwhline(WINDOW *win, int y, int x, int ch, int n) {
    (void)win;
    char utf8[8];
    chtype_to_utf8(ch, utf8);
    for (int i = 0; i < n; i++)
        render_cell_at(y, x + i, utf8);
    return 0;
}

int mvvline(int y, int x, int ch, int n) {
    char utf8[8];
    chtype_to_utf8(ch, utf8);
    for (int i = 0; i < n; i++)
        render_cell_at(y + i, x, utf8);
    return 0;
}

int mvprintw(int y, int x, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return mvaddstr(y, x, buf);
}

/* ═══════════════════════════════════════════════════════════════════
 *                          REFRESH (RENDER)
 * ═══════════════════════════════════════════════════════════════════ */

int refresh(void) {
    if (!display || !xft_draw || !screen_buf) return 0;

    Picture pic = XftDrawPicture(xft_draw);
    if (pic == None) return 0;

    int y_off = BORDER;
    int x_off = BORDER;

    /* Clear pixmap via XRender (PictOpSrc = opaque overwrite) — MUST
     * use XRender for all drawing since the Picture cache does not see
     * core X11 (XFillRectangle) writes.                               */
    {
        XRenderColor black = { 0, 0, 0, 65535 };
        XRenderFillRectangle(display, PictOpSrc, pic, &black,
                             0, 0, win_w, win_h);
    }

    /* Pass 1: backgrounds — extend 1 px in all directions to kill
     * seams.  Uses PictOpOver (alpha=65535 = fully opaque) so that
     * later alpha-blended shade chars in pass 2 see correct bg.       */
    for (int row = 0; row < buf_rows; row++) {
        for (int col = 0; col < buf_cols; col++) {
            Cell *c = &screen_buf[row * buf_cols + col];
            if (c->pair < 0 || !pairs[c->pair].used) continue;

            int px = x_off + col * cell_w;
            int py = y_off + row * cell_h;

            XftColor bg = pairs[c->pair].bg;
            if (c->attrs & A_REVERSE) bg = pairs[c->pair].fg;

            XRenderColor xrc = bg.color;
            xrc.alpha = 65535;
            XRenderFillRectangle(display, PictOpOver, pic,
                                 &xrc, px - 1, py - 1,
                                 cell_w + 2, cell_h + 2);
        }
    }

    /* Pass 2: text on top — all XRender-based so shading works right */
    for (int row = 0; row < buf_rows; row++) {
        for (int col = 0; col < buf_cols; col++) {
            Cell *c = &screen_buf[row * buf_cols + col];
            if (c->pair < 0 || !pairs[c->pair].used) continue;
            if (c->text[0] == '\0') continue;

            int px = x_off + col * cell_w;
            int py = y_off + row * cell_h;

            XftColor fg = pairs[c->pair].fg;
            if (c->attrs & A_REVERSE) fg = pairs[c->pair].bg;

            /* Block/shade U+2588,U+2593,U+2592,U+2591 — render with
             * XRenderFillRectangle + per-character alpha so the distance
             * dimming effect is preserved while eliminating AA edge gaps
             * that create a visible grid in the 3D viewport.          */
            int use_xr = 0;
            unsigned short xr_alpha = 0;
            if ((unsigned char)c->text[0] == 0xE2 &&
                (unsigned char)c->text[1] == 0x96 &&
                c->text[3] == '\0') {
                switch ((unsigned char)c->text[2]) {
                    case 0x88: xr_alpha = 65535; use_xr = 1; break; /* █ */
                    case 0x93: xr_alpha = 49152; use_xr = 1; break; /* ▓ */
                    case 0x92: xr_alpha = 32768; use_xr = 1; break; /* ▒ */
                    case 0x91: xr_alpha = 16384; use_xr = 1; break; /* ░ */
                }
            }
            if (use_xr) {
                XRenderColor xrc = fg.color;
                xrc.alpha = xr_alpha;
                XRenderFillRectangle(display, PictOpOver, pic,
                                     &xrc, px, py, cell_w, cell_h);
            } else {
                int text_y = py + font->ascent;
                XftDrawStringUtf8(xft_draw, &fg, font, px, text_y,
                                  (const FcChar8 *)c->text,
                                  strlen(c->text));
            }
        }
    }

    /* Copy pixmap to window */
    XCopyArea(display, pixmap, window, gc, 0, 0, win_w, win_h, 0, 0);
    XFlush(display);
    return 0;
}

int napms(int ms) {
    usleep(ms * 1000);
    return 0;
}

/* ═══════════════════════════════════════════════════════════════════
 *                           INPUT
 * ═══════════════════════════════════════════════════════════════════ */

/* xkey_to_ncurses: Convert an X11 KeyPress event to a ncurses KEY_*.
 * Returns the ASCII value or a KEY_* constant.                      */
static int xkey_to_ncurses(XKeyEvent *ev) {
    KeySym ks = XLookupKeysym(ev, 0);
    /* ASCII letters / digits / punctuation */
    if (ks >= XK_space && ks <= XK_asciitilde)
        return (int)(ks & 0xFF);

    switch (ks) {
        case XK_Return:     case XK_KP_Enter:   return KEY_ENTER;
        case XK_Tab:                            return '\t';
        case XK_BackSpace:                      return KEY_BACKSPACE;
        case XK_Escape:                         return 27;
        case XK_Up:         case XK_KP_Up:      return KEY_UP;
        case XK_Down:       case XK_KP_Down:    return KEY_DOWN;
        case XK_Left:       case XK_KP_Left:    return KEY_LEFT;
        case XK_Right:      case XK_KP_Right:   return KEY_RIGHT;
        case XK_F1:                             return KEY_F(1);
        case XK_F2:                             return KEY_F(2);
        case XK_F3:                             return KEY_F(3);
        case XK_F4:                             return KEY_F(4);
        case XK_F5:                             return KEY_F(5);
        case XK_F6:                             return KEY_F(6);
        case XK_F7:                             return KEY_F(7);
        case XK_F8:                             return KEY_F(8);
        case XK_F9:                             return KEY_F(9);
        case XK_F10:                            return KEY_F(10);
        case XK_F11:                            return KEY_F(11);
        case XK_F12:                            return KEY_F(12);
        default: break;
    }
    return ERR;
}

int getch(void) {
    if (!display) return ERR;
    XEvent ev;
    while (XPending(display) > 0) {
        XNextEvent(display, &ev);
        switch (ev.type) {
            case KeyPress: {
                int code = xkey_to_ncurses(&ev.xkey);
                if (code != ERR) return code;
                break;
            }
            case Expose:
                if (ev.xexpose.count == 0) redraw_requested = 1;
                break;
            case ConfigureNotify:
                handle_configure(ev.xconfigure.width,
                                 ev.xconfigure.height);
                redraw_requested = 1;
                break;
            case ClientMessage:
                if (ev.xclient.data.l[0] == (long)wm_delete_window) {
                    extern volatile int running;
                    running = 0;
                }
                break;
            default: break;
        }
    }
    return ERR;
}
