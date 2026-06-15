/* win32-ncurses.c — Win32 GDI ncurses replacement for maze3d WIN32_MODE
 *
 * Backs the ncurses-like API used by maze3d entirely with Win32 GDI.
 * Renders into an off-screen bitmap (double-buffered), then BitBlt's
 * to the window.  Shade characters (U+2591–U+2593) use AlphaBlend from
 * msimg32.dll (present on every Windows version since Win2K).  Block
 * character (U+2588) is drawn as a filled rectangle.  All other text
 * goes through ExtTextOutW.                                          */

#define _WIN32_WINNT 0x0601   /* Windows 7 — exposes AlphaBlend etc.  */
#define WINVER       0x0601
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wingdi.h>
#include <locale.h>

#include "win32-ncurses.h"

/* ═══════════════════════════════════════════════════════════════════
 *                          TYPES / GLOBALS
 * ═══════════════════════════════════════════════════════════════════ */

#define BORDER  1
#define MAX_PAIRS  512

typedef struct {
    COLORREF fg_color;
    COLORREF bg_color;
    int      used;
} WinPair;

static WinPair pairs[MAX_PAIRS];
static int     num_pairs = 0;

typedef struct {
    char text[8];
    int  pair;
    int  attrs;
} Cell;

static Cell  *screen_buf = NULL;
static int    buf_rows = 0, buf_cols = 0;
static int    cur_attrs = 0;

/* ── Window / GDI handles ────────────────────────────────────────── */
static HWND    hwnd       = NULL;
static HDC     back_dc    = NULL;   /* off-screen memory DC           */
static HBITMAP back_bmp   = NULL;   /* off-screen bitmap              */
static HDC     shade_dc   = NULL;   /* mem DC for AlphaBlend of shades*/
static HBITMAP shade_bmp  = NULL;   /* temp bitmap for shade render   */
static HFONT   font       = NULL;
static int     cell_w     = 8;
static int     cell_h     = 16;
static int     font_ascent = 12;

/* ── Externally visible dimensions (read by getmaxyx, game code)    */
int win_cols = 100;
int win_rows = 40;

static int win_w, win_h;            /* client area in pixels          */

int COLORS = 256;

/* ═══════════════════════════════════════════════════════════════════
 *                      FORWARD DECLARATIONS
 * ═══════════════════════════════════════════════════════════════════ */

static LRESULT CALLBACK wnd_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp);
static void     resize_backing(int w, int h);
static void     destroy_backing(void);
static COLORREF xterm_to_colorref(int xt);
static int      map_vk(WPARAM vk);
static void     set_cell(int y, int x, const char *utf8);

static int acs_map(unsigned char c) {
    switch (c) {
        case 'l': return 0x250C;
        case 'k': return 0x2510;
        case 'm': return 0x2514;
        case 'j': return 0x2518;
        case 'q': return 0x2500;
        case 'x': return 0x2502;
        default:  return c;
    }
}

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

static const char *chtype_to_utf8(int ch, char out[8]) {
    if (ch & A_ALTCHARSET) {
        int unicode = acs_map((unsigned char)(ch & 0xFF));
        return unicode_to_utf8(unicode, out);
    }
    out[0] = (unsigned char)(ch & 0xFF);
    out[1] = '\0';
    return out;
}

/* ═══════════════════════════════════════════════════════════════════
 *                          COLOUR HELPERS
 * ═══════════════════════════════════════════════════════════════════ */

static COLORREF xterm_to_colorref(int xt) {
    unsigned char r, g, b;
    if (xt < 16) {
        static const unsigned char ansi[16][3] = {
            {0,0,0}, {128,0,0}, {0,128,0}, {128,128,0},
            {0,0,128}, {128,0,128}, {0,128,128}, {192,192,192},
            {128,128,128}, {255,0,0}, {0,255,0}, {255,255,0},
            {0,0,255}, {255,0,255}, {0,255,255}, {255,255,255},
        };
        r = ansi[xt][0]; g = ansi[xt][1]; b = ansi[xt][2];
    } else if (xt < 232) {
        int n = xt - 16;
        r = (n / 36) * 51;
        g = ((n / 6) % 6) * 51;
        b = (n % 6) * 51;
    } else {
        unsigned char v = (xt - 232) * 11;
        r = g = b = v;
    }
    return RGB(r, g, b);
}

