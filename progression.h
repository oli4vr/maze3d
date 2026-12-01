#ifndef PROGRESSION_H
#define PROGRESSION_H

/* ── Player base stats ───────────────────────────────────────── */
#define PLAYER_BASE_HEALTH    60
#define PLAYER_BASE_WATER     60
#define PLAYER_BASE_ATTACK     5
#define PLAYER_BASE_DEFENSE    6
#define PLAYER_BASE_TOUGHNESS  2
#define PLAYER_BASE_ENDURANCE  2
#define PLAYER_BASE_STAMINA    2
#define PLAYER_BASE_LUCK       5

#define SOULS_UPGRADE_COST    3

/* ── Stat caps (Phase 1: hard caps to prevent unbounded growth) ─ */
#define STAT_CAP_ATK          30
#define STAT_CAP_DEF          30
#define STAT_CAP_TGH          30
#define STAT_CAP_STA          30
#define STAT_CAP_END          30
#define STAT_CAP_LCK          15

/* ── Derived formulas ──────────────────────────────────────────── */
/* max_health = base_health + (10 * stamina)
   max_water  = base_water  + (10 * endurance)                   */

/* ── Combat formulas ───────────────────────────────────────────── */
/* tohit = attacker_attack + (rand() % 9) + clamp(luck_diff, -3, 3)
 *        >= defender_defense
 * damage = attacker_attack - (defender_toughness >> 1)  (min 1 on hit)
 * TGH is halved to prevent it from completely negating enemy attacks.
 * The range is ALWAYS 0-8 (9 values), luck gives ±1 per point
 * capped at ±3.  This prevents luck from shrinking the random
 * range and making enemies unhittable.                         */

/* ── Death-strike de-spike (Phase 1) ───────────────────────────── */
/* 60% chance to trigger, magic is dodgeable, no ×1.25 multiplier,
   misfire floor at 10% instead of 0%.                         */
#define DEATH_STRIKE_BASE_PCT   60
#define DEATH_STRIKE_MAGIC_PCT  25   /* % of death strikes that are magic */
#define DEATH_STRIKE_MAGIC_DODGEABLE 0  /* magic can be dodged with DEF */
#define DEATH_STRIKE_NO_125X    0    /* no ×1.25 damage multiplier */
#define DEATH_STRIKE_MISFIRE_MIN 10  /* minimum misfire chance vs lucky players */

/* ── Magic dodging (Phase 1) ───────────────────────────────────── */
/* Magic attacks can be dodged with DEF vs attacker_attack roll.
   Formula: dodge_roll = rand() % (def + 5) >= rand() % (atk + 5) */
#define MAGIC_DODGE_DEF_BONUS    5   /* +5 bonus to dodge roll */

/* ── Monster stat tables ─────────────────────────────────────── */
/* Rebalanced for new caps and parity scaling (Phase 5)           */
#define MSTAT(att,def,tgh,end,sta,lck,bhp,souls) \
    { att, def, tgh, end, sta, lck, bhp, souls }

/* All enemies have lck=0, except cultists (luck 7-24) and the boss
   (luck 5).  The old system let enemy luck grow to 30+, which shrank
   the player's rand() range to 1 and made high-tier enemies literally
   unhittable.  Luck is removed from skeletons and orcs entirely.     */

/* ── Skeleton family (levels 1-12) ────────────────────────────── */
/* Rebalanced: moderate stats, ATK scaled to work with player caps.
   With player ATK capped at ~30, skeletons need lower raw stats
   but scale with dungeon fatigue.                                 */
#define SKEL_L1  MSTAT( 5, 5, 0, 0, 0, 0, 14,  4)
#define SKEL_L2  MSTAT( 8, 8, 1, 0, 0, 0, 20,  6)
#define SKEL_L3  MSTAT(11,11, 2, 0, 0, 0, 26,  8)
#define SKEL_L4  MSTAT(14,14, 3, 0, 0, 0, 32,  9)
#define SKEL_L5  MSTAT(17,17, 4, 0, 0, 0, 38, 10)
#define SKEL_L6  MSTAT(20,20, 5, 0, 0, 0, 44, 11)
#define SKEL_L7  MSTAT(23,23, 6, 0, 0, 0, 50, 13)
#define SKEL_L8  MSTAT(26,26, 8, 0, 0, 0, 56, 15)
#define SKEL_L9  MSTAT(29,29, 9, 0, 0, 0, 62, 16)
#define SKEL_L10 MSTAT(32,32,10, 0, 0, 0, 68, 17)
#define SKEL_L11 MSTAT(35,35,12, 0, 0, 0, 74, 18)
#define SKEL_L12 MSTAT(38,38,14, 0, 0, 0, 80, 20)

/* ── Orc family (levels 1-12) ─────────────────────────────────── */
/* Tougher than skeletons: higher ATK, DEF, and more HP.
   Rebalanced to be threatening but fair with player caps.      */
