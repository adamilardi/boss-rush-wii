/* STREET SWEEP: MEGA ROBOT - a Virtua Cop-style rail shooter level.
 *
 * You walk on foot between the city's landmarks - the painted backdrops
 * of the other fights - through gates from one area to the next (the
 * backdrops crossfade as you pass through, with corridor props scrolling
 * by), and stop at each one: first the Kraken
 * pier, then the Unisphere park, then the skatepark. At a stop, thugs pop
 * up from behind that place's cover (fish crates and barrels on the pier,
 * hedges and barricades in the park, ledges and cones at the skatepark):
 * duck, rise, aim (red laser + closing ring + "!"), then fire a shot you
 * can pop out of the air. Clear the sector ("GO!") and you walk on
 * through the gate to the next area.
 * Headshots drop anyone in one hit. A civilian or two waves from behind
 * cover - shooting one costs the team 5 HP, so check your fire.
 * The last stop is the end of the avenue: the MEGA ROBOT guards the road
 * (the one fully code-drawn backdrop, built for the finale).
 * Hit its glowing CORE and VISOR, blast its shoulder CANNONS (destroyed
 * cannons stay dark until they rebuild), and in the last phase it CHARGES:
 * pour damage into the core while it rushes you or take the slam.
 *
 * Controls are the usual ones (point + A shoot, hold B charged blast) plus
 * independent selectable weapons and automatic reloads (weapons.c).
 * Phases by remaining HP: 1 (>60%), 2 ALARMED (<=60%, missile volleys),
 * 3 RAMPAGE (<=25%, charges the camera). The robot only shows phase
 * banners once it is on screen - the drive up is sector 1-3.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "weapons.h"
#include "sound.h"

#define HY          232.0f   /* horizon y */
#define CX          320.0f
#define DRIVE_SPEED 21.0f    /* brisk arcade walking speed */
#define MAX_ENEMIES 6

enum { SEC1 = 0, SEC2, SEC3, SEC4, SEC_COUNT };       /* SEC4 = robot arena */
enum { R_MOVE, R_STOP, R_GO, R_BOSS, R_DONE };
enum { T_PISTOL, T_TOSSER, T_BRUTE, T_CIV };
enum { E_WAIT, E_DUCK, E_RISE, E_AIM, E_FIRE, E_BACK, E_KO, E_FLEE };
enum { PK_GRENADE = 1, PK_SHELL, PK_MISSILE };
enum { RB_IDLE, RB_TELE_VOLLEY, RB_VOLLEY, RB_TELE_MISSILE, RB_MISSILE,
       RB_TELE_CHARGE, RB_CHARGE, RB_SLAM, RB_STUN };

static const float SECTOR_Z[SEC_COUNT] = {0, 95, 190, 280};
/* stops 1-3 reuse the other bosses' painted locations (their BossDef art
 * indexes line up with the sector numbers: 0 Kraken, 1 Megajaw, 2 Grindz) */
static const char *const LOC_NAME[SEC_COUNT] = {"PIER", "UNISPHERE", "SKATEPARK", "STREET END"};
static const int LOC_BG[3] = {ART_BG_KRAKEN, ART_BG_MEGAJAW, ART_BG_GRINDZ};
/* cover slots at a stop: screen x, ground depth ahead (world units) */
static const float SLOT_X[4]   = {118, 248, 396, 522};
static const float SLOT_D[4]   = {13, 18, 15, 11};
static const float SLOT_BARREL[4] = {1, 0, 1, 0};  /* alternate crate / barrels */

typedef struct {
    int active, type, state, hp, hp_max, slot, fired_once;
    float x, gy, s;          /* slot position + scale */
    float expose, t, dur;    /* 0 = ducked behind cover, 1 = fully up */
    float aim_tx, aim_ty, aim_dur;
    float hurt, ko_t, seed, shot_t;
    u32 shirt, skin, hair;
    int shots_left;          /* brute / volley burst left in E_FIRE */
} Enemy;

typedef struct {
    float t;
    int phase;               /* robot phase (mirrors HP once robot is up) */
    int mode, sector;
    float cam_z, vel, go_t, clear_t;
    int sector_cleared_banner;
    /* pending spawns for the current sector */
    struct SpawnCmd { int type, slot; float delay, at; } queue[8];
    int queue_n;
    Enemy en[MAX_ENEMIES];
    /* robot */
    int robot_up, rstate, reinforced, last_charge_pl;
    float rst, r_x, r_rs, atk_timer, volley_t, charge_dmg;
    int volley_left, volley_side, cannon_hp[2];
    float cannon_dead[2], hurt;
    float dead_t;
} RailState;
static RailState R;

/* per-sector tuning (index 0 unused) */
static const int   E_HP[4]    = {1, 2, 3, 0};            /* pistol, tosser, brute */
static const float AIM_T[4]   = {0.85f, 0.50f, 1.20f, 0};
static const float E_DZ[4]    = {0.58f, 0.46f, 0.50f, 0};
static const int   E_DMG[4]   = {4, 7, 5, 0};
static const int   KO_DMG[4]    = {4, 6, 10, 0};           /* boss damage per KO */

#define DMG_SHELL    6
#define DMG_MISSILE  5
#define DMG_SLAM     12
#define DMG_CIV      5
#define CORE_DMG     4
#define VISOR_DMG    6
#define CANNON_DMG   3
#define CANNON_HP    8
#define CHARGE_NEED_BASE 50
#define CHARGE_NEED_PER  25

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }
static int in_fight(Game *g) { return g->state == ST_FIGHT && !g->boss_dead; }

/* world (lateral wx, ahead d) -> screen. d = 0 at the camera / hood. */
static float proj_k(float d) { return 30.0f / (30.0f + (d < -4 ? -4 : d)); }
static float proj_y(float d) { return 480.0f - (480.0f - HY) * (d < 0 ? 0 : d / (d + 30.0f)); }
static float proj_x(float wx, float d) { return CX + wx * proj_k(d) * 11.0f; }

static unsigned whash(int n) {
    unsigned x = (unsigned)(n * 2654435761u);
    x ^= x >> 13; x *= 1274126177u; x ^= x >> 16;
    return x;
}

/* ------------------------------------------------------------------ spawns */
static float enemy_head_y(const Enemy *e) {
    return e->gy - lerpf(38.0f, 74.0f, e->expose) * e->s;
}
static void enemy_center(const Enemy *e, float *x, float *y) {
    *x = e->x; *y = e->gy - 56.0f * e->s;
}

static void queue_spawn(int type, int slot, float delay) {
    if (R.queue_n >= 8) return;
    R.queue[R.queue_n++] = (struct SpawnCmd){type, slot, delay, 0};
}

static void spawn_enemy(Game *g, int type, int slot) {
    (void)g;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (e->active) continue;
        static const u32 SHIRTS[7] = {0xC04040FF, 0x4060C0FF, 0x50A050FF, 0xD08020FF,
                                      0x8A4FA0FF, 0xE8E0C8FF, 0x30A0A0FF};
        static const u32 SKINS[4] = {0xF0C8A0FF, 0xD8A878FF, 0xB07848FF, 0x8A5A38FF};
        *e = (Enemy){0};
        e->active = 1; e->type = type; e->slot = slot;
        e->seed = frand(0, 100);
        e->shirt = SHIRTS[(int)e->seed % 7];
        e->skin = SKINS[(int)(e->seed * 1.7f) % 4];
        e->hair = frand(0, 1) < 0.5f ? 0x302418FF : 0xD8D8D8FF;
        e->x = SLOT_X[slot];
        float d = SLOT_D[slot];
        e->gy = proj_y(d) + 6;
        e->s = clampf(proj_k(d) * 1.85f, 0.8f, 1.25f) * (type == T_BRUTE ? 1.22f : 1.0f);
        e->hp = e->hp_max = E_HP[type];
        e->state = E_DUCK; e->t = 0;
        e->dur = frand(0.5f, 1.2f);
        e->aim_dur = AIM_T[type] / (1.0f + 0.10f * (nplayers(g) - 1));
        if (type == T_CIV) { e->state = E_RISE; e->dur = 0.5f; }
        return;
    }
}

static void setup_sector(Game *g, int sector) {
    R.queue_n = 0;
    int np = nplayers(g);
    if (sector == 0) {
        queue_spawn(T_PISTOL, 1, 0); queue_spawn(T_PISTOL, 2, 0.4f);
        queue_spawn(T_PISTOL, 0, 1.4f); queue_spawn(T_PISTOL, 3, 2.6f);
    } else if (sector == 1) {
        queue_spawn(T_PISTOL, 0, 0); queue_spawn(T_TOSSER, 3, 0.6f);
        queue_spawn(T_CIV, 1, 1.0f); queue_spawn(T_PISTOL, 2, 2.0f);
        if (np >= 3) queue_spawn(T_PISTOL, 1, 5.0f);
    } else if (sector == 2) {
        queue_spawn(T_BRUTE, 1, 0); queue_spawn(T_PISTOL, 3, 0.5f);
        queue_spawn(T_TOSSER, 0, 1.2f); queue_spawn(T_CIV, 2, 1.6f);
        queue_spawn(T_PISTOL, 2, 7.0f);
        if (np >= 3) queue_spawn(T_PISTOL, 2, 5.0f);
    }
    (void)g;
}

/* ----------------------------------------------------------------- firing */
static void enemy_fire(Game *g, Enemy *e) {
    float px, py;
    int who = game_nearest_player(g, e->x, e->gy, &px, &py);
    if (who >= 0) { e->aim_tx = px; e->aim_ty = py; }
    float hx = e->x + 10 * e->s, hy = enemy_head_y(e) + 14 * e->s;
    if (e->type == T_PISTOL) {
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  30, 30, 1, E_DMG[e->type], 0xFFE8A0FF);
        if (p) { p->target_pl = who; p->splat = 0xA08860C0; }
    } else if (e->type == T_TOSSER) {
        Proj *p = game_spawn_proj(g, hx, hy - 14 * e->s, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  150, 26, 2, E_DMG[e->type], 0x60C040FF);
        if (p) { p->target_pl = who; p->kind = PK_GRENADE; p->splat = 0xA08050C0; }
        game_popup(g, e->x, enemy_head_y(e) - 26, 0xFFC040FF, "GRENADE!");
    } else if (e->type == T_BRUTE) {
        for (int k = -1; k <= 1; k++) {
            Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx + k * 65, e->aim_ty + (k ? 18 : 0),
                                      E_DZ[e->type] * frand(0.92f, 1.05f), 40, 26, 1, E_DMG[e->type], 0xFFA060FF);
            if (p) { p->target_pl = k ? -1 : who; p->kind = PK_SHELL; p->splat = 0xA08050C0; }
        }
        game_shake(g, 5);
    }
    e->fired_once = 1;
}

