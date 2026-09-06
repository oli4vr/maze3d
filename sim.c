/* sim.c — headless Monte-Carlo balance harness for maze3d */
#include "gameplay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* ── Stats struct ─────────────────────────────────────────────── */
typedef struct {
    long runs;
    int wins;
    int deaths;
    int reached_cap;
    long kills;
    long steps_total;
    long souls;
    long score_total;
    int max_floor;
    int death_floors[BOSS_LEVEL + 1];
} Stats;

/* Engine globals gameplay.o needs (stubs) */
unsigned char *map;
Player player;
Sprite sprites[MAX_SPRITES];
int num_sprites;
double cos_lut[MAX_ANIM_FRAMES + 1];
double sin_lut[MAX_ANIM_FRAMES + 1];

int64_t get_time_ms(void) { return 0; }

/* Stats accumulator */
static Stats st_global;
#define st st_global

/* BFS scratch */
static int bfs_dist[MAP_W * MAP_H];
static int bfs_parent[MAP_W * MAP_H];
static int bfs_queue[MAP_W * MAP_H];
static int pathbuf[MAP_W * MAP_H];
static int open_list[MAP_W * MAP_H];
static int n_open;
#define IDX(x, y) ((y) * MAP_W + (x))

static const int nx4[4] = {1, -1, 0, 0};
static const int ny4[4] = {0, 0, 1, -1};
static const int prio_stats[] = {STAT_ATTACK, STAT_DEFENSE, STAT_TOUGHNESS,
                                 STAT_STAMINA, STAT_ENDURANCE, STAT_LUCK};

static int is_wall(int v) { return v >= 1 && v <= NUM_TEX; }

static void face_toward(int tx, int ty);
static int fight_cell(int tx, int ty);
static void maybe_manage(void);
static int move_into(int nx, int ny);
static void bfs(int sx, int sy);
static int walk_to(int target_cell);
static int nearest_target(int max_dist, int *is_enemy, int *action_cell);
static int reach_exit(void);
static int play_clear(void);
static int play_path(int knowing);
static Stats run_one(int seed, int bot, int max_floor);
static void print_summary(const Stats *t, int runs, int bot);

static void face_toward(int tx, int ty) {
    int dx = tx - (int)player.x, dy = ty - (int)player.y;
    if (dx == 1) set_player_dir(0);
    else if (dx == -1) set_player_dir(2);
    else if (dy == 1) set_player_dir(1);
    else if (dy == -1) set_player_dir(3);
}

static int fight_cell(int tx, int ty) {
    /* Face the enemy first */
    face_toward(tx, ty);
    while (MAP_IS_ENEMY(get_map(tx, ty))) {
        if (p_spirit_turns == 0 && inventory[ITEM_SPIRIT_LUCK] > 0) {
            int fx = (int)player.x + (int)player.dir_x;
            int fy = (int)player.y + (int)player.dir_y;
            int si = get_enemy_idx_at(fx, fy);
            if (si >= 0) {
                int e = sprites[si].level;
                if (e >= ENEMY_CULTIST_L1 || e == ENEMY_BOSS)
                    use_item(ITEM_SPIRIT_LUCK);
            }
        }
        maybe_manage();
        attack_enemies();
        if (p_health <= 0) return 1;
        if (!MAP_IS_ENEMY(get_map(tx, ty))) {
            const MonsterStats *m = &monster_stats[sprites[get_enemy_idx_at(tx, ty)].level];
            st.kills++;
            st.souls += m->souls_drop;
        }
    }
    return 0;
}

static void maybe_manage(void) {
    if (p_poisoned && inventory[ITEM_ANTIDOTE] > 0)
        use_item(ITEM_ANTIDOTE);
    if (p_health <= (p_max_health * 60) / 100 && inventory[ITEM_HEALING_POTION] > 0)
        use_item(ITEM_HEALING_POTION);
    if (p_water <= (p_max_water * 45) / 100 && inventory[ITEM_BOTTLE_OF_WATER] > 0)
        use_item(ITEM_BOTTLE_OF_WATER);
    /* Spend souls on upgrades if affordable (single pass) */
    for (int i = 0; i < NUM_STATS; i++) {
        int c = upgrade_cost(prio_stats[i]);
        if (c > 0 && inventory[ITEM_SOULS] >= c) {
            st.souls += c;
            upgrade_stat(prio_stats[i]);
        }
    }
}