/* ═══════════════════════════════════════════════════════════════════
 *                      WINDOW MANAGEMENT
 * ═══════════════════════════════════════════════════════════════════ */

static void create_font(void) {
    int fs = win_font_size;
    if (fs < 6)  fs = 6;
    if (fs > 72) fs = 72;

    const char *name = win_font_name;
    if (!name || !*name) name = "Consolas";

    wchar_t wname[128];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 128);

    HDC dc = GetDC(NULL);
    int height = -MulDiv(fs, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(NULL, dc);

    if (font) DeleteObject(font);
    font = CreateFontW(height, 0, 0, 0, FW_DONTCARE, FALSE, FALSE, FALSE,
                        ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                        FIXED_PITCH | FF_MODERN, wname);
    if (!font) {
        font = CreateFontW(height, 0, 0, 0, FW_DONTCARE, FALSE, FALSE, FALSE,
                            ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            FIXED_PITCH | FF_MODERN, L"Courier New");
    }
}

static void create_shade_dc(void) {
    /* Create a temporary DC + bitmap for AlphaBlending shade chars.
     * This is created once and reused across all shade cell renders.  */
    if (shade_dc)  DeleteDC(shade_dc);
    if (shade_bmp) DeleteObject(shade_bmp);
    shade_dc  = CreateCompatibleDC(back_dc ? back_dc : GetDC(NULL));
    shade_bmp = CreateCompatibleBitmap(shade_dc, cell_w, cell_h);
    SelectObject(shade_dc, shade_bmp);
}

static void create_window(void) {
    HINSTANCE inst = GetModuleHandleW(NULL);

    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"Maze3D";
    RegisterClassExW(&wc);

    create_font();

    /* Measure font using a temporary DC */
    HDC tmp_dc = GetDC(NULL);
    if (font) {
        HGDIOBJ old = SelectObject(tmp_dc, font);
        TEXTMETRICW tm;
        GetTextMetricsW(tmp_dc, &tm);
        cell_w      = tm.tmAveCharWidth;
        cell_h      = tm.tmHeight;
        font_ascent = tm.tmAscent;
        SelectObject(tmp_dc, old);
    }
    ReleaseDC(NULL, tmp_dc);
    if (cell_w < 1) cell_w = 1;
    if (cell_h < 1) cell_h = 1;

    win_w = win_cols * cell_w + 2 * BORDER;
    win_h = win_rows * cell_h + 2 * BORDER;

    RECT r = {0, 0, win_w, win_h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);

    hwnd = CreateWindowExW(0, L"Maze3D", L"Maze3D",
                            WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top,
                            NULL, NULL, inst, NULL);

    /* Create backing DC + bitmap */
    HDC dc = GetDC(hwnd);
    back_dc = CreateCompatibleDC(dc);
    back_bmp = CreateCompatibleBitmap(dc, win_w, win_h);
    SelectObject(back_dc, back_bmp);
    if (font) SelectObject(back_dc, font);
    SelectObject(back_dc, GetStockObject(DC_PEN));
    SelectObject(back_dc, GetStockObject(DC_BRUSH));

    create_shade_dc();

    ReleaseDC(hwnd, dc);

    /* Allocate screen buffer */
    buf_rows = win_rows;
    buf_cols = win_cols;
    screen_buf = calloc(buf_rows * buf_cols, sizeof(Cell));

    ShowWindow(hwnd, SW_SHOW);
    ShowWindow(hwnd, SW_MAXIMIZE);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}

static void destroy_window(void) {
    if (!hwnd) return;
    destroy_backing();
    if (shade_dc)  { DeleteDC(shade_dc);   shade_dc  = NULL; }
    if (shade_bmp) { DeleteObject(shade_bmp); shade_bmp = NULL; }
    if (font)      { DeleteObject(font);   font      = NULL; }
    DestroyWindow(hwnd);
    hwnd = NULL;
}