static void robot_pose(float *cx, float *feet, float *rs) {
    *rs = R.r_rs;
    *feet = 432.0f + (R.r_rs - 1.0f) * 78.0f;
    *cx = R.r_x;
    if (R.rstate == RB_STUN) *cx += sinf(R.t * 22) * 2;
}
static void robot_weak(float cx, float feet, float rs, float *core_x, float *core_y,
                       float *visor_x, float *visor_y, float can_x[2], float can_y[2]) {
    float hip = feet - 78 * rs;
    *core_x = cx; *core_y = hip - 46 * rs;
    *visor_x = cx; *visor_y = hip - 100 * rs;
    can_x[0] = cx - 52 * rs; can_y[0] = hip - 88 * rs;
    can_x[1] = cx + 52 * rs; can_y[1] = hip - 88 * rs;
}

/* ------------------------------------------------------------------ init */
static void rail_init(Game *g) {
    memset(&R, 0, sizeof R);
    art_load_bg(ART_BG_KRAKEN); art_load_bg(ART_BG_MEGAJAW); art_load_bg(ART_BG_GRINDZ); /* all three stops' backdrops, kept for crossfades */
    R.mode = R_STOP; R.sector = 0; R.cam_z = SECTOR_Z[0];
    R.phase = 1; R.r_rs = 1.0f; R.r_x = CX;
    setup_sector(g, 0);
    game_banner(g, "STREET SWEEP!", 3.0f);
}

/* ---------------------------------------------------------------- enemies */
static void set_estate(Enemy *e, int st, float dur) { e->state = st; e->t = 0; e->dur = dur; }

static void ko_enemy(Game *g, Enemy *e, int player, int headshot) {
    e->state = E_KO; e->t = 0; e->ko_t = 0;
    float hx = e->x, hy = enemy_head_y(e) - 6;
    sound_play_at(headshot ? SFX_HEADSHOT : SFX_POP, hx);
    if (headshot && player >= 0 && player < MAX_PLAYERS) g->pl[player].headshots++;
    int dmg = KO_DMG[e->type] + (headshot ? 3 : 0);
    game_damage_boss(g, player, dmg, hx, hy);
    game_add_score(g, player, headshot ? 300 : 120, hx, hy - 26, NULL);
    game_add_overdrive(g, headshot ? 8.0f : 3.5f);
    game_popup(g, hx, hy - 26, headshot ? 0xFFE040FF : 0x60FF60FF,
               headshot ? "HEADSHOT!" : "DOWN!");
    game_particles(g, hx, hy, 10, e->shirt, 200, 5, 300);
    game_spark(g, hx, hy, 30);
    if (headshot) game_hitstop(g, 0.05f);
}

static void update_enemy(Game *g, Enemy *e, float dt) {
    if (e->hurt > 0) e->hurt -= dt;
    e->t += dt;
    int fighting = in_fight(g) && (R.mode == R_STOP || R.mode == R_BOSS);
    if (g->boss_dead && e->state != E_KO) { e->state = E_FLEE; e->t = 0; }

    switch (e->state) {
    case E_WAIT: case E_KO: case E_FLEE:
        e->ko_t += dt;
        if (e->state == E_FLEE) {
            e->expose = fmaxf(0.85f - e->ko_t * 1.2f, 0);
            e->x += (e->x < CX ? -90 : 90) * dt * e->s;
            if (e->ko_t > 1.4f) e->active = 0;
        } else if (e->state == E_KO && e->ko_t > 1.1f) e->active = 0;
        break;
    case E_DUCK:
        e->expose = clampf(e->expose - dt * 3.2f, 0, 1);
        if (e->t >= e->dur) {
            float up = e->type == T_BRUTE ? 0.45f : 0.35f;
            set_estate(e, E_RISE, up);
            if (e->type == T_CIV) e->expose = 1;
        }
        break;
    case E_RISE:
        e->expose = clampf(e->expose + dt / e->dur, 0, 1);
        if (e->t >= e->dur) {
            if (e->type == T_CIV) { e->state = E_AIM; e->t = 0; e->dur = frand(2.5f, 4.5f); }
            else {
                set_estate(e, E_AIM, e->aim_dur * frand(0.9f, 1.15f) * (e->fired_once ? 0.75f : 1.0f));
                game_warn(g);
                float px, py;
                if (game_nearest_player(g, e->x, e->gy, &px, &py) >= 0) {
                    e->aim_tx = px; e->aim_ty = py;
                } else { e->aim_tx = frand(140, 500); e->aim_ty = frand(240, 400); }
            }
        }
        break;
    case E_AIM:
        if (e->type == T_CIV) {
            if (e->t >= e->dur) set_estate(e, E_BACK, 0.4f);
            break;
        }
        /* keep a loose track on the nearest player while aiming */
        if (fighting) {
            float px, py;
            if (game_nearest_player(g, e->x, e->gy, &px, &py) >= 0) {
                e->aim_tx = lerpf(e->aim_tx, px, clampf(dt * 1.2f, 0, 1));
                e->aim_ty = lerpf(e->aim_ty, py, clampf(dt * 1.2f, 0, 1));
            }
        }
        if (e->t >= e->dur) {
            if (fighting) enemy_fire(g, e);
            set_estate(e, E_BACK, 0.45f);
        }
        break;
    case E_BACK:
        e->expose = clampf(e->expose - dt * 3.0f, 0, 1);
        if (e->t >= e->dur) {
            set_estate(e, E_DUCK, frand(0.6f, 1.5f) * (e->type == T_BRUTE ? 1.3f : 1.0f) *
                              (e->fired_once ? 0.55f : 1.0f) * (1.0f - 0.12f * R.sector));
        }
        break;
    }
    (void)fighting;
}

static int sector_alive(void) {
    for (int i = 0; i < R.queue_n; i++)
        if (R.queue[i].type != T_CIV) return 1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (e->active && e->type != T_CIV && e->state != E_KO && e->state != E_FLEE) return 1;
    }
    return 0;
}
static int sector_left(void) { /* hostiles still to clear (civilians don't count) */
    int n = 0;
    for (int i = 0; i < R.queue_n; i++) if (R.queue[i].type != T_CIV) n++;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (e->active && e->type != T_CIV && e->state != E_KO && e->state != E_FLEE) n++;
    }
    return n;
}

/* ------------------------------------------------------------------ robot */
static void rset(int st) { R.rstate = st; R.rst = 0; R.volley_t = 0; }
static void robot_fire_shell(Game *g, int side) {
    float cx, feet, rs; robot_pose(&cx, &feet, &rs);
    float cor_x, cor_y, vis_x, vis_y, can_x[2], can_y[2];
    robot_weak(cx, feet, rs, &cor_x, &cor_y, &vis_x, &vis_y, can_x, can_y);
    float px, py;
    int who = game_nearest_player(g, cx, feet - 100, &px, &py);
    if (who < 0) { px = frand(140, 500); py = frand(260, 400); }
    Proj *p = game_spawn_proj(g, can_x[side], can_y[side], px + frand(-30, 30), py,
                              0.52f, 25, 30, 1, DMG_SHELL, 0xFF9040FF);
    if (p) { p->target_pl = who; p->kind = PK_SHELL; p->splat = 0xB08050C0; }
    game_particles(g, can_x[side], can_y[side], 8, 0xFFC060FF, 220, 5, 100);
    game_shake(g, 3);
}
static void robot_fire_missile(Game *g, int side) {
    float cx, feet, rs; robot_pose(&cx, &feet, &rs);
    float cor_x, cor_y, vis_x, vis_y, can_x[2], can_y[2];
    robot_weak(cx, feet, rs, &cor_x, &cor_y, &vis_x, &vis_y, can_x, can_y);
    float px, py;
    int who = game_nearest_player(g, cx, feet - 100, &px, &py);
    if (who < 0) { px = frand(140, 500); py = frand(260, 400); }
    float sx = cx + (side ? 66 : -66) * rs, sy = feet - 180 * rs;
    Proj *p = game_spawn_proj(g, sx, sy, px + (side ? 55 : -55), py, 0.40f,
                              130, 27, 1, DMG_MISSILE, 0xE04838FF);
    if (p) { p->target_pl = who; p->kind = PK_MISSILE; p->splat = 0xB08050C0; }
}

static void begin_robot_attack(Game *g) {
    game_warn(g);
    int can_alive = R.cannon_hp[0] > 0 || R.cannon_hp[1] > 0;
    int roll = rand() % 100, charge = 0;
    float px, py;
    game_nearest_player(g, R.r_x, 300, &px, &py);
    if (R.phase >= 3) charge = roll >= 62;               /* ~38% charges in phase 3 */
    else if (R.phase == 2 && roll >= 82) charge = 1;     /* rare in phase 2 */
    if (charge) {
        R.charge_dmg = 0;
        R.last_charge_pl = -1;
        rset(RB_TELE_CHARGE);
        game_popup(g, R.r_x, 150, 0xFF4040FF, "CHARGE!");
        game_banner(g, "IT'S CHARGING - HIT THE CORE!", 1.6f);
    } else if (R.phase >= 2 && (!can_alive || roll < 42)) {
        R.volley_left = 3; R.volley_side = rand() & 1;
        rset(RB_TELE_MISSILE);
    } else if (can_alive) {
        R.volley_left = 2 + (R.phase >= 2 ? 1 : 0) + (R.phase >= 3 && (rand() & 1));
        R.volley_side = rand() & 1;
        rset(RB_TELE_VOLLEY);
    } else {
        R.volley_left = 2; R.volley_side = 0;
        rset(RB_TELE_MISSILE);
    }
    (void)g;
}

