/* test_font_gaps.c — Render U+2588 blocks and dump a PPM to study gaps.
 * Usage: gcc -o test_font_gaps test_font_gaps.c -lX11 -lXft -lm
 *        ./test_font_gaps [fontname] [size] > out.ppm
 * Then:  convert out.ppm out.png  (ImageMagick) or open directly
 *        identify -verbose out.png  (check pixel uniformity)
 */
#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <X11/extensions/Xrender.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    const char *fontname = argc > 1 ? argv[1] : "DejaVu Sans Mono";
    int size = argc > 2 ? atoi(argv[2]) : 10;
    char fspec[256];
    snprintf(fspec, sizeof(fspec), "%s:size=%d", fontname, size);

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) { fprintf(stderr, "Cannot open display\n"); return 1; }
    int screen = DefaultScreen(dpy);
    Visual *vis = DefaultVisual(dpy, screen);
    Colormap cmap = DefaultColormap(dpy, screen);

    XftFont *font = XftFontOpenName(dpy, screen, fspec);
    if (!font) { fprintf(stderr, "cannot open font\n"); return 1; }

    XGlyphInfo ext;
    XftTextExtentsUtf8(dpy, font, (const FcChar8 *)"M", 1, &ext);
    int cell_w = ext.xOff, cell_h = font->ascent + font->descent;
    if (cell_w < 1) cell_w = 1;
    if (cell_h < 1) cell_h = 1;

    int COLS = 8, ROWS = 8;
    int win_w = COLS * cell_w, win_h = ROWS * cell_h;
    Pixmap pm = XCreatePixmap(dpy, RootWindow(dpy, screen),
                              win_w, win_h, DefaultDepth(dpy, screen));
    XftDraw *xftd = XftDrawCreate(dpy, pm, vis, cmap);

    /* Fill background dark grey */
    XftColor bg;
    XRenderColor bgrc = { 0x2222, 0x2222, 0x2222, 65535 };
    XftColorAllocValue(dpy, vis, cmap, &bgrc, &bg);
    XftDrawRect(xftd, &bg, 0, 0, win_w, win_h);

    /* Draw U+2588 FULL BLOCK in each cell with red fg */
    XftColor fg;
    XRenderColor fgrc = { 65535, 0, 0, 65535 };
    XftColorAllocValue(dpy, vis, cmap, &fgrc, &fg);

    const FcChar8 *block = (const FcChar8 *)"\xe2\x96\x88";
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            XftDrawStringUtf8(xftd, &fg, font,
                              c * cell_w, (r * cell_h) + font->ascent,
                              block, 3);

    /* Read back pixels with XGetImage */
    XImage *img = XGetImage(dpy, pm, 0, 0, win_w, win_h, AllPlanes, ZPixmap);
    if (!img) { fprintf(stderr, "XGetImage failed\n"); return 1; }

    /* Write PPM (P6 binary) to stdout */
    printf("P6\n%d %d\n255\n", win_w, win_h);
    for (int y = 0; y < win_h; y++) {
        for (int x = 0; x < win_w; x++) {
            unsigned long p = XGetPixel(img, x, y);
            unsigned char r = (p >> 16) & 0xFF;
            unsigned char g = (p >> 8) & 0xFF;
            unsigned char b = p & 0xFF;
            putchar(r); putchar(g); putchar(b);
        }
    }

    XDestroyImage(img);
    XftColorFree(dpy, vis, cmap, &fg);
    XftColorFree(dpy, vis, cmap, &bg);
    XftDrawDestroy(xftd);
    XFreePixmap(dpy, pm);
    XftFontClose(dpy, font);
    XCloseDisplay(dpy);
    return 0;
}
