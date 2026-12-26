/* Native balance simulator: runs the same game logic as the Wii build with
 * the AUTOPLAY bots (copied from main.c) at faster than real time.
 *   tools/sim.sh <boss index> <seeds> [players]
 * Prints win/lose, fight time and team HP left per seed, plus a summary. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "weapons.h"

static Game G;
static float bot_tx[MAX_PLAYERS], bot_ty[MAX_PLAYERS], bot_retarget[MAX_PLAYERS];

static void join(Game *g, int i) {
    Player *p = &g->pl[i];
    p->bot = p->joined = 1; p->color = 0xFFFFFFFF;
    p->x = 120 + i * 130; p->y = 300;
    g->num_players++;
}

static void start_boss(Game *g, int idx) {
    g->boss = BOSS_TABLE[idx];
    int n = g->num_players < 1 ? 1 : g->num_players;
    int raw = g->boss->base_hp + g->boss->hp_per_extra_player * (n - 1);
    g->boss_hp_max = g->boss_hp = (int)(raw * diff_boss_hp_scale(g->difficulty) + .5f);
    g->rush_index = idx;
    g->mega_phase_mask = g->score = g->overdrive = 0;
    Weapon keep[MAX_PLAYERS];
    for (int i=0; i<n; ++i) keep[i] = g->pl[i].guns.selected;
    g->boss_dead = 0; g->fight_time = 0;
    game_clear_systems(g);
    for (int i=0; i<n; ++i) {
        Player *p = &g->pl[i];
        if (g->rush) p->guns.selected = keep[i];
        if (p->mega < 1) p->mega = 1;
        p->shots = p->hits = p->damage = p->saves = p->score = 0;
    }
    g->boss->init(g);
    g->state = ST_INTRO; g->state_t = 0;
}

static int first_implemented_from(int idx) {
    for (int i = idx; i < BOSS_COUNT; i++)
        if (BOSS_TABLE[i]->implemented) return i;
    return -1;
}

static void autoplay(Game *g, int bots, float dt) {
    for (int i = 0; i < bots; i++) {
        Player *p = &g->pl[i];
        bot_retarget[i] -= dt;
        float tx, ty;
        if (bot_retarget[i] <= 0) {
            if (g->boss->demo_target && g->boss->demo_target(g, i, &tx, &ty)) {
                bot_tx[i] = tx + frand(-10, 10); bot_ty[i] = ty + frand(-10, 10);
            } else { bot_tx[i] = frand(100, 540); bot_ty[i] = frand(150, 400); }
            bot_retarget[i] = 0.25f;
        }
        float dx = bot_tx[i] - p->x, dy = bot_ty[i] - p->y, d = sqrtf(dx * dx + dy * dy);
        float step = 520 * dt;
        if (d > step) { p->x += dx / d * step; p->y += dy / d * step; } else { p->x = bot_tx[i]; p->y = bot_ty[i]; }
        demo_weapon(g,i,dt,d<25);
    }
}

extern int tally[64];
int main(int argc, char **argv) {
    int boss = argc > 1 ? atoi(argv[1]) : 0, seeds = argc > 2 ? atoi(argv[2]) : 20, bots = argc > 3 ? atoi(argv[3]) : 2;
    int rush = boss == BOSS_COUNT; /* BOSS RUSH: every boss in a row, as in main.c */
    int difficulty = argc > 4 ? atoi(argv[4]) : DIFF_NORMAL;
    if (seeds <= 0 || difficulty < 0 || difficulty > DIFF_ARCADE || boss < 0 || boss > BOSS_COUNT || bots < 1 || bots > MAX_PLAYERS) {
        fprintf(stderr, "usage: sim <boss 0..%d|%d=rush> <seeds> <players 1..%d> [0 normal|1 family|2 arcade]\n", BOSS_COUNT - 1, BOSS_COUNT, MAX_PLAYERS);
        return 1;
    }
    int cur;
    int combat_frames = 0, overdrive_frames = 0;
    int wins = 0; double tsum = 0, hpsum = 0; float tmin = 1e9, tmax = 0;
    const float dt = 1.0f / 60;
    for (int seed = 1; seed <= seeds; seed++) {
        srand(seed);
        memset(&G, 0, sizeof G);
        memset(bot_tx, 0, sizeof bot_tx);
        memset(bot_ty, 0, sizeof bot_ty);
        memset(bot_retarget, 0, sizeof bot_retarget); /* seeds must not inherit aim state */
        for (int i = 0; i < bots; i++) join(&G, i);
        G.rush = rush;
        G.difficulty = difficulty;
        G.team_hp = G.team_hp_max = diff_team_hp(difficulty);
        cur = rush ? first_implemented_from(0) : boss;
        start_boss(&G, cur);
        int result = 0;
        float rush_t = 0, dead_t = -1;
        for (int f = 0; f < 60 * (rush ? 1200 : 240) && !result; f++) {
            if (G.hitstop > 0) { G.hitstop -= dt; continue; } /* hit-stop: everything holds, same as main.c */
            G.time += dt; G.state_t += dt;
            for (int i = 0; i < MAX_PLAYERS; i++) if (G.pl[i].fire_cd > 0) G.pl[i].fire_cd -= dt;
            if (dead_t < 0) autoplay(&G, bots, dt); /* no shooting during the DEFEAT pause */
            if (G.state == ST_INTRO) { G.boss->update(&G, dt); if (G.state_t > 3.0f) { G.state = ST_FIGHT; G.state_t = 0; } }
            else if (G.state == ST_FIGHT) {
                if (!G.boss_dead) {
                    ++combat_frames;
                    if (G.overdrive_t > 0) ++overdrive_frames;
                }
                G.fight_time += dt;
                if (rush && !G.boss_dead) rush_t += dt;
                G.boss->update(&G, dt);
                game_award_mega(&G);
                if (G.boss_dead) {
                    if (!rush) result = 1;
                    else if (dead_t < 0) dead_t = 0; /* DEFEAT pause, as in main.c */
                    else {
                        dead_t += dt;
                        if (dead_t > 3.5f) {
                            int next = first_implemented_from(cur + 1);
                            if (next < 0) result = 1;
                            else {
                                int heal = G.team_hp_max - G.team_hp;
                                if (heal > diff_rush_heal(difficulty)) heal = diff_rush_heal(difficulty);
                                G.team_hp += heal;
                                cur = next;
                                start_boss(&G, cur);
                                dead_t = -1;
                            }
                        }
                    }
                } else if (G.team_hp <= 0 || G.stage_failed) result = -1;
            }
            game_update_systems(&G, dt);
        }
        float shown_t = rush ? rush_t : G.fight_time;
        printf("seed %2d: %-4s %5.1fs  teamHP %3d  phase-end boss %d\n", seed, result == 1 ? "WIN" : (result < 0 ? "LOSE" : "TIME"),
               shown_t, G.team_hp, G.boss_hp);
        if (result == 1) { wins++; tsum += shown_t; hpsum += G.team_hp; if (shown_t < tmin) tmin = shown_t; if (shown_t > tmax) tmax = shown_t; }
    }
    printf("SUMMARY %s x%d bots: %d/%d wins", rush ? "BOSS RUSH" : BOSS_TABLE[boss]->name, bots, wins, seeds);
    if (wins) printf(", avg %.1fs (min %.1f max %.1f), avg team HP left %.0f", tsum / wins, tmin, tmax, hpsum / wins);
    printf("\n");
    printf("Overdrive uptime %.1f%%\n", 100.0 * overdrive_frames / (combat_frames ? combat_frames : 1));
    printf("team hits by damage amount (all seeds):");
    for (int a = 1; a < 64; a++) if (tally[a]) printf("  %dx%d", tally[a], a);
    printf("\n");
    return wins == seeds ? 0 : 2;
}

/* team damage tally by amount (linked with -Wl,--wrap=game_damage_team) */
int tally[64];
void __real_game_damage_team(Game *g, int amount, float x, float y);
void __wrap_game_damage_team(Game *g, int amount, float x, float y) {
    int before = g->team_hp;
    __real_game_damage_team(g, amount, x, y);
    int lost = before - g->team_hp;
    if (lost > 0 && lost < 64) tally[lost]++;
}