static void update_robot(Game *g, float dt) {
    if (!R.robot_up) return;
    if (R.hurt > 0) R.hurt -= dt;
    for (int w = 0; w < 2; w++) {
        if (R.cannon_hp[w] <= 0 && (R.cannon_dead[w] -= dt) <= 0 && !g->boss_dead)
            R.cannon_hp[w] = CANNON_HP;
    }
    if (g->boss_dead) {
        R.dead_t += dt;
        R.r_rs = lerpf(R.r_rs, 0.82f, clampf(dt * 1.5f, 0, 1));
        if (rand() % 3 == 0) {
            float cx, feet, rs; robot_pose(&cx, &feet, &rs);
            game_particles(g, cx + frand(-50, 50) * rs, feet - frand(40, 190) * rs, 8,
                           rand() & 1 ? 0xFF8040FF : 0xFFD0A0FF, 240, 6, -60);
        }
        return;
    }
    int fighting = in_fight(g);
    R.rst += dt;
    float strafe_speed = R.phase >= 3 ? 0.52f : 0.38f;
    /* strafe in idle-ish states */
    if (R.rstate == RB_IDLE || R.rstate == RB_TELE_VOLLEY || R.rstate == RB_TELE_MISSILE)
        R.r_x = CX + sinf(R.t * strafe_speed) * 92;

    switch (R.rstate) {
    case RB_IDLE:
        R.r_rs = lerpf(R.r_rs, 1.0f, clampf(dt * 3, 0, 1));
        if (fighting) {
            R.atk_timer -= dt;
            if (R.atk_timer <= 0) begin_robot_attack(g);
        }
        break;
    case RB_TELE_VOLLEY:
        if (R.rst >= 0.7f) { R.rstate = RB_VOLLEY; R.rst = 0; R.volley_t = 0; }
        break;
    case RB_VOLLEY:
        R.volley_t -= dt;
        if (R.volley_t <= 0) {
            int side = R.volley_side;
            if (R.cannon_hp[side] <= 0) side = 1 - side;
            if (R.cannon_hp[side] > 0) robot_fire_shell(g, side);
            R.volley_side = 1 - R.volley_side;
            R.volley_left--; R.volley_t = R.phase >= 3 ? 0.22f : 0.32f;
            game_rumble(g, -1, 0.06f);
            if (R.volley_left <= 0) {
                rset(RB_IDLE);
                float every[4] = {0, 2.6f, 2.2f, 1.8f};
                R.atk_timer = every[R.phase] * frand(0.85f, 1.15f);
            }
        }
        break;
    case RB_TELE_MISSILE:
        if (R.rst >= 0.6f) { R.rstate = RB_MISSILE; R.rst = 0; R.volley_t = 0; }
        break;
    case RB_MISSILE:
        R.volley_t -= dt;
        if (R.volley_t <= 0) {
            robot_fire_missile(g, R.volley_side);
            game_popup(g, R.r_x, 140, 0xFFC040FF, "MISSILE!");
            R.volley_side = 1 - R.volley_side;
            R.volley_left--; R.volley_t = 0.3f;
            if (R.volley_left <= 0) {
                rset(RB_IDLE);
                float every[4] = {0, 2.6f, 2.2f, 1.8f};
                R.atk_timer = every[R.phase] * frand(0.85f, 1.15f);
            }
        }
        break;
    case RB_TELE_CHARGE:
        R.r_rs = lerpf(R.r_rs, 0.92f, clampf(dt * 6, 0, 1)); /* crouch */
        if (R.rst >= 0.8f) { R.rstate = RB_CHARGE; R.rst = 0; game_rumble(g, -1, 0.3f); }
        break;
    case RB_CHARGE: {
        float u = clampf(R.rst / 1.5f, 0, 1);
        R.r_rs = lerpf(0.92f, 1.48f, ease(u));
        R.r_x = lerpf(R.r_x, CX + frand(-4, 4), clampf(dt * 2, 0, 1));
        if (rand() % 2 == 0) {
            float cx, feet, rs; robot_pose(&cx, &feet, &rs);
            game_particles(g, cx + frand(-70, 70) * rs, feet, 2, 0xC8B898FF, 160, 5, 200);
        }
        int need = CHARGE_NEED_BASE + CHARGE_NEED_PER * (nplayers(g) - 1);
        if (R.charge_dmg >= need) {
            game_damage_boss(g, R.last_charge_pl, 18, R.r_x, 200);
            game_add_score(g, R.last_charge_pl, 600, R.r_x, 180, NULL);
            game_add_overdrive(g, 16.0f);
            game_popup(g, R.r_x, 150, 0x60FF60FF, "CHARGE STOPPED!");
            sound_play_at(SFX_BLOCK, R.r_x);
            game_hitstop(g, 0.1f); game_rumble(g, -1, 0.3f); game_shake(g, 10);
            game_spark(g, R.r_x, 235, 70);
            rset(RB_STUN);
        } else if (u >= 1) {
            sound_play_at(SFX_SLAM, R.r_x);
            game_damage_team(g, DMG_SLAM, R.r_x, 400);
            game_popup(g, R.r_x, 320, 0xFF6060FF, "SLAM!");
            game_shake(g, 18); game_hitstop(g, 0.08f); game_rumble(g, -1, 0.35f);
            float cx, feet, rs; robot_pose(&cx, &feet, &rs);
            game_particles(g, cx, feet, 30, 0xC8B898FF, 380, 7, 500);
            game_fx(g, SPR_SPLAT_DUST, cx, feet - 6, 150, 0.6f);
            rset(RB_SLAM);
        }
        break;
    }
    case RB_SLAM:
        R.r_rs = lerpf(1.52f, 1.0f, ease(clampf(R.rst / 0.55f, 0, 1)));
        if (R.rst >= 0.55f && R.rstate == RB_SLAM) {
            R.rstate = RB_IDLE; R.rst = 0;
            R.r_rs = 1.0f;
            float every[4] = {0, 2.6f, 2.2f, 1.8f};
            R.atk_timer = every[R.phase] * frand(1.0f, 1.3f);
        }
        break;
    case RB_STUN:
        R.r_rs = lerpf(R.r_rs, 1.0f, clampf(dt * 4, 0, 1));
        if (R.rst >= 2.0f) {
            rset(RB_IDLE);
            R.atk_timer = 1.2f;
        }
        break;
    }
}

/* ------------------------------------------------------------------ update */
static void rail_update(Game *g, float dt) {
    R.t += dt;
    int fighting = in_fight(g);

    /* spawns (run in the intro too, so sector 1 is dressed when the fight starts) */
    if (R.mode == R_STOP || R.mode == R_BOSS || g->state == ST_INTRO) {
        for (int i = R.queue_n - 1; i >= 0; i--) {
            R.queue[i].at += dt;
            if (R.queue[i].at >= R.queue[i].delay) {
                spawn_enemy(g, R.queue[i].type, R.queue[i].slot);
                R.queue[i] = R.queue[--R.queue_n];
            }
        }
    }
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active) update_enemy(g, &R.en[i], dt);
    update_robot(g, dt);

    if (g->boss_dead) {
        R.mode = R_DONE;
        R.cam_z = fminf(R.cam_z + 5 * dt, SECTOR_Z[SEC4] + 16);
        return;
    }

    /* robot phases + one reinforcement wave when it first gets alarmed */
    if (R.robot_up && fighting) {
        int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
        if (phase != R.phase) {
            R.phase = phase;
            game_banner(g, phase == 2 ? "MEGA ROBOT ALARMED!" : "MEGA ROBOT RAMPAGE!", 2.2f);
            game_shake(g, 12); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.35f);
            sound_play(SFX_ROAR);
            if (phase == 2 && !R.reinforced) {
                R.reinforced = 1;
                queue_spawn(T_PISTOL, 0, 0.5f);
                queue_spawn(T_PISTOL, 3, 1.6f);
                game_popup(g, CX, 130, 0xFFE040FF, "BACKUP!");
            }
        }
    }

    float target_vel = 0;
    switch (R.mode) {
    case R_STOP:
        if (fighting && !sector_alive()) {
            for (int i = 0; i < MAX_ENEMIES; i++) /* civilians scatter as you move on */
                if (R.en[i].active && R.en[i].type == T_CIV && R.en[i].state != E_FLEE) {
                    R.en[i].state = E_FLEE; R.en[i].t = 0; R.en[i].ko_t = 0;
                }
            R.mode = R_GO; R.go_t = 0.65f;
            /* Time Crisis scene-change auto-reload! */
            for (int i = 0; i < MAX_PLAYERS; i++) {
                if (!g->pl[i].joined) continue;
                weapons_refill(&g->pl[i]);
            }
            game_banner(g, "GO!", 0.9f);
            sound_play(SFX_BREACH);
        }
        break;
    case R_GO:
        if (R.go_t > 0) R.go_t -= dt;
        else { R.mode = R_MOVE; R.sector++; }
        if (R.mode == R_MOVE) target_vel = DRIVE_SPEED;
        break;
    case R_MOVE:
        target_vel = DRIVE_SPEED;
        if (rand() % 5 == 0)
            game_particles(g, CX + frand(-170, 170), 476, 1, 0xC8C0B080, 36, 3, -50);
        if (R.cam_z >= SECTOR_Z[R.sector]) {
            R.cam_z = SECTOR_Z[R.sector]; R.vel = 0;
            if (R.sector == SEC4) {
                R.mode = R_BOSS; R.robot_up = 1;
                R.cannon_hp[0] = R.cannon_hp[1] = CANNON_HP;
                R.cannon_dead[0] = R.cannon_dead[1] = 0;
                R.phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
                R.atk_timer = 2.4f; R.rstate = RB_IDLE; R.rst = 0;
                game_banner(g, "MEGA ROBOT!", 2.4f);
                game_shake(g, 14); game_rumble(g, -1, 0.4f); game_hitstop(g, 0.08f);
                sound_play(SFX_BITE);
            } else {
                R.mode = R_STOP;
                setup_sector(g, R.sector);
                game_banner(g, R.sector == 0 ? "SECTOR 1 - THE PIER!" : (R.sector == 1 ? "SECTOR 2 - UNISPHERE!" : "SECTOR 3 - SKATEPARK!"), 1.6f);
                game_shake(g, 6); game_rumble(g, -1, 0.2f);
            }
        }
        break;
    default: break;
    }
    if (R.mode == R_MOVE || (R.mode == R_GO && R.go_t <= 0)) {
        float accel = target_vel > R.vel ? 16.0f : 30.0f;
        R.vel += clampf(target_vel - R.vel, -accel * dt, accel * dt);
        if (R.mode == R_MOVE) R.cam_z += R.vel * dt;
    } else {
        R.vel = lerpf(R.vel, 0, clampf(dt * 8, 0, 1));
    }
}

/* ------------------------------------------------------------------- draw */
static void poly4(float x1, float y1, float x2, float y2, float x3, float y3,
                  float x4, float y4, u32 c) {
    guVector v[4] = {{x1, y1, 0}, {x2, y2, 0}, {x3, y3, 0}, {x4, y4, 0}};
    u32 cc[4] = {c, c, c, c};
    GRRLIB_NGoneFilled(v, cc, 4);
}