static int move_into(int nx, int ny) {
    if (MAP_IS_ENEMY(get_map(nx, ny))) {
        face_toward(nx, ny);
        if (fight_cell(nx, ny)) return 1;
    }
    player.x = nx + 0.5;
    player.y = ny + 0.5;
    int v = get_map(nx, ny);
    if (v == MAP_WATER || v == MAP_POTION)
        consume_item(nx, ny);
    maybe_manage();
    return end_turn();
}

static void bfs(int sx, int sy) {
    int head = 0, tail = 0;
    /* Reset ALL cells to -1 (including walls that aren't in open_list) */
    for (int i = 0; i < MAP_W * MAP_H; i++) bfs_dist[i] = -1;
    int s = IDX(sx, sy);
    bfs_dist[s] = 0;
    bfs_parent[s] = -1;
    bfs_queue[tail++] = s;
    while (head < tail) {
        int cur = bfs_queue[head++];
        int cx = cur % MAP_W, cy = cur / MAP_W;
        int cd = bfs_dist[cur];
        for (int d = 0; d < 4; d++) {
            int nx = cx + nx4[d], ny = cy + ny4[d];
            if (nx < 0 || nx >= MAP_W || ny < 0 || ny >= MAP_H) continue;
            int ni = IDX(nx, ny);
            if (bfs_dist[ni] >= 0) continue;
            if (is_wall(get_map(nx, ny))) continue;
            bfs_dist[ni] = cd + 1;
            bfs_parent[ni] = cur;
            bfs_queue[tail++] = ni;
        }
    }
    /* Debug */
    // printf("  BFS from (%d,%d): n_open=%d, visited=%d\n", sx, sy, n_open, tail);
}

static int walk_to(int target_cell) {
    int n = 0;
    int cur = target_cell;
    while (cur >= 0 && cur != IDX((int)player.x, (int)player.y)) {
        pathbuf[n++] = cur;
        cur = bfs_parent[cur];
        if (n >= MAP_W * MAP_H) break;
    }
    if (cur < 0) return 0;
    while (n > 0) {
        int c = pathbuf[--n];
        if (move_into(c % MAP_W, c / MAP_W)) return 1;
    }
    return 0;
}

static int nearest_target(int max_dist, int *is_enemy, int *action_cell) {
    int best = -1, best_type = 0, best_action = -1, best_d = 1 << 30;
     for (int i = 0; i < n_open; i++) {
        int ci = open_list[i];
        int d = bfs_dist[ci];
        if (d < 0 || d > max_dist) continue;
        int cx = ci % MAP_W, cy = ci / MAP_W;
        int v = get_map(cx, cy);
        /* Debug: show first few cells */
        if (i < 5) printf("    open[%d]=(%d,%d) d=%d v=%d\n", i, cx, cy, d, v);
        if (v == MAP_WATER || v == MAP_POTION) {
            if (d < best_d) { best_d = d; best = ci; best_type = 0; best_action = ci; }
        } else if (MAP_IS_ENEMY(v)) {
            printf("  Found enemy at (%d,%d) dist=%d\n", cx, cy, d);
            int ad = 1 << 30, ac = -1;
            for (int n = 0; n < 4; n++) {
                int nx = cx + nx4[n], ny = cy + ny4[n];
                if (nx < 0 || nx >= MAP_W || ny < 0 || ny >= MAP_H) continue;
                int ni = IDX(nx, ny);
                int nd = bfs_dist[ni];
                /* Only consider if neighbor is reachable (in open_list) */
                // if (nd >= 0 && nd < ad) { ad = nd; ac = ni; }
                printf("    Neighbor (%d,%d) ni=%d nd=%d\n", nx, ny, ni, nd);
                if (nd >= 0 && nd < ad) { ad = nd; ac = ni; printf("    Best neighbor so far\n"); }
            }
            if (ad < (1 << 30)) {
                int td = ad + 1;
                printf("    Enemy (%d,%d) neighbor dist=%d -> td=%d\n", cx, cy, ad, td);
                if (td < best_d) { best_d = td; best = ci; best_type = 1; best_action = ac; printf("    Best now enemy (%d,%d) td=%d\n", cx, cy, td); }
            }
        }
    }
    *is_enemy = best_type;
    *action_cell = best_action;
    return best;
}

