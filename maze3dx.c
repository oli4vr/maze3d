/* maze3dx.c — X11 GUI entry point for Maze3D
 *
 * Thin launcher compiled with -DWIN_MODE.  Parses --font-size
 * then hands off to run_game() which lives in maze3d.c.            */

#if defined(WIN_MODE)
#  include "win-ncurses.h"
#elif defined(WIN32_MODE)
#  include "win32-ncurses.h"
#else
#  error "maze3dx must be compiled with -DWIN_MODE or -DWIN32_MODE"
#endif

#include "engine.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int win_font_size = 8;
const char *win_font_name = NULL;

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--font-size") == 0 && i + 1 < argc) {
            win_font_size = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            win_font_name = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: maze3dx [--demo] [--font NAME] [--font-size N]\n");
            printf("             [--level N] [--atk N] [--def N] [--sta N]\n");
            printf("             [--end N] [--lck N] [--inv h,w,a,l]\n");
            printf("             [--test-enemy N]\n");
            printf("X11 options:\n");
            printf("  --font NAME    Font family name (default: DejaVu Sans Mono)\n");
            printf("  --font-size N  Font size in points (default 8)\n");
            printf("\nGame options:\n");
            printf("  --demo         Auto-pilot screensaver mode\n");
            printf("  --level N      Start at game level N\n");
            printf("  --atk  N       Override base attack stat\n");
            printf("  --def  N       Override base defense AND toughness stat\n");
            printf("  --sta  N       Override base stamina stat\n");
            printf("  --end  N       Override base endurance stat\n");
            printf("  --lck  N       Override base luck stat\n");
            printf("  --inv  h,w,a,l Starting inventory: health,water,antidote,luck\n");
            printf("  --test-enemy N Place enemy type N in front for combat testing\n");
            return 0;
        }
    }
    return run_game(argc, argv);
}