static void draw_street_back(Game *g) {
    (void)g;
    float vm = view_margin;
    float bob = (R.mode == R_MOVE) ? sinf(R.t * 17) * 1.3f * (R.vel / DRIVE_SPEED) : 0;
    /* sky */
    grad_rect(-vm, -4, SCREEN_W + 2 * vm, HY + 6, 0x5FA8E8FF, 0xDFF2FFFF);
    disc(548, 50, 26, col_alpha(0xFFF0B0FF, 0.9f));
    glow(548, 50, 60, col_alpha(0xFFE8A0FF, 0.5f));
    for (int i = 0; i < 5; i++) {
        float cxp = fmodf(i * 173 + R.t * 3 - R.cam_z * 0.4f + 900, 820) - 90;
        float cyp = 34 + (i * 37) % 62;
        ellipse(cxp, cyp, 42, 11, col_alpha(0xFFFFFFFF, 0.75f));
        ellipse(cxp + 22, cyp - 6, 26, 9, col_alpha(0xFFFFFFFF, 0.75f));
    }
    /* distant skyline (slow parallax) */
    float shift = fmodf(R.cam_z * 0.35f, 44.0f);
    for (int i = -1; i < 18; i++) {
        unsigned h = whash(i + 700);
        float bw = 40 + (h % 3) * 8, bh = 16 + (h % 5) * 7;
        float bx = i * 44 - shift;
        rect(bx - 2, HY - bh, bw, bh + 2, 0x71809CFF);
        rect(bx + 3, HY - bh + 5, 4, 5, 0xAFC4E0FF);
        rect(bx + bw - 9, HY - bh + 5, 4, 5, 0xAFC4E0FF);
    }
    rect(-vm, HY - 4, SCREEN_W + 2 * vm, 8, 0x8B939EFF);
    /* ground base, then sidewalks + road */
    rect(-vm, HY, SCREEN_W + 2 * vm, 482 - HY, 0x99A0A6FF);
    poly4(CX - 150, HY, CX + 150, HY, CX + 520 + vm, 484, CX - 520 - vm, 484, 0xA8ADB2FF);
    poly4(CX - 96, HY, CX + 96, HY, CX + 400 + vm, 484, CX - 400 - vm, 484, 0x4C4F57FF);
    /* crosswalks at each sector stop */
    for (int s = 0; s < SEC_COUNT; s++) {
        float d = SECTOR_Z[s] - R.cam_z;
        if (d < -2 || d > 230) continue;
        for (int row = -1; row <= 1; row += 2) {
            float dd = d + row * 1.8f;
            if (dd < -1) continue;
            float y = proj_y(dd) + bob;
            for (float wx = -13; wx < 13; wx += 4.5f) {
                float x1 = proj_x(wx, dd), x2 = proj_x(wx + 2.6f, dd);
                thick_line(x1, y, x2, y, fmaxf(proj_k(dd) * 7.0f, 1.5f), col_alpha(0xFFFFFFFF, 0.85f));
            }
        }
    }
    /* lane dashes scrolling with the car */
    float z0 = floorf((R.cam_z - 8) / 10.0f) * 10.0f;
    for (float wz = z0; wz < R.cam_z + 240; wz += 10) {
        float d1 = wz - R.cam_z, d2 = wz + 5 - R.cam_z;
        if (d2 < -2) continue;
        float x1 = proj_x(0, d1), y1 = proj_y(d1) + bob;
        float x2 = proj_x(0, d2), y2 = proj_y(d2) + bob;
        thick_line(x1, y1, x2, y2, fmaxf(proj_k(d1) * 9.0f, 1.2f), 0xE8C84AFF);
    }
    /* road edges */
    thick_line(proj_x(-14.5f, 0) - 400, 484, proj_x(-14.5f, 260), proj_y(260) + bob, 3, 0xE8E8E8FF);
    thick_line(proj_x(14.5f, 0) + 400, 484, proj_x(14.5f, 260), proj_y(260) + bob, 3, 0xE8E8E8FF);

    /* buildings, far to near */
    static const u32 PAL[5] = {0x9A5A48FF, 0xC8A878FF, 0x8A9098FF, 0x5A9088FF, 0xD8C8A8FF};
    float base = floorf(R.cam_z / 26.0f) * 26.0f;
    for (int i = 14; i >= 0; i--) {
        for (int side = -1; side <= 1; side += 2) {
            float d = base + i * 26 - R.cam_z + 13;
            if (d < -14 || d > 235) continue;
            unsigned h = whash((int)(base / 26) + i * 7 + (side > 0 ? 500 : 0));
            float gx = proj_x(side * 27.0f, d);
            float gy = proj_y(d) + bob;
            float w = 25 * proj_k(d) * 11 * 0.94f;
            float bh = (20 + (h % 5) * 7) * proj_k(d) * 11 * 0.55f;
            rect(gx - w / 2, gy - bh, w, bh, PAL[h % 5]);
            rect(gx - w / 2, gy - bh, w, fmaxf(bh * 0.08f, 2), PAL[(h % 5 + 2) % 5]);
            if (w > 30 && bh > 46) {
                int cols = (int)(w / 16), rows = (int)(bh / 18);
                for (int cy = 0; cy < rows; cy++)
                    for (int cx2 = 0; cx2 < cols; cx2++) {
                        if (whash(h + cy * 31 + cx2 * 7) % 3) continue;
                        rect(gx - w / 2 + 5 + cx2 * 16, gy - bh + 8 + cy * 18, 8, 10, 0xDFF0FFCC);
                    }
            }
            /* sidewalk front strip */
            rect(gx - w / 2, gy - 2, w, 5, 0x7E858EFF);
        }
    }
    /* lamp posts */
    float lbase = floorf((R.cam_z - 13) / 26.0f) * 26.0f + 13;
    for (int i = 10; i >= 0; i--) {
        for (int side = -1; side <= 1; side += 2) {
            float d = lbase + i * 26 - R.cam_z;
            if (d < -4 || d > 240) continue;
            float gx = proj_x(side * 17.0f, d), gy = proj_y(d) + bob;
            float lh = 13 * proj_k(d) * 11 * 0.55f;
            float lw = fmaxf(proj_k(d) * 3.2f, 1.0f);
            thick_line(gx, gy, gx, gy - lh, lw, 0x3A4048FF);
            thick_line(gx, gy - lh, gx - side * lh * 0.34f, gy - lh, lw, 0x3A4048FF);
            disc(gx - side * lh * 0.34f, gy - lh + 2, fmaxf(proj_k(d) * 5.0f, 1.5f), 0xFFE8B0FF);
        }
    }
}


/* Walking between areas: a code-drawn corridor (floor, scrolling props and
 * gate posts at the boundaries) runs in front of the painted backdrops,
 * which crossfade as you pass through a gate - one continuous walk from
 * the pier to the park to the skatepark to the street. */
static const float BOUND_Z[3] = {47.5f, 142.5f, 235.0f};
static const u32 AREA_FLOOR[4] = {0x8A6A44FF, 0xB0B4ACFF, 0xABAFB2FF, 0xA8ADB2FF};
static const u32 GATE_COL[3] = {0x6B4E2EFF, 0x2E5A28FF, 0x555A5EFF};
static int area_at(float z) { return z < BOUND_Z[0] ? 0 : (z < BOUND_Z[1] ? 1 : (z < BOUND_Z[2] ? 2 : 3)); }
static float stop_pan(int area) { return area == 0 ? -70.0f : 70.0f; }

static void draw_skyline_sky(void) {
    float vm = view_margin;
    grad_rect(-vm, -4, SCREEN_W + 2 * vm, HY + 6, 0x5FA8E8FF, 0xDFF2FFFF);
    float shift = fmodf(R.cam_z * 0.35f, 44.0f);
    for (int i = -1; i < 18; i++) {
        unsigned h = whash(i + 700);
        float bw = 40 + (h % 3) * 8, bh = 16 + (h % 5) * 7;
        float bx = i * 44 - shift;
        rect(bx - 2, HY - bh, bw, bh + 2, 0x71809CFF);
        rect(bx + 3, HY - bh + 5, 4, 5, 0xAFC4E0FF);
        rect(bx + bw - 9, HY - bh + 5, 4, 5, 0xAFC4E0FF);
    }
}

static void draw_lamps_walk(float bob) {
    float lbase = floorf((R.cam_z - 13) / 26.0f) * 26.0f + 13;
    for (int i = 10; i >= 0; i--) {
        for (int side = -1; side <= 1; side += 2) {
            float d = lbase + i * 26 - R.cam_z;
            if (d < -4 || d > 240) continue;
            float gx = proj_x(side * 17.0f, d), gy = proj_y(d) + bob;
            float lh = 13 * proj_k(d) * 11 * 0.5f;
            float lw = fmaxf(proj_k(d) * 3.0f, 1.0f);
            thick_line(gx, gy, gx, gy - lh, lw, 0x3A4048FF);
            thick_line(gx, gy - lh, gx - side * lh * 0.34f, gy - lh, lw, 0x3A4048FF);
            disc(gx - side * lh * 0.34f, gy - lh + 2, fmaxf(proj_k(d) * 5.0f, 1.5f), 0xFFE8B0FF);
        }
    }
}