static int reach_exit(void) {
    printf("  reach_exit start, player at (%d,%d), exit=(%d,%d)\n", (int)player.x, (int)player.y, exit_x, exit_y);
    bfs((int)player.x, (int)player.y);
    int best = -1, best_d = 1 << 30;
    for (int d = 0; d < 4; d++) {
        int ex = exit_x + nx4[d], ey = exit_y + ny4[d];
        if (ex < 0 || ex >= MAP_W || ey < 0 || ey >= MAP_H) continue;
        if (is_wall(get_map(ex, ey))) continue;
        int di = bfs_dist[IDX(ex, ey)];
        if (di >= 0 && di < best_d) { best_d = di; best = IDX(ex, ey); }
    }
    if (best >= 0 && best_d > 0) {
        if (walk_to(best)) return 0;
    }
    if (p_health <= 0) return 0;
    if (MAP_IS_ENEMY(get_map(exit_x, exit_y))) {
        face_toward(exit_x, exit_y);
        while (MAP_IS_ENEMY(get_map(exit_x, exit_y))) {
            if (p_spirit_turns == 0 && inventory[ITEM_SPIRIT_LUCK] > 0)
                use_item(ITEM_SPIRIT_LUCK);
            maybe_manage();
            attack_enemies();
            if (p_health <= 0) return 0;
            if (game_won) return 2;
        }
    }
    return 1;
}

static int play_clear(void) {
    int iteration = 0;
    for (;;) {
        if (p_health <= 0) return 0;
        if (++iteration > 100) return 0;
        bfs((int)player.x, (int)player.y);
        int is_enemy, action_cell;
        int tgt = nearest_target(1 << 28, &is_enemy, &action_cell);
        if (tgt < 0) break;
        if (walk_to(action_cell)) return 0;
        if (is_enemy) {
            int tx = tgt % MAP_W, ty = tgt / MAP_W;
            if (MAP_IS_ENEMY(get_map(tx, ty))) {
                if (walk_to(action_cell)) return 0;
                face_toward(tx, ty);
                if (fight_cell(tx, ty)) return 0;
            }
        } else {
            if (walk_to(tgt)) return 0;
        }
        if (p_health <= 0) return 0;
    }
    return reach_exit();
}

static int play_path(int knowing __attribute__((unused))) {
    bfs((int)player.x, (int)player.y);
    int best = -1, best_d = 1 << 30;
    for (int d = 0; d < 4; d++) {
        int ex = exit_x + nx4[d], ey = exit_y + ny4[d];
        if (ex < 0 || ex >= MAP_W || ey < 0 || ey >= MAP_H) continue;
        if (is_wall(get_map(ex, ey))) continue;
        int di = bfs_dist[IDX(ex, ey)];
        if (di >= 0 && di < best_d) { best_d = di; best = IDX(ex, ey); }
    }
    if (best >= 0 && best_d > 0) {
        if (walk_to(best)) return 0;
    }
    if (p_health <= 0) return 0;
    return reach_exit();
}

Stats run_one(int seed, int bot, int max_floor) {
    Stats r;
    memset(&r, 0, sizeof(r));
    memset(&st, 0, sizeof(st));
    srand((unsigned)seed);
    map = malloc(MAP_W * MAP_H);
    if (!map) { fprintf(stderr, "malloc failed\n"); exit(1); }
    init_game();
    for (;;) {
        if (p_level > max_floor) { r.reached_cap = 1; break; }
        int steps = 75 + (p_level - 1) * 15;
        if (steps > 200000) steps = 200000;
        generate_maze(steps);
        player.x = MIDDLE_W + 0.5;
        player.y = MIDDLE_H + 0.5;
        set_player_dir(0);
   n_open = 0;
    int enemy_count = 0;
     for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            if (!is_wall(get_map(x, y))) {
                open_list[n_open++] = IDX(x, y);
                if (MAP_IS_ENEMY(get_map(x, y))) enemy_count++;
            }
        }
    int rr = (bot == 2) ? play_clear() : play_path(bot == 1);
        if (rr == 2) { r.wins++; break; }
        if (rr == 0) { r.deaths++; r.death_floors[p_level > BOSS_LEVEL ? BOSS_LEVEL : p_level]++; break; }
        p_level++;
        p_score += 50;
        r.max_floor = p_level;
    }
    if (r.max_floor == 0) r.max_floor = p_level;
    r.steps_total = p_steps;
    r.souls += inventory[ITEM_SOULS];
    r.score_total = p_score;
    r.kills = st.kills;
    free(map);
    map = NULL;
    return r;
}