#define ORC_L1   MSTAT( 7, 9, 2, 0, 0, 0, 20,  7)
#define ORC_L2   MSTAT(11,12, 3, 0, 0, 0, 26,  8)
#define ORC_L3   MSTAT(14,15, 4, 0, 0, 0, 32, 10)
#define ORC_L4   MSTAT(18,19, 5, 0, 0, 0, 38, 12)
#define ORC_L5   MSTAT(21,22, 6, 0, 0, 0, 44, 14)
#define ORC_L6   MSTAT(25,26, 7, 0, 0, 0, 50, 16)
#define ORC_L7   MSTAT(28,30, 9, 0, 0, 0, 58, 18)
#define ORC_L8   MSTAT(32,34,11, 0, 0, 0, 66, 21)
#define ORC_L9   MSTAT(35,37,13, 0, 0, 0, 74, 23)
#define ORC_L10  MSTAT(38,41,17, 0, 0, 0, 82, 26)
#define ORC_L11  MSTAT(41,45,20, 0, 0, 0, 90, 29)
#define ORC_L12  MSTAT(45,49,25, 0, 0, 0, 98, 32)

/* ── Cultist family (levels 1-12) ─────────────────────────────── */
/* Glass cannons: high ATK, paper DEF, low HP.
   Magic can now be dodged (60% chance via DEF), misfire floor 10%.
   A race: kill them in 1-2 rounds or face damaging damage.     */
#define CULTIST_L1  MSTAT(22, 4, 0, 0, 0,  7, 20, 10)
#define CULTIST_L2  MSTAT(26, 7, 1, 0, 0,  8, 24, 12)
#define CULTIST_L3  MSTAT(30,10, 2, 0, 0,  9, 28, 14)
#define CULTIST_L4  MSTAT(34,13, 3, 0, 0, 10, 32, 16)
#define CULTIST_L5  MSTAT(38,16, 4, 0, 0, 11, 36, 18)
#define CULTIST_L6  MSTAT(42,19, 5, 0, 0, 12, 40, 20)
#define CULTIST_L7  MSTAT(46,22, 6, 0, 0, 14, 44, 22)
#define CULTIST_L8  MSTAT(50,25, 7, 0, 0, 16, 48, 24)
#define CULTIST_L9  MSTAT(54,28, 8, 0, 0, 18, 52, 26)
#define CULTIST_L10 MSTAT(58,31, 9, 0, 0, 20, 56, 28)
#define CULTIST_L11 MSTAT(62,34,10, 0, 0, 22, 60, 30)
#define CULTIST_L12 MSTAT(66,37,11, 0, 0, 24, 64, 32)

/* ── Boss (Necromancer) ───────────────────────────────────────── */
/* Spawns at BOSS_LEVEL.  Rebalanced: lower raw stats but scales
   with dungeon fatigue.  DEF=40 gives player realistic hit chance.
   ATK=55 + fatigue bonus.  500 HP is a slog that demands prep.     */
#define BOSS_STAT    MSTAT(55, 40, 40, 0, 0, 5, 500, 120)
#define BOSS_LEVEL   40
#define BOSS_BONUS   5000

/* ── Spawn formulas (unchanged) ───────────────────────────────── */
/* base_skeleton_type = 1 + (game_level * 11) / 39
   base_orc_type      = (game_level >= 5)
                          ? (1 + ((game_level - 5) * 11) / 34) : 0
   base_cultist_type  = (game_level >= 10)
                          ? (1 + ((game_level - 10) * 11) / 29) : 0
   Then clamp each to [0, 12].
   Only families with base_* > 0 are candidates.
   50/50 chance to spawn 1 tier below base (min 1)               */

/* ── Consumable item effects ───────────────────────────────────── */
#define POTION_HP_BASE      40
#define POTION_HP_RANDOM    20
#define POTION_WATER_RANDOM 10

#define WATER_BOTTLE_HP_RANDOM    10
#define WATER_BOTTLE_WATER_BASE   30
#define WATER_BOTTLE_WATER_RANDOM 20

/* ── Inventory limits ─────────────────────────────────────────── */
#define MAX_ITEM_STACK        9       /* base; increased by STA+END */
#define MAX_SOULS_STACK     999
/* Max potions/water bottles = base + (stamina + endurance) / 3,
   hard-capped at 30 for balance.  At L40 with STA≈30, END≈30:
   9 + 60/3 = 29.  A maxed STA/END build reaches ~29.             */
#define ITEM_MAX_STACK(sta, end)                             \
    ( (MAX_ITEM_STACK + ((sta) + (end)) / 3) < 30           \
      ? (MAX_ITEM_STACK + ((sta) + (end)) / 3) : 30 )