static void draw_walk(void) {
    float bob = sinf(R.t * 9.0f) * 2.0f * clampf(R.vel / DRIVE_SPEED, 0, 1);
    int area = area_at(R.cam_z);
    u32 floorc = AREA_FLOOR[area];
    for (int b = 0; b < 3; b++)
        if (fabsf(R.cam_z - BOUND_Z[b]) < 14) {
            float f = clampf((R.cam_z - (BOUND_Z[b] - 14)) / 28.0f, 0, 1);
            f = f * f * (3 - 2 * f);
            floorc = col_lerp(AREA_FLOOR[area_at(BOUND_Z[b] - 1)], AREA_FLOOR[area_at(BOUND_Z[b] + 1)], f);
        }
    poly4(CX - 150, HY, CX + 150, HY, CX + 520 + view_margin, 484, CX - 520 - view_margin, 484, floorc);
    float z0 = floorf((R.cam_z - 4) / 8.0f) * 8.0f;
    for (float wz = z0; wz < R.cam_z + 200; wz += 8) {
        float d = wz - R.cam_z;
        if (d < -2) continue;
        float y = proj_y(d) + bob;
        thick_line(proj_x(-14, d), y, proj_x(14, d), y, fmaxf(proj_k(d) * 6.0f, 1.2f), col_alpha(0x000000FF, 0.28f));
    }
    thick_line(proj_x(-14.5f, 0) - 400, 484, proj_x(-14.5f, 220), proj_y(220) + bob, 3, col_alpha(0xFFFFFFFF, 0.8f));
    thick_line(proj_x(14.5f, 0) + 400, 484, proj_x(14.5f, 220), proj_y(220) + bob, 3, col_alpha(0xFFFFFFFF, 0.8f));

    if (area == 0) { /* pier posts with life rings */
        float b0 = floorf((R.cam_z - 6) / 14.0f) * 14.0f;
        for (int i = 14; i >= 0; i--)
            for (int side = -1; side <= 1; side += 2) {
                float d = b0 + i * 14 - R.cam_z;
                if (d < 1 || d > 190) continue;
                float gx = proj_x(side * 16.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
                float h = 15 * k * 11 * 0.32f;
                thick_line(gx, gy, gx, gy - h, fmaxf(k * 9, 1.5f), 0x6B4E2EFF);
                if (i % 3 == 0) ring(gx - side * 8 * k, gy - h + 12 * k, fmaxf(k * 8, 2.0f), 0xF0F0E8FF, 2);
            }
    } else if (area == 1) { /* park trees + lamps */
        float b0 = floorf((R.cam_z - 8) / 18.0f) * 18.0f;
        for (int i = 10; i >= 0; i--) {
            float d = b0 + i * 18 - R.cam_z;
            if (d < 1 || d > 190) continue;
            int side = (i % 2) ? 1 : -1;
            float gx = proj_x(side * 18.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float th = 12 * k * 11 * 0.32f;
            thick_line(gx, gy, gx, gy - th, fmaxf(k * 6, 1.2f), 0x6B4E2EFF);
            disc(gx, gy - th - 6 * k, 10 * k + 2, 0x3E7030FF);
            disc(gx - 7 * k, gy - th, 7 * k + 1.5f, 0x35702CFF);
            disc(gx + 7 * k, gy - th, 7 * k + 1.5f, 0x47853AFF);
        }
        draw_lamps_walk(bob);
    } else if (area == 2) { /* skatepark fence */
        for (int side = -1; side <= 1; side += 2) {
            float xn = proj_x(side * 17.0f, 1), yn = proj_y(1) + bob;
            float xf = proj_x(side * 17.0f, 150), yf = proj_y(150) + bob;
            float hn = 9 * proj_k(1) * 11 * 0.32f, hf = 9 * proj_k(150) * 11 * 0.32f;
            thick_line(xn, yn - hn, xf, yf - hf, 2.5f, 0x7E858EFF);
            thick_line(xn, yn - hn * 0.55f, xf, yf - hf * 0.55f, 2.0f, 0x9AA0A6FF);
        }
        float b0 = floorf((R.cam_z - 6) / 12.0f) * 12.0f;
        for (int i = 16; i >= 0; i--)
            for (int side = -1; side <= 1; side += 2) {
                float d = b0 + i * 12 - R.cam_z;
                if (d < 1 || d > 190) continue;
                float gx = proj_x(side * 17.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
                thick_line(gx, gy, gx, gy - 9 * k * 11 * 0.32f, fmaxf(k * 7, 1.2f), 0x6E747AFF);
            }
    } else { /* street: buildings + lamps */
        static const u32 PAL[5] = {0x9A5A48FF, 0xC8A878FF, 0x8A9098FF, 0x5A9088FF, 0xD8C8A8FF};
        float base = floorf(R.cam_z / 26.0f) * 26.0f;
        for (int i = 14; i >= 0; i--)
            for (int side = -1; side <= 1; side += 2) {
                float d = base + i * 26 - R.cam_z + 13;
                if (d < -14 || d > 235) continue;
                unsigned h = whash((int)(base / 26) + i * 7 + (side > 0 ? 500 : 0));
                float gx = proj_x(side * 27.0f, d), gy = proj_y(d) + bob;
                float w = 25 * proj_k(d) * 11 * 0.94f;
                float bh = (20 + (h % 5) * 7) * proj_k(d) * 11 * 0.55f;
                rect(gx - w / 2, gy - bh, w, bh, PAL[h % 5]);
                rect(gx - w / 2, gy - bh, w, fmaxf(bh * 0.08f, 2), PAL[(h % 5 + 2) % 5]);
                if (w > 30 && bh > 46)
                    for (int cy = 0; cy < (int)(bh / 18); cy++)
                        for (int cx2 = 0; cx2 < (int)(w / 16); cx2++) {
                            if (whash(h + cy * 31 + cx2 * 7) % 3) continue;
                            rect(gx - w / 2 + 5 + cx2 * 16, gy - bh + 8 + cy * 18, 8, 10, 0xDFF0FFCC);
                        }
            }
        draw_lamps_walk(bob);
    }
    /* gate posts marking each area boundary */
    for (int b = 0; b < 3; b++) {
        float gd = BOUND_Z[b] - R.cam_z;
        if (gd < -3 || gd > 45) continue;
        float dd = gd < 0 ? 0 : gd;
        float k = proj_k(dd);
        float gy = proj_y(dd) + bob;
        float x1 = proj_x(-13.0f, dd), x2 = proj_x(13.0f, dd);
        float top = gy - 27 * k * 11 * 0.5f;
        float wdt = fmaxf(k * 26, 3.0f);
        thick_line(x1, gy, x1, top, wdt, GATE_COL[b]);
        thick_line(x2, gy, x2, top, wdt, GATE_COL[b]);
        thick_line(x1, top, x2, top, fmaxf(k * 18, 2.5f), GATE_COL[b]);
    }
}

/* Foreground deck at a stop, so the cover slots sit on the location's ground
 * rather than on the painting's own (registered-to-that-boss) floor. */
static void draw_deck(int sector) {
    float vm = view_margin;
    if (sector == 0) { /* pier planks */
        rect(-vm, 372, SCREEN_W + 2 * vm, 110, 0x8A6A44FF);
        thick_line(-vm, 372, SCREEN_W + vm, 372, 4, 0xB8874AFF);
        for (float y = 390; y < 482; y += 18)
            thick_line(-vm, y, SCREEN_W + vm, y, 2, col_alpha(0x5E3F20FF, 0.7f));
        for (int row2 = 0; row2 < 6; row2++) {
            float y = 372 + row2 * 18;
            float off = (row2 % 2) * 45;
            for (float x = -vm + off; x < SCREEN_W + vm; x += 90)
                thick_line(x, y + 2, x, y + 17, 2, col_alpha(0x5E3F20FF, 0.7f));
        }
        rect(36, 338, 11, 38, 0x6B4E2EFF); disc(41, 338, 8, 0x8A6A44FF);
        rect(594, 338, 11, 38, 0x6B4E2EFF); disc(599, 338, 8, 0x8A6A44FF);
    } else if (sector == 1) { /* park pavement + flowerbed */
        rect(-vm, 384, SCREEN_W + 2 * vm, 98, 0xB0B4ACFF);
        thick_line(-vm, 384, SCREEN_W + vm, 384, 4, 0xDCE0D0FF);
        for (float x = -vm + 20; x < SCREEN_W + vm; x += 80)
            thick_line(x, 396, x, 482, 2, col_alpha(0x7E858EFF, 0.8f));
        thick_line(-vm, 428, SCREEN_W + vm, 428, 2, col_alpha(0x7E858EFF, 0.8f));
        rect(-vm, 384, SCREEN_W + 2 * vm, 13, 0x3E7030FF);
        for (int i = 0; i < 26; i++) {
            float fx = -vm + i * 27 + (whash(i) % 13);
            disc(fx, 392, 2.6f, i % 3 ? 0xFF8FB0FF : 0xFFD85AFF);
        }
    } else { /* skatepark concrete */
        rect(-vm, 378, SCREEN_W + 2 * vm, 104, 0xABAFB2FF);
        thick_line(-vm, 378, SCREEN_W + vm, 378, 4, 0x6A6E72FF);
        for (float x = -vm + 30; x < SCREEN_W + vm; x += 86)
            thick_line(x, 382, x, 482, 2, col_alpha(0x7E858EFF, 0.45f));
        thick_line(-vm, 424, SCREEN_W + vm, 424, 2, col_alpha(0x7E858EFF, 0.45f));
    }
}

static void rail_draw_back(Game *g) {
    (void)g;
    if (R.sector >= SEC4 && R.mode != R_MOVE) { draw_street_back(g); return; }
    float pan;
    if (R.mode == R_MOVE && R.sector > 0) {
        float z0 = SECTOR_Z[R.sector - 1], z1 = SECTOR_Z[R.sector];
        float u = clampf((R.cam_z - z0) / (z1 - z0), 0, 1);
        pan = lerpf(stop_pan(area_at(z0)), stop_pan(area_at(z1)), u * u * (3 - 2 * u));
    } else pan = stop_pan(area_at(R.cam_z)) + sinf(R.t * 0.45f) * 10;
    int area = area_at(R.cam_z);
    int bout = -1;
    float bf = 0;
    for (int b = 0; b < 3; b++)
        if (fabsf(R.cam_z - BOUND_Z[b]) < 12) {
            bout = b;
            float f = clampf((R.cam_z - (BOUND_Z[b] - 12)) / 24.0f, 0, 1);
            bf = f * f * (3 - 2 * f);
        }
    if (bout >= 0) {
        draw_skyline_sky();
        int ao = area_at(BOUND_Z[bout] - 1), an = area_at(BOUND_Z[bout] + 1);
        if (ao < 3) art_bg_pan(LOC_BG[ao], pan, col_alpha(WHITE, 1 - bf));
        if (an < 3) art_bg_pan(LOC_BG[an], pan, col_alpha(WHITE, bf));
    } else if (area < 3) art_bg_pan(LOC_BG[area], pan, WHITE);
    if (R.mode == R_MOVE) draw_walk();
    else draw_deck(area < 3 ? area : 2);
}

/* ------------------------------------------------------------------ actors */
static void draw_enemy(Game *g, Enemy *e) {
    float s = e->s;
    float fall = (e->state == E_KO) ? clampf(e->ko_t * 1.6f, 0, 1) : 0;
    float sink = fall * 52 * s;
    float hy = enemy_head_y(e) + sink;
    float fade = e->state == E_KO && e->ko_t > 0.75f ? clampf((1.1f - e->ko_t) / 0.35f, 0, 1) : 1;
    if (e->state == E_FLEE) fade = clampf(1.4f - e->ko_t, 0, 1) * 0.94f + 0.06f;
    u32 shirt = col_alpha(e->shirt, fade), skin = col_alpha(e->skin, fade);
    u32 hair = col_alpha(e->hair, fade);
    float tw = (e->type == T_BRUTE ? 21 : 17) * s;

    ellipse(e->x, e->gy + 3, 26 * s, 7 * s, col_alpha(0x00000066, fade));
    /* torso (the crate covers everything below its top edge) */
    float torso_y = hy + 10 * s;
    rect(e->x - tw, torso_y, tw * 2, 46 * s, shirt);
    disc(e->x - tw, torso_y + 4 * s, 7.5f * s, shirt);
    disc(e->x + tw, torso_y + 4 * s, 7.5f * s, shirt);
    if (e->type == T_BRUTE) rect(e->x - tw, torso_y + 6 * s, tw * 2, 24 * s, col_alpha(0x36343CFF, fade));
    if (e->type == T_CIV) rect(e->x - 5 * s, torso_y + 18 * s, 10 * s, 10 * s, col_alpha(0xFFE040FF, fade));
    /* head */
    disc(e->x, hy, 12.5f * s, skin);
    if (e->type == T_BRUTE) {
        ellipse(e->x, hy - 5 * s, 13 * s, 8 * s, col_alpha(0x4A4E58FF, fade));
        rect(e->x - 9 * s, hy - 1 * s, 18 * s, 4 * s, col_alpha(0x14161AFF, fade));
    } else if (e->type == T_CIV) {
        ellipse(e->x, hy - 6 * s, 12 * s, 7 * s, hair);
        disc(e->x + 10 * s, hy - 10 * s, 5 * s, hair);
    } else {
        ellipse(e->x, hy - 5 * s, 12 * s, 7 * s, hair);
        rect(e->x - 8 * s, hy - 1 * s, 16 * s, 3.5f * s, col_alpha(0x14161AFF, fade));
    }
    disc(e->x - 4 * s, hy + 5 * s, 1.8f * s, col_alpha(0x201818FF, fade));
    disc(e->x + 4 * s, hy + 5 * s, 1.8f * s, col_alpha(0x201818FF, fade));

    float gun_x = e->x + 13 * s, gun_y = hy + 13 * s;
    if (e->state == E_KO || e->state == E_FLEE) {
        /* arms flail / wave */
        float wv = sinf(R.t * 9 + e->seed) * 8 * s;
        thick_line(e->x - tw, torso_y + 6 * s, e->x - tw - 12 * s, torso_y - 14 * s + (e->state == E_FLEE ? wv : 0), 7 * s, shirt);
        thick_line(e->x + tw, torso_y + 6 * s, e->x + tw + 12 * s, torso_y - 14 * s - (e->state == E_FLEE ? wv : 0), 7 * s, shirt);
    } else if (e->type == T_CIV) {
        float wv = sinf(R.t * 10 + e->seed) * 7 * s;
        thick_line(e->x - tw, torso_y + 6 * s, e->x - tw - 11 * s, torso_y - 16 * s + wv, 7 * s, shirt);
        thick_line(e->x + tw, torso_y + 6 * s, e->x + tw + 11 * s, torso_y - 16 * s - wv, 7 * s, shirt);
    } else if (e->type == T_TOSSER && (e->state == E_AIM || e->state == E_RISE)) {
        thick_line(e->x + tw, torso_y + 6 * s, gun_x, gun_y, 7 * s, shirt);
        thick_line(e->x - tw, torso_y + 6 * s, e->x - 15 * s, hy - 17 * s, 7 * s, shirt);
        disc(e->x - 16 * s, hy - 19 * s, 6 * s, col_alpha(0x60C040FF, fade));
        rect(e->x - 18 * s, hy - 28 * s, 4 * s, 6 * s, col_alpha(0x3A3A3AFF, fade));
    } else {
        /* both hands on the gun, barrel toward the camera */
        thick_line(e->x - tw, torso_y + 6 * s, gun_x - 4 * s, gun_y + 3 * s, 7 * s, shirt);
        thick_line(e->x + tw, torso_y + 6 * s, gun_x, gun_y, 8 * s, shirt);
        float gw = (e->type == T_BRUTE ? 11 : 8) * s;
        rect(gun_x - 4 * s, gun_y - 4 * s, 16 * s, 8 * s, col_alpha(0x22242AFF, fade));
        disc(gun_x + 12 * s, gun_y, gw * 0.55f, col_alpha(0x101216FF, fade));
        disc(gun_x + 12 * s, gun_y, gw * 0.26f, col_alpha(0x555C66FF, fade));
    }
    if (e->hurt > 0) {
        rect(e->x - tw, torso_y, tw * 2, 46 * s, col_alpha(0xFFFFFFFF, 0.55f * fade));
        disc(e->x, hy, 12.5f * s, col_alpha(0xFFFFFFFF, 0.55f * fade));
    }
    if (e->state == E_KO) { /* stars */
        for (int k = 0; k < 3; k++) {
            float a = R.t * 6 + k * 2.1f + e->seed;
            spr(SPR_SPARK, e->x + cosf(a) * 17 * s, hy - 15 * s + sinf(a) * 5 * s, 5 * s, 1, a, col_alpha(0xFFE040FF, fade));
        }
    }
    if (e->state == E_AIM && e->type != T_CIV && in_fight(g)) {
        float u = e->dur > 0 ? clampf(e->t / e->dur, 0, 1) : 1;
        float wob = sinf(R.t * 13 + e->seed) * 5 * (1 - u);
        float tx = e->aim_tx + wob, ty = e->aim_ty + cosf(R.t * 11 + e->seed) * 4 * (1 - u);
        u32 lc = u < 0.45f ? 0x60E878FF : u < 0.78f ? 0xFFE040FF
               : (sinf(R.t * 28.0f) > 0 ? WHITE : 0xFF3830FF);
        thick_line(gun_x + 12 * s, gun_y, tx, ty, 1.6f, col_alpha(lc, 0.45f + 0.3f * u));
        /* Virtua Cop lock-on ring directly on the shooter */
        float rr = lerpf(32.0f, 10.0f, u) * s;
        ring(e->x, hy + 10 * s, rr, lc, u >= 0.78f ? 3 : 2);
        if (sinf(R.t * (10 + 20 * u)) > -0.2f)
            text_c(e->x, hy - 30 * s, 0.85f, lc, "!");
        bar(e->x - 16 * s, e->gy - 50 * s, 32 * s, 4, u, lc, 0x400000FF);
    }
    if (e->type == T_CIV && e->state != E_KO && e->state != E_FLEE && e->expose > 0.4f) {
        ring(e->x, hy + 14 * s, 26 * s, 0x60FF98AA, 2);
        text_c(e->x, hy - 28 * s, 0.5f, 0x7FE8FFFF, "DON'T SHOOT!");
    }
    if ((e->type == T_BRUTE || e->type == T_TOSSER) && e->hp < e->hp_max && e->state != E_KO)
        bar(e->x - 18 * s, hy - 24 * s, 36 * s, 4, e->hp / (float)e->hp_max, 0xFFC040FF, 0x402800FF);
    (void)fade;
}

static void draw_robot(Game *g) {
    if (!R.robot_up) return;
    float cx, feet, rs;
    robot_pose(&cx, &feet, &rs);
    float cor_x, cor_y, vis_x, vis_y, can_x[2], can_y[2];
    robot_weak(cx, feet, rs, &cor_x, &cor_y, &vis_x, &vis_y, can_x, can_y);
    float hip = feet - 78 * rs;
    float dead_lean = g->boss_dead ? clampf(R.dead_t * 0.5f, 0, 1) * 26 * rs : 0;
    float u_x = cx + dead_lean; /* upper body shifts as it topples */
    float lift = 0;
    if (R.rstate == RB_TELE_MISSILE) lift = ease(R.rst / 0.6f);
    else if (R.rstate == RB_MISSILE) lift = 1;
    else if (R.rstate == RB_TELE_VOLLEY || R.rstate == RB_VOLLEY) lift = 0.35f;
    else if (R.rstate == RB_CHARGE) lift = -0.3f;
    float tele = (R.rstate == RB_TELE_VOLLEY) ? ease(R.rst / 0.7f) : 0;
    if (R.rstate == RB_VOLLEY) tele = 1;
    float charging = (R.rstate == RB_TELE_CHARGE || R.rstate == RB_CHARGE);
    float step = (R.rstate == RB_CHARGE) ? sinf(R.t * 16) * 5 * rs : sinf(R.t * 3.2f) * 1.5f * rs;

    u32 gun = 0x8296ACFF, dark = 0x39434FFF, mid = 0x66788EFF, accent = 0xE07A28FF;
    if (R.phase >= 3 && !g->boss_dead) { gun = 0x9A7A72FF; accent = 0xFF4028FF; }
    if (R.hurt > 0) { gun = 0xC8D4E8FF; }

    ellipse(cx, feet + 6, 78 * rs, 13 * rs, 0x00000059);
    /* legs */
    for (int sd = -1; sd <= 1; sd += 2) {
        float stp = (sd < 0 ? step : -step);
        thick_line(cx + sd * 25 * rs, hip, cx + sd * 31 * rs, feet - 36 * rs + stp * 0.4f, 21 * rs, dark);
        disc(cx + sd * 31 * rs, feet - 36 * rs + stp * 0.4f, 11 * rs, mid);
        thick_line(cx + sd * 31 * rs, feet - 36 * rs + stp * 0.4f, cx + sd * 36 * rs, feet - 7 * rs + stp, 17 * rs, gun);
        rect(cx + sd * 36 * rs - 15 * rs, feet - 9 * rs + stp, 34 * rs, 10 * rs, dark);
    }
    /* pelvis + torso */
    rect(cx - 36 * rs, hip - 16 * rs, 72 * rs, 24 * rs, dark);
    rect(u_x - 47 * rs, hip - 80 * rs, 94 * rs, 70 * rs, gun);
    rect(u_x - 47 * rs, hip - 80 * rs, 94 * rs, 12 * rs, mid);
    rect(u_x - 34 * rs, hip - 62 * rs, 68 * rs, 44 * rs, mid);
    thick_line(u_x - 44 * rs, hip - 16 * rs, u_x - 30 * rs, hip - 60 * rs, 4 * rs, accent);
    thick_line(u_x + 44 * rs, hip - 16 * rs, u_x + 30 * rs, hip - 60 * rs, 4 * rs, accent);
    /* core */
    float pulse = 0.5f + 0.5f * sinf(R.t * (charging ? 22 : 6));
    u32 core_c = charging ? (sinf(R.t * 26) > 0 ? 0xFF3020FF : 0xFFD0B0FF)
                 : (R.rstate == RB_STUN ? 0xB08850FF : 0xFFB020FF);
    glow(cor_x + dead_lean, cor_y, 34 * rs, col_alpha(core_c, 0.55f + pulse * 0.3f));
    disc(cor_x + dead_lean, cor_y, 19 * rs, core_c);
    disc(cor_x + dead_lean, cor_y, 11 * rs, col_alpha(0xFFFFFFFF, 0.85f));
    ring(cor_x + dead_lean, cor_y, 24 * rs + pulse * 3, col_alpha(0xFFE040FF, 0.8f), 3);
    if (charging) {
        int need = CHARGE_NEED_BASE + CHARGE_NEED_PER * (nplayers(g) - 1);
        float f = clampf(R.charge_dmg / (float)need, 0, 1);
        bar(cor_x - 68 * rs, cor_y - 42 * rs, 136 * rs, 12, f, 0x60FF60FF, 0x003000FF);
        text_c(cor_x, cor_y - 66 * rs, 0.65f, 0x60FF60FF, "STOP IT!");
    }
    /* head */
    float head_y = hip - 100 * rs;
    rect(u_x - 23 * rs, head_y - 19 * rs, 46 * rs, 38 * rs, gun);
    rect(u_x - 23 * rs, head_y - 19 * rs, 46 * rs, 8 * rs, mid);
    u32 visor_c = R.rstate == RB_STUN ? 0x703828FF : 0xFF2A20FF;
    rect(u_x - 16 * rs, head_y - 6 * rs, 32 * rs, 9 * rs, visor_c);
    glow(vis_x + dead_lean, vis_y, 16 * rs, col_alpha(visor_c, 0.6f));
    ring(vis_x + dead_lean, vis_y, 14 * rs + pulse * 2, col_alpha(0xFF8840FF, 0.8f), 2);
    rect(u_x - 10 * rs, head_y + 10 * rs, 20 * rs, 4 * rs, dark);
    thick_line(u_x + 14 * rs, head_y - 19 * rs, u_x + 22 * rs, head_y - 34 * rs, 3 * rs, dark);
    disc(u_x + 22 * rs, head_y - 35 * rs, 4 * rs, accent);
    if (R.rstate == RB_STUN)
        for (int k = 0; k < 3; k++) {
            float a = R.t * 5 + k * 2.1f;
            spr(SPR_SPARK, u_x + dead_lean + cosf(a) * 26 * rs, head_y - 26 * rs + sinf(a) * 6 * rs, 6 * rs, 1, a, 0xFFE040FF);
        }
    /* arms + cannons */
    for (int sd = -1; sd <= 1; sd += 2) {
        int idx = sd < 0 ? 0 : 1;
        float sh_x = u_x + sd * 50 * rs, sh_y = hip - 68 * rs;
        float el_x = u_x + sd * 64 * rs, el_y = hip - 26 * rs - lift * 26 * rs;
        float fi_x = u_x + sd * 57 * rs, fi_y = hip + 10 * rs - lift * 92 * rs;
        if (R.rstate == RB_STUN) { el_y += 16 * rs; fi_y += 26 * rs; }
        thick_line(sh_x, sh_y, el_x, el_y, 19 * rs, gun);
        thick_line(el_x, el_y, fi_x, fi_y, 16 * rs, mid);
        disc(el_x, el_y, 9 * rs, dark);
        if (lift > 0.5f && (R.rstate == RB_TELE_MISSILE || R.rstate == RB_MISSILE)) {
            /* missile tubes on the forearm */
            rect(fi_x - 8 * rs, fi_y - 20 * rs, 16 * rs, 22 * rs, dark);
            disc(fi_x, fi_y - 20 * rs, 6 * rs, 0x181A20FF);
            disc(fi_x, fi_y - 20 * rs, 3 * rs, 0xE04838FF);
        } else {
            disc(fi_x, fi_y, 14 * rs, dark);
            disc(fi_x, fi_y, 9 * rs, mid);
        }
        /* shoulder cannon */
        float cnx = can_x[idx] + dead_lean, cny = can_y[idx];
        if (!g->boss_dead) {
            rect(cnx - 12 * rs, cny - 4 * rs, 24 * rs, 26 * rs, dark);
            rect(cnx - 12 * rs, cny - 4 * rs, 24 * rs, 8 * rs, gun);
            disc(cnx, cny + 2 * rs, 10 * rs, 0x14161AFF);
            if (R.cannon_hp[idx] > 0) {
                u32 mc = tele > 0 && sinf(R.t * 30) > 0 ? 0xFF5030FF : 0xFFA040FF;
                disc(cnx, cny + 2 * rs, (5 + tele * 3) * rs, mc);
                if (R.cannon_hp[idx] < CANNON_HP)
                    bar(cnx - 16 * rs, cny - 20 * rs, 32 * rs, 4, R.cannon_hp[idx] / (float)CANNON_HP, 0xFF9040FF, 0x401800FF);
            } else {
                text_c(cnx, cny - 22 * rs, 0.5f, 0x808890FF, "DOWN");
            }
        }
        disc(sh_x, sh_y, 16 * rs, mid);
        ring(sh_x, sh_y, 16 * rs, accent, 3);
    }
    if (g->boss_hit_flash > 0)
        rect(u_x - 47 * rs, hip - 80 * rs, 94 * rs, 70 * rs, col_alpha(0xFFFFFFFF, 0.28f));
}

/* Cover that belongs to the place: pier crates/barrels, park hedges and
 * barricades, skatepark ledges and cones, street crates at the finale. */
static void draw_cover(int sector, float sx, float gy, float s, int barrel) {
    if (sector == 1) { /* Unisphere park */
        if (barrel) {
            for (int k = -2; k <= 2; k++)
                disc(sx + k * 14 * s, gy - 20 * s, 16 * s, 0x2E6E28FF);
            for (int k = -2; k <= 2; k++)
                disc(sx + k * 14 * s - 4 * s, gy - 30 * s, 11 * s, 0x3E8A36FF);
            disc(sx - 18 * s, gy - 28 * s, 3 * s, 0xFF8FB0FF);
            disc(sx + 12 * s, gy - 34 * s, 3 * s, 0xFFD85AFF);
            disc(sx + 26 * s, gy - 22 * s, 3 * s, 0xFF8FB0FF);
        } else {
            rect(sx - 35 * s, gy - 36 * s, 70 * s, 28 * s, 0xF0F0E8FF);
            for (int k = -1; k <= 1; k++)
                thick_line(sx + k * 22 * s - 6 * s, gy - 34 * s, sx + k * 22 * s + 6 * s, gy - 12 * s, 7 * s, 0xD83A28FF);
            rect(sx - 35 * s, gy - 36 * s, 70 * s, 5 * s, 0xC8C8BCFF);
            rect(sx - 30 * s, gy - 9 * s, 7 * s, 10 * s, 0x8A8F96FF);
            rect(sx + 23 * s, gy - 9 * s, 7 * s, 10 * s, 0x8A8F96FF);
        }
        return;
    }
    if (sector == 2) { /* skatepark */
        if (barrel) {
            rect(sx - 17 * s, gy - 5 * s, 34 * s, 6 * s, 0xC85018FF);
            rect(sx - 13 * s, gy - 20 * s, 26 * s, 16 * s, 0xE86828FF);
            rect(sx - 8 * s, gy - 34 * s, 16 * s, 15 * s, 0xE86828FF);
            rect(sx - 4 * s, gy - 45 * s, 8 * s, 12 * s, 0xE86828FF);
            rect(sx - 10 * s, gy - 27 * s, 20 * s, 5 * s, 0xF4F4F4FF);
        } else {
            rect(sx - 34 * s, gy - 46 * s, 68 * s, 48 * s, 0xB9BCBEFF);
            rect(sx - 34 * s, gy - 46 * s, 68 * s, 7 * s, 0x555A5EFF);
            rect(sx - 34 * s, gy - 20 * s, 68 * s, 3 * s, 0x9A9EA2FF);
            rect_outline(sx - 34 * s, gy - 46 * s, 68 * s, 48 * s, 0x7E858EFF, 3);
        }
        return;
    }
    /* pier and street end: crates and barrels */
    if (barrel) {
        rect(sx - 21 * s, gy - 40 * s, 42 * s, 42 * s, 0x3A6E9AFF);
        ellipse(sx, gy - 40 * s, 21 * s, 7 * s, 0x9AC4E8FF);
        rect(sx - 21 * s, gy - 26 * s, 42 * s, 5 * s, 0x2A5578FF);
        rect(sx - 12 * s, gy - 38 * s, 5 * s, 38 * s, 0x5A94C4FF);
    } else {
        rect(sx - 33 * s, gy - 46 * s, 66 * s, 48 * s, 0x9A6E3CFF);
        rect(sx - 33 * s, gy - 46 * s, 66 * s, 8 * s, 0xB8874AFF);
        rect(sx - 33 * s, gy - 8 * s, 66 * s, 8 * s, 0x7A552CFF);
        thick_line(sx - 30 * s, gy - 42 * s, sx + 30 * s, gy - 6 * s, 5 * s, 0x7A552CFF);
        thick_line(sx + 30 * s, gy - 42 * s, sx - 30 * s, gy - 6 * s, 5 * s, 0x8A6134FF);
        rect_outline(sx - 33 * s, gy - 46 * s, 66 * s, 48 * s, 0x5E3F20FF, 3);
    }
}

static void rail_draw_boss(Game *g) {
    /* reacting enemies first (far ones), robot, then near enemies */
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s < 1.05f) draw_enemy(g, &R.en[i]);
    draw_robot(g);
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s >= 1.05f) draw_enemy(g, &R.en[i]);
}

static void rail_draw_front(Game *g) {
    /* cover crates: projected live while driving, parked at the slots when stopped */
    if (R.mode == R_STOP || R.mode == R_GO || R.mode == R_BOSS || R.mode == R_DONE) {
        for (int i = 0; i < 4; i++) {
            float d = SLOT_D[i];
            float s = clampf(proj_k(d) * 1.85f, 0.8f, 1.25f);
            draw_cover(R.sector, SLOT_X[i], proj_y(d) + 8, s, (int)SLOT_BARREL[i]);
        }
    } else if (R.mode == R_MOVE) {
        for (int i = 0; i < 4; i++) {
            float d = SECTOR_Z[R.sector] + SLOT_D[i] - R.cam_z;
            if (d < 1 || d > 220) continue;
            float s = clampf(proj_k(d) * 1.85f, 0.5f, 1.25f);
            draw_cover(R.sector, proj_x((SLOT_X[i] - CX) / 6.5f, d), proj_y(d) + 6, s, (int)SLOT_BARREL[i]);
        }
    }
    /* sector status under the boss bar */
    float pad = g->safe_area ? 12.0f : 0.0f;
    if (R.mode == R_MOVE)
        text_c(CX, 68 + pad, 0.75f, col_alpha(0xFFE040FF, 0.85f), ">> SECTOR %d: %s >>", R.sector + 1, LOC_NAME[R.sector]);
    else if (R.mode == R_STOP) {
        int left = sector_left();
        text_c(CX, 68 + pad, 0.75f, 0xFF6060FF, "SECTOR %d - %s: %d THUG%s LEFT!", R.sector + 1, LOC_NAME[R.sector], left, left == 1 ? "" : "S");
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (R.en[i].active && R.en[i].type == T_CIV && R.en[i].state != E_FLEE) {
                text_c(CX, 96 + pad, 0.55f, 0x7FE8FFFF, "WATCH FOR CIVILIANS!");
                break;
            }
    } else if (R.mode == R_BOSS)
        text_c(CX, 68 + pad, 0.75f, 0xFF6060FF, "TAKE DOWN THE MEGA ROBOT!");
}

/* ---------------------------------------------------------------- shooting */
static int near2(float ax, float ay, float bx, float by, float rr) {
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr;
}

static int rail_shoot(Game *g, int player, float x, float y, float r, int power) {
    int result = HIT_NONE;
    /* thugs first, nearest cover first */
    static const int ORDER[4] = {3, 0, 2, 1};
    for (int oi = 0; oi < 4; oi++) {
        int slot = ORDER[oi];
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *e = &R.en[i];
            if (!e->active || e->slot != slot) continue;
            if (e->state == E_KO || e->state == E_FLEE || e->state == E_WAIT) continue;
            float s = e->s;
            float hx = e->x, hy = enemy_head_y(e);
            if (e->type == T_CIV) {
                float bx, by; enemy_center(e, &bx, &by);
                float cr = fminf(r, 18.0f);
                if (e->expose > 0.35f &&
                    (near2(hx, hy, x, y, 14 * s + cr) || near2(bx, by, x, y, 24 * s + cr))) {
                    e->state = E_FLEE; e->t = 0; e->ko_t = 0;
                    if (player >= 0 && player < MAX_PLAYERS) { g->pl[player].streak = 0; g->pl[player].streak_t = 0; }
                    sound_play_at(SFX_ERROR, hx);
                    game_damage_team(g, DMG_CIV, hx, hy);
                    game_popup(g, hx, hy - 30, 0xFF6060FF, "CIVILIAN!");
                    if (r<20) return HIT_ARMOR;
                    if (result==HIT_NONE) result=HIT_ARMOR;
                }
                continue;
            }
            int blast = r >= 25.0f;
            int floor_hp = R.robot_up ? 0 : (int)(g->boss_hp_max * 0.70f);
            /* headshot: one hit drops pistol/tosser, costs the brute double */
            if (e->expose > 0.30f && near2(hx, hy, x, y, 14 * s + 6 + r)) {
                e->hurt = 0.14f;
                if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.45f);
                if (e->type == T_BRUTE) {
                    int effective=(e->hp+1)/2;
                    e->hp -= 2 * power;
                    int dd = 5*(power<effective?power:effective) + (power >= 5 ? 4 : 0);
                    if (g->boss_hp - dd < floor_hp) dd = g->boss_hp - floor_hp;
                    if (dd > 0) game_damage_boss(g,player,dd,hx,hy);
                    if (e->hp <= 0) ko_enemy(g, e, player, 1);
                } else {
                    if (power >= 5 && g->boss_hp - 3 >= floor_hp) game_damage_boss(g, player, 3, hx, hy);
                    ko_enemy(g, e, player, 1);
                }
                result=HIT_SIDE_TARGET;
                if (r<20) return result;
                continue;
            }
            /* body (explosive/piercing blasts also hit enemies behind cover) */
            float bx, by; enemy_center(e, &bx, &by);
            if ((blast || e->expose > 0.40f) && near2(bx, by, x, y, 26 * s + 4 + r)) {
                int crouched = e->expose <= 0.40f;
                int effective=power<e->hp?power:e->hp;
                e->hp -= power;
                e->hurt = 0.14f;
                if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.45f);
                int dd = 2 * effective + (power >= 5 ? 4 : 0);
                if (g->boss_hp - dd < floor_hp) dd = g->boss_hp - floor_hp;
                if (dd > 0) game_damage_boss(g, player, dd, bx, by);
                game_particles(g, x, y, blast ? 10 : 5, e->shirt, 200, 4, 200);
                if (e->hp <= 0) {
                    ko_enemy(g, e, player, 0);
                    if (crouched) game_popup(g, bx, by - 44, 0xFFB840FF, "COVER BLAST!");
                }
                result = HIT_SIDE_TARGET;
                if (r < 20) return result;
                continue;
            }
            /* cover absorbs the shot */
            if (x > e->x - 33 * s && x < e->x + 33 * s &&
                y > e->gy - 46 * s && y < e->gy + 2) {
                game_particles(g, x, y, 4, 0xC8A868FF, 140, 3, 320);
                if (rand() % 5 == 0) game_popup(g, x, y, 0xC8A868FF, R.sector == 1 ? "HEDGE!" : (R.sector == 2 ? "LEDGE!" : "CRATE!"));
                if (result==HIT_NONE) result=HIT_ARMOR;
            }
        }
    }
    if (R.robot_up && !g->boss_dead) {
        float cx, feet, rs;
        robot_pose(&cx, &feet, &rs);
        float cor_x, cor_y, vis_x, vis_y, can_x[2], can_y[2];
        robot_weak(cx, feet, rs, &cor_x, &cor_y, &vis_x, &vis_y, can_x, can_y);
        float mult = (R.rstate == RB_CHARGE || R.rstate == RB_STUN) ? 2 : 1;
        /* Evaluate distance to Core, Visor, and active Cannons so Cannon 0 never steals Core blasts! */
        int best_part = -1; /* 0=core, 1=visor, 2=can0, 3=can1 */
        float best_d2 = 1e12f;
        if (near2(cor_x, cor_y, x, y, 20 * rs + 6 + r)) {
            float d2 = (cor_x - x) * (cor_x - x) + (cor_y - y) * (cor_y - y);
            if (R.rstate == RB_CHARGE) d2 *= 0.25f; /* strongly prioritize Core during STOP IT! charge */
            best_d2 = d2; best_part = 0;
        }
        if (near2(vis_x, vis_y, x, y, 12 * rs + 6 + r)) {
            float d2 = (vis_x - x) * (vis_x - x) + (vis_y - y) * (vis_y - y);
            if (d2 < best_d2) { best_d2 = d2; best_part = 1; }
        }
        for (int w = 0; w < 2; w++) {
            if (R.cannon_hp[w] <= 0) continue;
            if (near2(can_x[w], can_y[w], x, y, 15 * rs + 6 + r)) {
                float d2 = (can_x[w] - x) * (can_x[w] - x) + (can_y[w] - y) * (can_y[w] - y);
                if (d2 < best_d2) { best_d2 = d2; best_part = 2 + w; }
            }
        }
        if (best_part == 0) {
            int dmg = CORE_DMG * power * mult;
            game_damage_boss(g, player, dmg, cor_x, cor_y);
            R.hurt = 0.08f;
            if (R.rstate == RB_CHARGE) { R.charge_dmg += dmg; R.last_charge_pl = player; }
            return HIT_WEAK;
        }
        if (best_part == 1) {
            int dmg = VISOR_DMG * power * mult;
            game_damage_boss(g, player, dmg, vis_x, vis_y);
            R.hurt = 0.08f;
            if (R.rstate == RB_CHARGE) { R.charge_dmg += dmg; R.last_charge_pl = player; }
            return HIT_WEAK;
        }
        if (best_part >= 2) {
            int w = best_part - 2;
            int dmg = CANNON_DMG * power;
            game_damage_boss(g, player, dmg, can_x[w], can_y[w]);
            R.cannon_hp[w] -= power;
            R.hurt = 0.08f;
            game_particles(g, x, y, 8, 0xFFC060FF, 240, 4, 200);
            if (R.cannon_hp[w] <= 0) {
                R.cannon_hp[w] = 0;
                R.cannon_dead[w] = 9.0f;
                game_damage_boss(g, player, 8, can_x[w], can_y[w] - 16);
                game_add_score(g, player, 350, can_x[w], can_y[w] - 20, NULL);
                game_add_overdrive(g, 12.0f);
                game_popup(g, can_x[w], can_y[w] - 30, 0xFFB040FF, "CANNON DOWN!");
                sound_play_at(SFX_BLOCK, can_x[w]);
                game_particles(g, can_x[w], can_y[w], 22, 0xFF8040FF, 300, 6, 200);
                game_spark(g, can_x[w], can_y[w], 50);
                game_hitstop(g, 0.06f);
                if (R.rstate == RB_TELE_VOLLEY) { rset(RB_IDLE); R.atk_timer = 0.9f; }
            }
            return HIT_WEAK;
        }
        if (result == HIT_NONE &&
            fabsf(x - cx) < 54 * rs && y > feet - 205 * rs && y < feet + 4)
            return HIT_ARMOR;
    }
    return result;
}