static void print_summary(const Stats *t, int runs, int bot) {
    const char *names[] = {"straight", "knowing", "farmer"};
    printf("\n=== maze3d-sim  %d runs  bot=%s ===\n", runs, names[bot]);
    printf("Wins:            %5d  (%.1f%%)\n", t->wins, 100.0 * t->wins / runs);
    printf("Deaths:          %5d  (%.1f%%)\n", t->deaths, 100.0 * t->deaths / runs);
    if (t->reached_cap) printf("Reached max floor: %d\n", t->reached_cap);
    printf("Max floor:       %d\n", t->max_floor);
    double sum_df = 0; int nd = 0;
    for (int f = 1; f <= BOSS_LEVEL; f++) if (t->death_floors[f]) { sum_df += f * t->death_floors[f]; nd += t->death_floors[f]; }
    if (nd) printf("Mean death floor: %.1f\n", sum_df / nd);
    printf("Avg kills:       %.1f/run\n", (double)t->kills / runs);
    printf("Avg steps:       %.0f/run\n", (double)t->steps_total / runs);
    printf("Avg souls:       %.0f/run\n", (double)t->souls / runs);
    printf("Avg score:       %.0f/run\n", (double)t->score_total / runs);
    printf("\nDeath floor buckets (deaths only):\n");
    printf("  L1-5 : %6d\n", t->death_floors[1]+t->death_floors[2]+t->death_floors[3]+t->death_floors[4]+t->death_floors[5]);
    printf("  L6-10: %6d\n", t->death_floors[6]+t->death_floors[7]+t->death_floors[8]+t->death_floors[9]+t->death_floors[10]);
    printf("  L11-15: %5d\n", t->death_floors[11]+t->death_floors[12]+t->death_floors[13]+t->death_floors[14]+t->death_floors[15]);
    printf("  L16-20: %5d\n", t->death_floors[16]+t->death_floors[17]+t->death_floors[18]+t->death_floors[19]+t->death_floors[20]);
    printf("  L21-25: %5d\n", t->death_floors[21]+t->death_floors[22]+t->death_floors[23]+t->death_floors[24]+t->death_floors[25]);
    printf("  L26-30: %5d\n", t->death_floors[26]+t->death_floors[27]+t->death_floors[28]+t->death_floors[29]+t->death_floors[30]);
    printf("  L31-35: %5d\n", t->death_floors[31]+t->death_floors[32]+t->death_floors[33]+t->death_floors[34]+t->death_floors[35]);
    printf("  L36-40: %5d\n", t->death_floors[36]+t->death_floors[37]+t->death_floors[38]+t->death_floors[39]+t->death_floors[40]);
}

int main(int argc, char **argv) {
    int runs = 200, bot = 0, seed = 1, max_floor = BOSS_LEVEL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--runs") && i + 1 < argc) runs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bot") && i + 1 < argc) {
            if (!strcmp(argv[++i], "straight")) bot = 0;
            else if (!strcmp(argv[i], "knowing")) bot = 1;
            else if (!strcmp(argv[i], "farmer")) bot = 2;
            else { fprintf(stderr, "unknown bot: %s\n", argv[i]); return 1; }
        }
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--max-floor") && i + 1 < argc) max_floor = atoi(argv[++i]);
        else { fprintf(stderr, "usage: %s --runs N --bot [straight|knowing|farmer] --seed N [--max-floor N]\n", argv[0]); return 1; }
    }
    Stats total;
    memset(&total, 0, sizeof(total));
    int batch = runs > 8 ? runs / 8 : 1, done = 0;
    for (int i = 0; i < runs; i++) {
        Stats r = run_one(seed + i, bot, max_floor);
        total.wins += r.wins;
        total.deaths += r.deaths;
        total.reached_cap += r.reached_cap;
        total.kills += r.kills;
        total.steps_total += r.steps_total;
        total.souls += r.souls;
        total.score_total += r.score_total;
        if (r.max_floor > total.max_floor) total.max_floor = r.max_floor;
        for (int f = 0; f <= BOSS_LEVEL; f++) total.death_floors[f] += r.death_floors[f];
        if (++done >= batch) { done = 0; fprintf(stderr, "\r  %d/%d", i + 1, runs); fflush(stderr); }
    }
    fprintf(stderr, "\n");
    print_summary(&total, runs, bot);
    return 0;
}