static void destroy_backing(void) {
    if (back_dc) {
        SelectObject(back_dc, GetStockObject(DEFAULT_GUI_FONT));
        DeleteObject(back_bmp);
        DeleteDC(back_dc);
        back_dc  = NULL;
        back_bmp = NULL;
    }
}

static void resize_backing(int w, int h) {
    if (w < 10) w = 10;
    if (h < 10) h = 10;
    win_w = w;
    win_h = h;

    int new_cols = (w - 2 * BORDER) / cell_w;
    int new_rows = (h - 2 * BORDER) / cell_h;
    if (new_cols < 1) new_cols = 1;
    if (new_rows < 1) new_rows = 1;

    win_cols = new_cols;
    win_rows = new_rows;

    HDC dc = GetDC(hwnd);
    destroy_backing();
    back_dc = CreateCompatibleDC(dc);
    back_bmp = CreateCompatibleBitmap(dc, win_w, win_h);
    SelectObject(back_dc, back_bmp);
    if (font) SelectObject(back_dc, font);
    SelectObject(back_dc, GetStockObject(DC_PEN));
    SelectObject(back_dc, GetStockObject(DC_BRUSH));

    create_shade_dc();
    ReleaseDC(hwnd, dc);

    free(screen_buf);
    buf_rows = win_rows;
    buf_cols = win_cols;
    screen_buf = calloc(buf_rows * buf_cols, sizeof(Cell));
}

/* ═══════════════════════════════════════════════════════════════════
 *                         WINDOW PROCEDURE
 * ═══════════════════════════════════════════════════════════════════ */

static int last_key = ERR;

static LRESULT CALLBACK wnd_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            DestroyWindow(hw);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        case WM_SIZE:
            if (back_dc && wp != SIZE_MINIMIZED) {
                int w = LOWORD(lp);
                int h = HIWORD(lp);
                if (w > 0 && h > 0)
                    resize_backing(w, h);
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC paint_dc = BeginPaint(hw, &ps);
            if (back_bmp) {
                HDC tmp = CreateCompatibleDC(paint_dc);
                SelectObject(tmp, back_bmp);
                BitBlt(paint_dc, ps.rcPaint.left, ps.rcPaint.top,
                       ps.rcPaint.right - ps.rcPaint.left,
                       ps.rcPaint.bottom - ps.rcPaint.top,
                       tmp, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
                DeleteDC(tmp);
            }
            EndPaint(hw, &ps);
            return 0;
        }

        case WM_KEYDOWN:
            /* Store mapped key code (not raw VK) */
            last_key = map_vk(wp);
            return 0;

        default:
            return DefWindowProcW(hw, msg, wp, lp);
    }
}

/* ═══════════════════════════════════════════════════════════════════
 *                         NCURSES API
 * ═══════════════════════════════════════════════════════════════════ */

/* ── Lifecycle ───────────────────────────────────────────────────── */

static WINDOW stdscr_instance;
WINDOW *stdscr = &stdscr_instance;

int initscr(void) {
    setlocale(LC_ALL, "");
    create_window();
    if (!hwnd) return ERR;
    init_pair(0, 7, 0);
    return 0;
}

int endwin(void) {
    free(screen_buf);
    screen_buf = NULL;
    destroy_window();
    return 0;
}

/* ── Colour ──────────────────────────────────────────────────────── */

int start_color(void)          { return 0; }
int use_default_colors(void)   { return 0; }

int init_pair(short pair, short fg, short bg) {
    if (pair < 0 || pair >= MAX_PAIRS) return ERR;
    pairs[pair].fg_color = xterm_to_colorref(fg);
    pairs[pair].bg_color = xterm_to_colorref(bg);
    pairs[pair].used     = 1;
    if (pair >= num_pairs) num_pairs = pair + 1;
    return 0;
}

/* ── Terminal mode stubs ────────────────────────────────────────── */

int curs_set(int v)                { (void)v; return 0; }
int noecho(void)                   { return 0; }
int keypad(WINDOW *w, int b)       { (void)w; (void)b; return 0; }
int nodelay(WINDOW *w, int b)      { (void)w; (void)b; return 0; }

/* ── Attribute state ─────────────────────────────────────────────── */