static int rail_demo_target(Game *g, int which, float *x, float *y) {
    if (g->boss_dead) return 0;
    if (which % 2 == 1) { /* odd bots pop incoming fire first */
        float bz = -1;
        for (int i = 0; i < MAX_PROJ; i++)
            if (g->proj[i].active && g->proj[i].z > bz) { bz = g->proj[i].z; *x = g->proj[i].x; *y = g->proj[i].y; }
        if (bz >= 0) return 1;
    }
    /* a thug who is about to shoot outranks everything */
    Enemy *aiming = NULL, *up = NULL;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (!e->active || e->type == T_CIV || e->state == E_KO || e->state == E_FLEE) continue;
        if (e->state == E_AIM && e->expose > 0.5f) { aiming = e; break; }
        if (e->state == E_RISE && e->expose > 0.6f && !up) up = e;
    }
    Enemy *tgt = aiming ? aiming : up;
    if (tgt) {
        if (tgt->expose > 0.75f) { *x = tgt->x; *y = enemy_head_y(tgt); }
        else enemy_center(tgt, x, y);
        return 1;
    }
    if (R.robot_up) {
        float cx, feet, rs;
        robot_pose(&cx, &feet, &rs);
        float cor_x, cor_y, vis_x, vis_y, can_x[2], can_y[2];
        robot_weak(cx, feet, rs, &cor_x, &cor_y, &vis_x, &vis_y, can_x, can_y);
        *x = cor_x + cosf(R.t * 0.38f) * 92 * 0.10f;
        *y = cor_y;
        return 1;
    }
    return 0;
}