/* ── Enemy drop chances ──────────────────────────────────────── */
#define DROP_BASE_CHANCE      25   /* base % chance an enemy drops any item */
#define DROP_CHANCE_PER_LUCK   1   /* +1% per LCK point */
#define DROP_CHANCE_MAX       50   /* cap */
#define DROP_HEALING_PCT      45   /* % of drops that are healing potion */
#define DROP_WATER_PCT        35   /* % of drops that are water bottle */
#define DROP_SPIRIT_PCT       10   /* % of drops that are Spirit 'o Luck */
#define DROP_ANTIDOTE_PCT     10   /* % of drops that are Antidote (L9+) */
#define DROP_ANTIDOTE_MIN_LVL  9   /* minimum level for Antidote drops */

/* ── Maze builder spawn rates ────────────────────────────────── */
/* Bit-test thresholds for generate_maze(); each run per empty cell */
#define SPAWN_POTION_MASK       0x0F  /* ((r>>16)&15) < 5 — 5/16 */
#define SPAWN_POTION_SHIFT      16
#define SPAWN_POTION_LIMIT      5
#define SPAWN_POTION_MASK2      0x03  /* ((r>>1)&3) == 0 — 1/4 chance */
#define SPAWN_POTION_SHIFT2      1
#define SPAWN_WATER_MOD          9    /* (r % 9) == 0 check (1/9) */
#define SPAWN_ENEMY_MASK        0x07  /* ((r>>4)&7) == 0 — 1/8 chance */
#define SPAWN_ENEMY_SHIFT        4

/* ── Puddle healing ──────────────────────────────────────────── */
#define PUDDLE_POISON_CURE_PCT  8   /* % chance to cure poison when drinking while poisoned */

/* ── Spirit 'o Luck ──────────────────────────────────────────── */
/* Duration = 2 + (luck >> 3) turns */
#define SPIRIT_DURATION(luck)  (7 + ((luck) >> 2))

/* ── Poison ───────────────────────────────────────────────────── */
/* HP loss per forward/backward step while poisoned */
#define POISON_TICK_MIN  1
#define POISON_TICK_MAX  2

/* ── End turn costs (thirst) ──────────────────────────────────── */
#define TURN_WATER_COST       3
#define TURN_HP_DRAIN         2    /* when water == 0 */

/* ── Dungeon fatigue timer (Phase 4) ─────────────────────────────── */
/* Enemies gain ATK per floor step taken (not combat).  Heat
   accumulates every FATIGUE_STEPS_PER_INCREMENT steps starting from
   step FATIGUE_START_INCREMENT. Decays at FATIGUE_DECAY per floor.
   Max fatigue is clamped to FATIGUE_MAX.  Fatigue bonus applies to
   enemy ATK for both normal attacks and death strikes.         */
#define FATIGUE_START_INCREMENT  50   /* first step fatigue starts increasing */
#define FATIGUE_STEPS_PER_INCREMENT 8 /* steps between fatigue increments */
#define FATIGUE_DECAY            3    /* fatigue removed when entering new floor */
#define FATIGUE_MAX              20   /* maximum fatigue bonus to enemy ATK */
#define FATIGUE_VISIBLE          1    /* show fatigue in HUD */

/* ── Enemy parity scaling (Phase 3) ────────────────────────────── */
/* Enemies scale with player power to keep difficulty balanced.
   Parity bonus = clamp(player_stat_sum / PARITY_DIVISOR, 0, PARITY_CAP)
   Applied to enemy ATK, DEF, and HP.                            */
#define PARITY_ATK_DIVISOR    10   /* player stats contribute 1:10 to enemy ATK */
#define PARITY_DEF_DIVISOR    10   /* player stats contribute 1:10 to enemy DEF */
#define PARITY_HP_DIVISOR     5    /* player stats contribute 1:5 to enemy HP */
#define PARITY_CAP            10   /* maximum parity bonus */

/* ── Global enemy level bonus ──────────────────────────────────── */
/* Added to enemy ATK (both counter and death strike) per game
   level.  Reduced from (lvl/3) to (lvl/4) to make late-game
   more reachable with proper farming and preparation.          */
#define ENEMY_ATK_LEVEL_BONUS(lvl)  ((lvl) / 4)

/* ── Cultist attack styles ─────────────────────────────────────── */
/* Counter-attack: three-way split among normal (physical no poison),
   magic (bypasses TGH), and poison (physical + poisons player).
   The remainder round out to 100.                                    */
#define CULTIST_NORMAL_PCT    40
#define CULTIST_MAGIC_PCT     35
#define CULTIST_POISON_PCT    25

/* Death-strike poison chance for cultists.                          */
#define CULTIST_DEATH_POISON_PCT 25

/* ── Magic misfire ────────────────────────────────────────────────── */
/* When a cultist or boss casts magic, it may fizzle:
   misfire = BASE + player_luck - enemy_luck, clamped to [MIN, MAX].
   Gives player Luck a meaningful defensive use vs magic enemies.    */
#define MAGIC_MISFIRE_BASE    25
#define MAGIC_MISFIRE_MIN     10   /* minimum misfire chance */
#define MAGIC_MISFIRE_MAX     75   /* maximum misfire chance */

#endif