void win_attrset(int a)  { cur_attrs = a; }
void win_attron(int a)   { cur_attrs |= a; }
void win_attroff(int a)  { cur_attrs &= ~a; }

/* ── Buffer output ───────────────────────────────────────────────── */

static void set_cell(int y, int x, const char *utf8) {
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
    set_cell(y, x, utf8);
    return 0;
}

int mvaddstr(int y, int x, const char *str) {
    const unsigned char *p = (const unsigned char *)str;
    int col = x;
    while (*p) {
        int len;
        if      (*p < 0x80) len = 1;
        else if (*p < 0xC0) len = 1;
        else if (*p < 0xE0) len = 2;
        else if (*p < 0xF0) len = 3;
        else                len = 4;
        char utf8[8];
        for (int i = 0; i < len && p[i]; i++) utf8[i] = (char)p[i];
        utf8[len] = '\0';
        set_cell(y, col, utf8);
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
        set_cell(y, x + i, utf8);
    return 0;
}

int mvvline(int y, int x, int ch, int n) {
    char utf8[8];
    chtype_to_utf8(ch, utf8);
    for (int i = 0; i < n; i++)
        set_cell(y + i, x, utf8);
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

static int utf8_to_wchar(const char *utf8, wchar_t *out) {
    const unsigned char *p = (const unsigned char *)utf8;
    if (!p[0]) { *out = 0; return 0; }
    if (p[0] < 0x80)       { *out = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *out = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        return 1;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *out = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return 1;
    }
    *out = p[0];
    return 1;
}

static int is_shade_char(const char *text, unsigned char *alpha_out) {
    if ((unsigned char)text[0] != 0xE2) return 0;
    if ((unsigned char)text[1] != 0x96) return 0;
    if (text[3] != '\0') return 0;
    switch ((unsigned char)text[2]) {
        case 0x88: *alpha_out = 255; return 1;
        case 0x93: *alpha_out = 191; return 1;
        case 0x92: *alpha_out = 128; return 1;
        case 0x91: *alpha_out =  64; return 1;
        default:   return 0;
    }
}

int refresh(void) {
    if (!hwnd || !screen_buf || !back_dc) return 0;

    int y_off = BORDER;
    int x_off = BORDER;

    /* Clear backing bitmap */
    {
        RECT r = {0, 0, win_w, win_h};
        FillRect(back_dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    }

    /* Pass 1: backgrounds — extend 1 px to kill seams */
    for (int row = 0; row < buf_rows; row++) {
        for (int col = 0; col < buf_cols; col++) {
            Cell *c = &screen_buf[row * buf_cols + col];
            if (c->pair < 0 || !pairs[c->pair].used) continue;

            int px = x_off + col * cell_w;
            int py = y_off + row * cell_h;

            COLORREF bg = pairs[c->pair].bg_color;
            if (c->attrs & A_REVERSE) bg = pairs[c->pair].fg_color;

            RECT r = {px - 1, py - 1, px + cell_w + 1, py + cell_h + 1};
            HBRUSH br = CreateSolidBrush(bg);
            FillRect(back_dc, &r, br);
            DeleteObject(br);
        }
    }

    /* Pass 2: text / shade chars on top */
    for (int row = 0; row < buf_rows; row++) {
        for (int col = 0; col < buf_cols; col++) {
            Cell *c = &screen_buf[row * buf_cols + col];
            if (c->pair < 0 || !pairs[c->pair].used) continue;
            if (c->text[0] == '\0') continue;

            int px = x_off + col * cell_w;
            int py = y_off + row * cell_h;

            COLORREF fg = pairs[c->pair].fg_color;
            if (c->attrs & A_REVERSE) fg = pairs[c->pair].bg_color;

            unsigned char alpha;
            if (is_shade_char(c->text, &alpha)) {
                if (alpha == 255) {
                    /* FULL_BLOCK — solid rectangle */
                    RECT r = {px, py, px + cell_w, py + cell_h};
                    HBRUSH br = CreateSolidBrush(fg);
                    FillRect(back_dc, &r, br);
                    DeleteObject(br);
                } else {
                    /* Shade char — fill temp bitmap then AlphaBlend */
                    HBRUSH br = CreateSolidBrush(fg);
                    RECT r = {0, 0, cell_w, cell_h};
                    FillRect(shade_dc, &r, br);
                    DeleteObject(br);

                    BLENDFUNCTION blend = {
                        .BlendOp             = AC_SRC_OVER,
                        .BlendFlags          = 0,
                        .SourceConstantAlpha = alpha,
                        .AlphaFormat         = 0,
                    };
                    AlphaBlend(back_dc, px, py, cell_w, cell_h,
                               shade_dc, 0, 0, cell_w, cell_h, blend);
                }
            } else {
                /* Regular text */
                wchar_t wch;
                utf8_to_wchar(c->text, &wch);
                if (wch) {
                    SetBkMode(back_dc, TRANSPARENT);
                    SetTextColor(back_dc, fg);
                    ExtTextOutW(back_dc, px, py + font_ascent,
                                ETO_CLIPPED, NULL, &wch, 1, NULL);
                }
            }
        }
    }

    /* Blit to window */
    HDC dc = GetDC(hwnd);
    if (dc) {
        BitBlt(dc, 0, 0, win_w, win_h, back_dc, 0, 0, SRCCOPY);
        ReleaseDC(hwnd, dc);
    }

    return 0;
}

/* ═══════════════════════════════════════════════════════════════════
 *                           INPUT
 * ═══════════════════════════════════════════════════════════════════ */

static int map_vk(WPARAM vk) {
    switch (vk) {
        case VK_RETURN:   return '\r';
        case VK_TAB:      return '\t';
        case VK_BACK:     return KEY_BACKSPACE;
        case VK_ESCAPE:   return 27;
        case VK_UP:       return KEY_UP;
        case VK_DOWN:     return KEY_DOWN;
        case VK_LEFT:     return KEY_LEFT;
        case VK_RIGHT:    return KEY_RIGHT;
        case VK_F1:       return KEY_F(1);
        case VK_F2:       return KEY_F(2);
        case VK_F3:       return KEY_F(3);
        case VK_F4:       return KEY_F(4);
        case VK_F5:       return KEY_F(5);
        case VK_F6:       return KEY_F(6);
        case VK_F7:       return KEY_F(7);
        case VK_F8:       return KEY_F(8);
        case VK_F9:       return KEY_F(9);
        case VK_F10:      return KEY_F(10);
        case VK_F11:      return KEY_F(11);
        case VK_F12:      return KEY_F(12);
        default:          return ERR;
    }
}

/* Map WM_CHAR wide-character to ncurses keycode.                     */
static int map_char(wchar_t wch) {
    if (wch >= 32 && wch < 256) return (int)wch;
    return ERR;
}

int getch(void) {
    MSG msg;

    /* Return stored key from WM_KEYDOWN in wnd_proc */
    if (last_key != ERR) {
        int k = last_key;
        last_key = ERR;

        /* If it's a printable ASCII key, eat the corresponding WM_CHAR */
        if (k > 0 && k < 256) {
            MSG ch;
            if (PeekMessageW(&ch, NULL, WM_CHAR, WM_CHAR, PM_REMOVE))
                (void)ch;
        }
        return k;
    }

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            extern volatile int running;
            running = 0;
            return ERR;
        }

        TranslateMessage(&msg);
        DispatchMessageW(&msg);

        /* WM_KEYDOWN sets last_key — catch it */
        if (last_key != ERR) {
            int k = last_key;
            last_key = ERR;

            /* Eat corresponding WM_CHAR for printable keys */
            if (k > 0 && k < 256 && msg.message != WM_CHAR) {
                MSG ch;
                if (PeekMessageW(&ch, NULL, WM_CHAR, WM_CHAR, PM_REMOVE))
                    (void)ch;
            }
            return k;
        }

        /* WM_CHAR directly */
        if (msg.message == WM_CHAR) {
            int code = map_char((wchar_t)msg.wParam);
            if (code != ERR) return code;
        }
    }
    return ERR;
}

int napms(int ms) {
    Sleep(ms);
    return 0;
}

int erase(void) {
    if (screen_buf)
        memset(screen_buf, 0, buf_rows * buf_cols * sizeof(Cell));
    return 0;
}

int clear(void) { return erase(); }