/* --------------------------------------------------------------- projectiles */
static void rail_draw_proj(Game *g, const Proj *p) {
    (void)g;
    float r = p->cur_r;
    ellipse(p->x + r * 0.2f, p->y + r * 0.45f, r * 0.9f, r * 0.45f, 0x00000050);
    if (p->kind == PK_GRENADE) {
        float a = p->spin * 2.2f;
        disc(p->x, p->y, r * 0.62f, 0x3E7A34FF);
        ellipse(p->x, p->y, r * 0.62f, r * 0.3f, 0x549A44FF);
        thick_line(p->x - r * 0.5f, p->y - r * 0.2f, p->x + r * 0.5f, p->y + r * 0.2f, 3, 0x2A5524FF);
        thick_line(p->x, p->y - r * 0.62f, p->x + sinf(a) * 4, p->y - r * 0.95f, 4, 0x8A8F98FF);
        disc(p->x + sinf(a * 2) * 3, p->y - r * 0.3f, 3, 0xFFD8A0FF);
    } else if (p->kind == PK_MISSILE) {
        float wob = sinf(p->spin * 9) * 2;
        glow(p->x, p->y + r * 0.5f, r * 0.9f, col_alpha(0xFF9040FF, 0.7f));
        thick_line(p->x, p->y + r * 0.35f, p->x - wob, p->y + r * 1.05f, r * 0.4f, 0xFFC040FF);
        disc(p->x, p->y, r * 0.52f, 0xE04838FF);
        ellipse(p->x, p->y - r * 0.28f, r * 0.4f, r * 0.42f, 0xF06858FF);
        disc(p->x - r * 0.1f, p->y - r * 0.1f, r * 0.16f, 0xFFFFFFFF);
        thick_line(p->x - r * 0.5f, p->y + r * 0.1f, p->x - r * 0.85f, p->y + r * 0.55f, 4, 0xB03028FF);
        thick_line(p->x + r * 0.5f, p->y + r * 0.1f, p->x + r * 0.85f, p->y + r * 0.55f, 4, 0xB03028FF);
    } else { /* shell */
        glow(p->x, p->y, r * 0.85f, col_alpha(0xFF9A40FF, 0.55f));
        disc(p->x, p->y, r * 0.52f, 0xFF9040FF);
        disc(p->x, p->y, r * 0.28f, 0xFFD8A0FF);
        disc(p->x - r * 0.1f, p->y - r * 0.12f, r * 0.12f, 0xFFFFFFFF);
    }
}

void rail_draw_title_preview(Game *g) {
    RailState saved = R;
    memset(&R, 0, sizeof R);
    R.t = g->time;
    R.sector = SEC4;
    R.mode = R_BOSS;
    R.cam_z = SECTOR_Z[SEC4] + sinf(g->time * 0.35f) * 6.0f;
    R.robot_up = 1;
    R.rstate = RB_IDLE;
    R.r_x = CX + sinf(g->time * 0.45f) * 38.0f;
    R.r_rs = 0.88f;
    R.cannon_hp[0] = R.cannon_hp[1] = CANNON_HP;
    draw_street_back(g);
    draw_robot(g);
    rect(-view_margin, 0, SCREEN_W + 2 * view_margin, SCREEN_H, 0x06102838);
    R = saved;
}

const BossDef BOSS_MEGA_ROBOT = {
    .name = "MEGA ROBOT",
    .tagline = "Street Sweep: drive, stop, shoot",
    .implemented = 1,
    .base_hp = 420,
    .hp_per_extra_player = 200,
    .init = rail_init,
    .update = rail_update,
    .draw_back = rail_draw_back,
    .draw_boss = rail_draw_boss,
    .draw_front = rail_draw_front,
    .shoot = rail_shoot,
    .demo_target = rail_demo_target,
    .rail = 1,
    .draw_proj = rail_draw_proj,
};
