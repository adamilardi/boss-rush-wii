/* CORONA PARK CRAWL - a walking tour of Flushing Meadows-Corona Park.
 * Between stops you are literally walking through a 3D version of the park:
 * a first-person promenade (grass, path, tree avenue, lamps, carts, goals,
 * theatre block, skate fence, works depot, the Unisphere globe ahead) with
 * waves spawning ahead on the path that you fight as you advance. When you
 * stop, the view cuts to a high-quality pre-rendered painted backdrop of
 * that place (the other fights' paintings) and the cover, deck and wave
 * resolve around you. Route (the real park layout, west to east and
 * back to the centre): food vendors on Meadow Lake, theatre people at
 * the Queens Theatre, soccer players on the south fields, park workers
 * at Willow Lake, skateboarders at the north skatepark - then Megajaw
 * in the Fountain of the Planets under the Unisphere. Civilians (joggers, birders) wander some stops - do
 * not shoot them; they scatter when you move on.
 * The shark: fin telegrams, breaches (eye/mouth weak points), a STOP IT!
 * bite meter, hammerheads between attacks. Phases by remaining HP:
 * 1 (>60%), 2 FRENZY (<=60%), 3 FEEDING FRENZY (<=25%).
 *
 * Controls are the usual ones (point + A shoot, hold B charged blast) plus
 * a 12-round magazine per player: empty it and you auto-reload (0.75 s).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "sound.h"

#define HY          232.0f   /* horizon y */
#define CX          320.0f
#define DRIVE_SPEED 15.0f    /* walking speed, world units per second */
#define MAG_SIZE    12
#define RELOAD_T    0.75f
#define MAX_ENEMIES 6

enum { SEC1 = 0, SEC2, SEC3, SEC4, SEC5, SEC6, SEC_COUNT }; /* SEC6 = fountain finale */
enum { R_MOVE, R_STOP, R_GO, R_BOSS, R_DONE };
enum { T_FAST, T_MOB, T_HEAVY, T_CIV };
enum { E_WAIT, E_DUCK, E_RISE, E_AIM, E_FIRE, E_BACK, E_KO, E_FLEE };
enum { PK_FOOD = 1, PK_BALL, PK_PIE, PK_BOARDK, PK_TOOL, PK_SPIT, PK_SHELL };
enum { SH_CIRCLE, SH_TELE, SH_BREACH, SH_BITE, SH_RECOIL };
#define POOL_Y 362.0f
#define DMG_CHOMP 18
#define HAM_FRONT 3

/* stop spacing follows the real path distances, scaled: Meadow Lake ->
 * Queens Theatre -> south soccer fields -> Willow Lake -> skatepark ->
 * back south to the fountain */
static const float SECTOR_Z[SEC_COUNT] = {0, 60, 98, 185, 359, 413};
/* Each stop has its own painted backdrop repainted from real Corona Park
 * reference photos (art/ref/park_*.jpg): Meadow Lake reeds + food carts,
 * the Queens Theatre glass drum, the south soccer fields, Willow Lake.
 * The skatepark reuses the Grindz painting, the fountain the Megajaw one. */
static const char *const LOC_NAME[SEC_COUNT] = {"MEADOW LAKE", "QUEENS THEATRE", "SOCCER FIELDS", "WILLOW LAKE", "SKATEPARK", "FOUNTAIN"};
static const int LOC_BG[6] = {ART_BG_PARK_MEADOW, ART_BG_PARK_THEATRE, ART_BG_PARK_SOCCER, ART_BG_PARK_WILLOW, ART_BG_GRINDZ, ART_BG_MEGAJAW};
/* sector -> look: 0 food vendors, 1 soccer, 2 theatre, 3 skate, 4 works */
static const int AREA_THEME[SEC_COUNT] = {0, 2, 1, 4, 3, 4};
/* cover slots at a stop: screen x, ground depth ahead (world units) */
static const float SLOT_D[4]   = {13, 18, 15, 11};
static const float SLOT_WX[4] = {-17, -6, 6, 17}; /* lateral offset per cover slot */
static const float SLOT_BARREL[4] = {1, 0, 1, 0};  /* alternate cover flavour per slot */

typedef struct {
    int active, type, state, hp, hp_max, slot, fired_once, area;
    float x, gy, s;          /* screen position + scale (derived each frame) */
    float wx, wz;            /* world position: lateral offset, z along route */
    float expose, t, dur;    /* 0 = ducked behind cover, 1 = fully up */
    float aim_tx, aim_ty, aim_dur;
    float hurt, ko_t, seed, shot_t;
    u32 shirt, skin, hair;
    int shots_left;          /* brute / volley burst left in E_FIRE */
} Enemy;

static struct {
    float t;
    int phase;               /* shark phase (mirrors HP once the shark is up) */
    int mode, sector;
    float cam_z, vel, go_t, clear_t;
    int ammo[MAX_PLAYERS];
    float reload[MAX_PLAYERS];
    int sector_cleared_banner;
    /* pending spawns for the current sector */
    struct SpawnCmd { int type, slot; float delay, at; } queue[8];
    int queue_n;
    Enemy en[MAX_ENEMIES];
    /* shark finale */
    int shark_up, sstate, last_bite, combo, bdir;
    float sst, dur, atk_timer, circ_a;
    float fin_x, fin_y, fin_dir;
    float bx, by;                    /* breach body position */
    float x0, x1;                    /* breach start/end at the pool */
    float bite_x, bite_y, bite_sc, bite_lineup;
    int bite_dmg, bite_need, bite_done;
    float ham_timer, hurt, dead_t, open;
    struct { int active, hp, spitter, shot; float x0, x1, t, dur; } ham[6];
} R;

/* per-sector tuning (index 0 unused) */
static const int   E_HP[4]    = {1, 2, 3, 0};            /* pistol, tosser, brute */
static const float AIM_T[4]   = {0.62f, 0.95f, 1.35f, 0};
static const float E_DZ[4]    = {0.62f, 0.45f, 0.50f, 0};
static const int   E_DMG[4]   = {4, 6, 5, 0};
static const int   KO_DMG[4]    = {3, 5, 9, 0};           /* boss damage per KO */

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

static void slot_screen(const Enemy *e, float *x, float *y, float *sc) {
    float d = e->wz - R.cam_z;
    if (d < 2) d = 2;
    float k = proj_k(d);
    *x = CX + e->wx * k * 16.5f;
    *y = proj_y(d) + 6;
    *sc = clampf(k * 1.85f, 0.3f, 1.25f) * (e->type == T_HEAVY ? 1.22f : 1.0f);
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
        e->area = AREA_THEME[R.sector];
        e->seed = frand(0, 100);
        e->shirt = SHIRTS[(int)e->seed % 7];
        e->skin = SKINS[(int)(e->seed * 1.7f) % 4];
        e->hair = frand(0, 1) < 0.5f ? 0x302418FF : 0xD8D8D8FF;
        e->wx = SLOT_WX[slot];
        e->wz = SECTOR_Z[R.sector] + SLOT_D[slot];
        slot_screen(e, &e->x, &e->gy, &e->s);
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
    if (sector == 0) {          /* Meadow Lake: food vendors + the cook */
        queue_spawn(T_MOB, 1, 0); queue_spawn(T_FAST, 2, 0.4f);
        queue_spawn(T_MOB, 3, 1.2f); queue_spawn(T_HEAVY, 0, 2.2f);
    } else if (sector == 1) {   /* Queens Theatre: thespians + the knight */
        queue_spawn(T_MOB, 1, 0); queue_spawn(T_HEAVY, 2, 0.6f);
        queue_spawn(T_CIV, 3, 1.2f); queue_spawn(T_FAST, 0, 2.0f);
    } else if (sector == 2) {   /* south soccer fields: players + goalie */
        queue_spawn(T_FAST, 0, 0); queue_spawn(T_CIV, 1, 0.8f);
        queue_spawn(T_MOB, 2, 1.2f); queue_spawn(T_HEAVY, 3, 2.0f);
    } else if (sector == 3) {   /* Willow Lake works: park workers + the foreman */
        queue_spawn(T_MOB, 0, 0); queue_spawn(T_CIV, 1, 0.8f);
        queue_spawn(T_HEAVY, 2, 1.4f); queue_spawn(T_MOB, 3, 2.2f);
    } else if (sector == 4) {   /* the north skatepark */
        queue_spawn(T_MOB, 1, 0); queue_spawn(T_FAST, 2, 0.5f);
        queue_spawn(T_MOB, 3, 1.4f); queue_spawn(T_HEAVY, 0, 2.4f);
    }
    if (np >= 3 && sector >= 1 && sector <= 4) queue_spawn(T_FAST, sector % 4, 6.0f);
    (void)g;
}

/* ----------------------------------------------------------------- firing */
static int area_kind(int area) {
    return area == 0 ? PK_FOOD : (area == 1 ? PK_BALL : (area == 2 ? PK_PIE : (area == 3 ? PK_BOARDK : PK_TOOL)));
}
static const char *const AREA_THROW[5] = {"HOT DOG!", "SHOT!", "PIE TIM!", "BOARDS!", "WRENCH!"};
static const u32 AREA_PROJ_COL[5] = {0xD88A40FF, 0xF0F0E8FF, 0xF4E8D8FF, 0x8040C0FF, 0x9AA4B0FF};

static void enemy_fire(Game *g, Enemy *e) {
    float px, py;
    int who = game_nearest_player(g, e->x, e->gy, &px, &py);
    if (who >= 0) { e->aim_tx = px; e->aim_ty = py; }
    float hx = e->x + 10 * e->s, hy = enemy_head_y(e) + 14 * e->s;
    int kind = area_kind(e->area);
    u32 col = AREA_PROJ_COL[e->area];
    if (e->type == T_FAST) {
        float arc = e->area == 1 ? 25 : 60;
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  arc, 24, 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = 0xC0B090C0; }
    } else if (e->type == T_MOB) {
        Proj *p = game_spawn_proj(g, hx, hy - 14 * e->s, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  130, 26, (e->area == 2 || e->area == 3) ? 2 : 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = 0xC0B090C0; }
        game_popup(g, e->x, enemy_head_y(e) - 26, 0xFFC040FF, AREA_THROW[e->area]);
    } else if (e->type == T_HEAVY) {
        for (int k = -1; k <= 1; k++) {
            Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx + k * 65, e->aim_ty + (k ? 18 : 0),
                                      E_DZ[e->type] * frand(0.92f, 1.05f), 70, 26, 1, E_DMG[e->type], col);
            if (p) { p->kind = kind; p->splat = 0xC0B090C0; }
        }
        game_shake(g, 5);
    }
    e->fired_once = 1;
}

static void shark_weak(float *ex, float *ey, float *mx, float *my, int *exposed) {
    *exposed = 0; *ex = *mx = R.bx; *ey = *my = R.by;
    if (R.sstate == SH_BREACH) {
        float sc = 1.6f;
        *ex = R.bx + R.bdir * 24 * sc; *ey = R.by - 36 * sc;
        *mx = R.bx + R.bdir * 54 * sc; *my = R.by + 4 * sc;
        *exposed = 1;
    } else if (R.sstate == SH_BITE) {
        float sc = R.bite_sc;
        *ex = R.bite_x - R.bdir * 20 * sc; *ey = R.bite_y - 30 * sc;
        *mx = R.bite_x; *my = R.bite_y;
        *exposed = R.sst > 0.3f && R.sst < R.bite_lineup;
    }
}
static void ham_pos(const typeof(R.ham[0]) *h, float *x, float *y) {
    float u = clampf(h->t / h->dur, 0, 1);
    *x = lerpf(h->x0, h->x1, u);
    *y = lerpf(POOL_Y, 448.0f, u) - sinf(u * 3.14159f) * 150;
}
static void spawn_hammer(Game *g) {
    (void)g;
    int cap = R.phase >= 3 ? 4 : 3, n = 0;
    for (int i = 0; i < 6; i++) if (R.ham[i].active) n++;
    if (n >= cap) return;
    for (int i = 0; i < 6; i++) {
        if (R.ham[i].active) continue;
        typeof(R.ham[0]) *h = &R.ham[i];
        *h = (typeof(R.ham[0])){0};
        h->active = 1; h->hp = 2; h->t = 0; h->dur = 1.5f;
        h->x0 = frand(110, 530);
        h->x1 = clampf(h->x0 + frand(-160, 160), 60, 580);
        h->spitter = frand(0, 1) < 0.35f;
        return;
    }
}

/* ------------------------------------------------------------------ init */
static void rail_init(Game *g) {
    memset(&R, 0, sizeof R);
    art_load_boss(ART_BOSS_MEGAJAW); /* Megajaw bg + the Unisphere globe texture for the approach */
    art_load_bg(ART_BG_KRAKEN); art_load_bg(ART_BG_GRINDZ); /* the other stops' backdrops, kept loaded */
    art_load_bg(ART_BG_PARK_MEADOW); art_load_bg(ART_BG_PARK_THEATRE);
    art_load_bg(ART_BG_PARK_SOCCER); art_load_bg(ART_BG_PARK_WILLOW);
    for (int i = 0; i < MAX_PLAYERS; i++) R.ammo[i] = MAG_SIZE;
    R.mode = R_STOP; R.sector = 0; R.cam_z = SECTOR_Z[0];
    R.phase = 1; R.fin_x = CX - 200; R.fin_y = POOL_Y; R.fin_dir = 1; R.bdir = 1;
    setup_sector(g, 0);
    game_banner(g, "CORONA PARK!", 3.0f);
}

/* ---------------------------------------------------------------- enemies */
static void set_estate(Enemy *e, int st, float dur) { e->state = st; e->t = 0; e->dur = dur; }

static void ko_enemy(Game *g, Enemy *e, int player, int headshot) {
    e->state = E_KO; e->t = 0; e->ko_t = 0;
    sound_play(SFX_POP);
    int dmg = KO_DMG[e->type] + (headshot ? 3 : 0);
    float hx = e->x, hy = enemy_head_y(e) - 6;
    game_damage_boss(g, player, dmg, hx, hy);
    game_popup(g, hx, hy - 26, headshot ? 0xFFE040FF : 0x60FF60FF,
               headshot ? "HEADSHOT!" : "DOWN!");
    game_particles(g, hx, hy, 10, e->shirt, 200, 5, 300);
    game_spark(g, hx, hy, 30);
    if (headshot) game_hitstop(g, 0.05f);
}

static void update_enemy(Game *g, Enemy *e, float dt) {
    if (e->hurt > 0) e->hurt -= dt;
    e->t += dt;
    if (e->state != E_KO && e->state != E_FLEE && e->state != E_WAIT)
        slot_screen(e, &e->x, &e->gy, &e->s);
    float ed = e->wz - R.cam_z;
    int fighting = in_fight(g) && (R.mode == R_STOP || R.mode == R_BOSS || ed < 50);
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
            float up = e->type == T_HEAVY ? 0.45f : 0.35f;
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
            set_estate(e, E_DUCK, frand(0.6f, 1.5f) * (e->type == T_HEAVY ? 1.3f : 1.0f) *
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

/* ------------------------------------------------------------------ shark */
static const float BITE_T[4] = {0, 3.0f, 2.6f, 2.2f};
#define BITE_SNAP 0.45f
static const float CIRCLE_T[4] = {0, 3.2f, 2.8f, 2.4f};
static const float HAM_EVERY[4] = {0, 7.0f, 6.0f, 5.0f};

static void set_shark_state(int st, float dur) { R.sstate = st; R.sst = 0; R.dur = dur; }

static void splash_at(Game *g, float x, float y, int n) {
    game_particles(g, x, y, n / 2, 0xE8F8FFFF, 300, 6, 520);
    game_spray(g, x, y, n, WHITE, 420 + n * 6, 40, PK_DROP);
    game_fx(g, SPR_SPLASH, x, y + 8, 40 + n * 2.2f, 0.45f);
}

static void begin_shark_attack(Game *g) {
    if (!R.last_bite && frand(0, 1) < 0.45f) {
        float px, py;
        int who = game_nearest_player(g, CX, 300, &px, &py);
        if (who < 0) { px = frand(150, 490); py = frand(200, 300); }
        R.bite_x = clampf(px + frand(-50, 50), 130, 510);
        R.bite_y = clampf(py, 200, 310);
        R.bite_dmg = 0;
        R.bite_need = 55 + 25 * (nplayers(g) - 1);
        R.bite_done = 0;
        R.last_bite = 1;
        R.bdir = R.bite_x < CX ? 1 : -1;
        R.bite_lineup = BITE_T[R.phase];
        set_shark_state(SH_BITE, R.bite_lineup + BITE_SNAP);
        sound_play(SFX_BITE);
        game_warn(g);
    } else {
        R.last_bite = 0;
        R.combo = R.phase >= 3 ? 1 : 0;
        R.x0 = R.fin_x < CX ? frand(90, 200) : frand(440, 550);
        R.x1 = CX + (CX - R.x0) * frand(0.7f, 1.1f);
        set_shark_state(SH_TELE, 0.65f);
        sound_play(SFX_BREACH);
    }
}

static void update_shark(Game *g, float dt) {
    if (!R.shark_up) return;
    if (R.hurt > 0) R.hurt -= dt;
    int fighting = in_fight(g);
    /* hammerheads */
    for (int i = 0; i < 6; i++) {
        typeof(R.ham[0]) *h = &R.ham[i];
        if (!h->active) continue;
        h->t += dt;
        float u = clampf(h->t / h->dur, 0, 1);
        float hx, hy; ham_pos(h, &hx, &hy);
        if (h->spitter && !h->shot && u > 0.45f && fighting) {
            h->shot = 1;
            float px, py;
            int who = game_nearest_player(g, hx, hy, &px, &py);
            if (who < 0) { px = frand(140, 500); py = frand(260, 400); }
            Proj *p = game_spawn_proj(g, hx, hy, px, py, 0.5f, 60, 30, 1, 4, 0x7FC8E8FF);
            if (p) { p->kind = PK_SPIT; p->splat = 0x7FB8D8C0; }
            game_popup(g, hx, hy - 24, 0xFFC040FF, "SPLASH!");
        }
        if (u >= 1) {
            h->active = 0;
            if (fighting) {
                game_damage_team(g, HAM_FRONT, clampf(hx, 40, 600), 440);
                splash_at(g, clampf(hx, 40, 600), 452, 12);
            }
        }
    }
    if (g->boss_dead) {
        R.dead_t += dt;
        R.by = fminf(R.by + 30 * dt, POOL_Y + 46);
        if (rand() % 3 == 0) splash_at(g, R.bx + frand(-90, 90), POOL_Y + 6, 6);
        return;
    }
    if (fighting) {
        R.ham_timer -= dt;
        if (R.ham_timer <= 0) {
            spawn_hammer(g);
            R.ham_timer = HAM_EVERY[R.phase] * frand(0.85f, 1.15f);
        }
    }
    R.sst += dt;
    switch (R.sstate) {
    case SH_CIRCLE: {
        float speed = 0.9f + 0.25f * R.phase;
        R.circ_a += dt * speed;
        float tx = CX + 235 * cosf(R.circ_a), ty = POOL_Y + 4 + 20 * sinf(R.circ_a);
        float ox = R.fin_x;
        float k = clampf(dt * 6, 0, 1);
        R.fin_x = lerpf(R.fin_x, tx, k); R.fin_y = lerpf(R.fin_y, ty, k);
        if (fabsf(R.fin_x - ox) > 0.05f) R.fin_dir = R.fin_x > ox ? 1 : -1;
        R.bx = R.fin_x; R.by = R.fin_y + 26;
        if (fighting) {
            R.atk_timer -= dt;
            if (R.atk_timer <= 0) begin_shark_attack(g);
        }
        break;
    }
    case SH_TELE: {
        float k = clampf(dt * 6, 0, 1);
        R.fin_x = lerpf(R.fin_x, R.x0, k);
        R.fin_y = lerpf(R.fin_y, POOL_Y + 8, k);
        R.bx = R.fin_x; R.by = R.fin_y + 26;
        if (R.sst >= R.dur) {
            set_shark_state(SH_BREACH, 1.5f);
            R.bx = R.x0; R.by = POOL_Y + 30;
            R.bdir = R.x1 > R.x0 ? 1 : -1;
            splash_at(g, R.x0, POOL_Y, 26);
            game_shake(g, 5);
        }
        break;
    }
    case SH_BREACH: {
        float u = clampf(R.sst / R.dur, 0, 1);
        R.bx = lerpf(R.x0, R.x1, u);
        R.by = POOL_Y + 30 - sinf(u * 3.14159f) * 165;
        if (u >= 1) {
            splash_at(g, R.x1, POOL_Y, 30);
            game_shake(g, 6);
            R.fin_x = R.x1; R.fin_y = POOL_Y + 8;
            if (R.combo > 0) {
                R.combo = 0;
                float tmp = R.x0; R.x0 = R.x1; R.x1 = tmp;
                set_shark_state(SH_TELE, 0.5f);
            } else {
                set_shark_state(SH_CIRCLE, 0);
                R.atk_timer = CIRCLE_T[R.phase] * frand(0.85f, 1.15f);
            }
        }
        break;
    }
    case SH_BITE: {
        float u = clampf(R.sst / R.dur, 0, 1);
        R.bite_sc = lerpf(1.1f, 2.3f, ease(u));
        R.open = R.sst < R.bite_lineup ? ease(R.sst / (R.bite_lineup * 0.85f))
                                       : 1.0f - (R.sst - R.bite_lineup) / BITE_SNAP;
        if (R.sst < 0.6f && rand() % 2 == 0)
            game_particles(g, R.bite_x, POOL_Y, 2, 0xFFFFFFC0, 120, 4, 400);
        if (!R.bite_done && R.bite_dmg >= R.bite_need) {
            R.bite_done = 1;
            game_damage_boss(g, -1, 25, R.bite_x, R.bite_y - 40);
            game_popup(g, R.bite_x, R.bite_y - 80, 0x60FF60FF, "STOPPED!");
            sound_play(SFX_BLOCK);
            splash_at(g, R.bite_x, POOL_Y, 26);
            game_shake(g, 8); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.2f);
            R.bx = R.bite_x; R.by = R.bite_y;
            set_shark_state(SH_RECOIL, 0.9f);
            R.atk_timer = 1.8f;
        } else if (R.sst >= R.dur) {
            sound_play(SFX_SLAM);
            game_damage_team(g, DMG_CHOMP, R.bite_x, R.bite_y);
            game_popup(g, R.bite_x, R.bite_y - 60, 0xFF6060FF, "CHOMP!");
            game_shake(g, 16); game_hitstop(g, 0.08f);
            splash_at(g, R.bite_x, POOL_Y, 26);
            R.bx = R.bite_x; R.by = R.bite_y;
            set_shark_state(SH_RECOIL, 1.0f);
            R.atk_timer = 1.6f;
        }
        break;
    }
    case SH_RECOIL:
        R.open = lerpf(R.open, 0, clampf(dt * 8, 0, 1));
        R.by += 240 * dt;
        if (R.sst >= R.dur) {
            R.fin_x = R.bx; R.fin_y = POOL_Y + 8;
            set_shark_state(SH_CIRCLE, 0);
        }
        break;
    }
}

/* ------------------------------------------------------------------ update */
static void rail_update(Game *g, float dt) {
    R.t += dt;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (R.reload[i] > 0) {
            R.reload[i] -= dt;
            if (R.reload[i] <= 0) R.ammo[i] = MAG_SIZE;
        }
    }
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
    update_shark(g, dt);

    if (g->boss_dead) {
        R.mode = R_DONE;
        R.cam_z = fminf(R.cam_z + 5 * dt, SECTOR_Z[SEC6] + 16);
        return;
    }

    /* shark phases */
    if (R.shark_up && fighting) {
        int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
        if (phase != R.phase) {
            R.phase = phase;
            game_banner(g, phase == 2 ? "FRENZY!" : "FEEDING FRENZY!", 2.2f);
            game_shake(g, 12); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.35f);
            sound_play(SFX_ROAR);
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
            R.mode = R_GO; R.go_t = 1.0f;
            game_banner(g, "GO!", 1.0f);
            sound_play(SFX_BREACH);
        }
        break;
    case R_GO:
        if (R.go_t > 0) R.go_t -= dt;
        else { R.mode = R_MOVE; R.sector++; setup_sector(g, R.sector); }
        if (R.mode == R_MOVE) target_vel = DRIVE_SPEED;
        break;
    case R_MOVE:
        target_vel = DRIVE_SPEED;
        if (rand() % 5 == 0)
            game_particles(g, CX + frand(-170, 170), 476, 1, 0xC8C0B080, 36, 3, -50);
        if (R.cam_z >= SECTOR_Z[R.sector]) {
            R.cam_z = SECTOR_Z[R.sector]; R.vel = 0;
            if (R.sector == SEC6) {
                R.mode = R_BOSS; R.shark_up = 1;
                art_load_boss(ART_BOSS_MEGAJAW); /* shark sprites + fountain backdrop */
                set_shark_state(SH_CIRCLE, 0);
                R.circ_a = 0; R.fin_x = CX - 235; R.fin_y = POOL_Y + 4; R.fin_dir = 1;
                R.bx = R.fin_x; R.by = R.fin_y + 26; R.bdir = 1;
                R.phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
                R.atk_timer = 2.6f; R.ham_timer = 4.0f;
                game_banner(g, "THE SHARK!", 2.4f);
                game_shake(g, 14); game_rumble(g, -1, 0.4f); game_hitstop(g, 0.08f);
                sound_play(SFX_ROAR);
            } else {
                R.mode = R_STOP;
                { char sb[64]; snprintf(sb, sizeof sb, "SECTOR %d - %s!", R.sector + 1, LOC_NAME[R.sector]); game_banner(g, sb, 1.6f); }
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

/* Area boundaries sit halfway along each real path leg; coloured gate
 * posts (theatre purple, soccer white, works orange, skate grey, fountain
 * blue) mark each crossing. */
static const float BOUND_Z[5] = {30.0f, 79.0f, 141.5f, 272.0f, 386.0f};
static const u32 GATE_COL[5] = {0x6E2A4AFF, 0xF0F0E8FF, 0xC86A20FF, 0x555A5EFF, 0x5FA8E8FF};
static int area_at(float z) { for (int b = 0; b < 5; b++) if (z < BOUND_Z[b]) return b; return 5; }
static float stop_pan(int area) { return area == 0 ? -70.0f : 70.0f; }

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

/* The 3D park itself while walking: grass and path in perspective, a tree
 * avenue, lamps, and each area's landmarks scrolling past (Meadow Lake
 * carts, theatre block, soccer goals, Willow Lake works, skate fence,
 * the Unisphere ahead). No painting
 * here - the pre-rendered backdrops are only for when you stop. */
static void draw_park_world(void) {
    float vm = view_margin;
    float bob = sinf(R.t * 9.0f) * 2.0f * clampf(R.vel / DRIVE_SPEED, 0, 1);
    int area = area_at(R.cam_z);
    int th = area < 5 ? AREA_THEME[area] : -1;  /* look of the area you are in */
    grad_rect(-vm, -4, SCREEN_W + 2 * vm, HY + 6, 0x5FA8E8FF, 0xDFF2FFFF);
    disc(548, 50, 22, col_alpha(0xFFF0B0FF, 0.9f));
    glow(548, 50, 55, col_alpha(0xFFE8A0FF, 0.5f));
    for (int i = 0; i < 5; i++) {
        float cxp = fmodf(i * 173 + R.t * 3 - R.cam_z * 0.4f + 900, 820) - 90;
        float cyp = 34 + (i * 37) % 62;
        ellipse(cxp, cyp, 42, 11, col_alpha(0xFFFFFFFF, 0.75f));
        ellipse(cxp + 22, cyp - 6, 26, 9, col_alpha(0xFFFFFFFF, 0.75f));
    }
    /* NY State Pavilion skyline to the west (three disc-topped observation
     * towers, 226/150/60 ft, + the yellow Tent of Tomorrow ring), and the
     * Arthur Ashe stadium bowl far right in the southern/eastern legs.
     * Both from the reference photos in art/ref/. */
    if (area <= 2) {
        float px0 = 138 - area * 26 - fmodf(R.cam_z, 90.0f) * 0.15f;
        static const struct { float dx, h, r; } TOW[3] = {{0, 92, 27}, {36, 62, 21}, {64, 36, 15}};
        for (int i = 0; i < 3; i++) {
            float tx = px0 + TOW[i].dx, th2 = TOW[i].h;
            rect(tx - 2.5f, HY - th2, 5, th2, col_alpha(0x9AA0A6FF, 0.9f));
            ellipse(tx, HY - th2 + 3, TOW[i].r, TOW[i].r * 0.34f, col_alpha(0x5E646CFF, 0.95f));
            ellipse(tx, HY - th2, TOW[i].r * 0.82f, TOW[i].r * 0.26f, col_alpha(0xC8CCD0FF, 0.95f));
            if (i == 0) thick_line(tx, HY - th2 - 6, tx, HY - th2 - 16, 1.5f, 0x5E646CFF);
        }
        float ttcx = px0 + 30, ttcy = HY - 15;
        for (int k = 0; k < 20; k++) {
            float a0 = k * 6.2831853f / 20, a1 = (k + 1) * 6.2831853f / 20;
            thick_line(ttcx + cosf(a0) * 54, ttcy + sinf(a0) * 9, ttcx + cosf(a1) * 54, ttcy + sinf(a1) * 9, 3, col_alpha(0xE8B830FF, 0.9f));
        }
        for (int k = -3; k <= 3; k++)
            thick_line(ttcx + k * 16, ttcy + 8, ttcx + k * 16, HY - 2, 2, col_alpha(0xC8A028FF, 0.7f));
    }
    if (area >= 2) {
        float stx = 566 - (area - 2) * 8;
        ellipse(stx, HY - 16, 88, 25, col_alpha(0xB8BCC4FF, 0.85f));
        ellipse(stx, HY - 26, 78, 19, col_alpha(0xD8DCE2FF, 0.85f));
        ellipse(stx, HY - 30, 52, 11, col_alpha(0x8A9098FF, 0.8f));
    }
    float tshift = fmodf(R.cam_z * 0.5f, 36.0f);
    for (int i = -1; i < 20; i++) {
        float bx = i * 36 - tshift;
        int cell = i + (int)(R.cam_z / 36.0f);
        disc(bx + 18, HY - 4 + (whash(cell) % 5), 20 + (whash(cell * 3) % 3) * 5, 0x3E7030FF);
    }
    /* grass + path (Meadow Lake in the west and Willow Lake in the east
     * run beside the path on the left) */
    rect(-vm, HY - 2, SCREEN_W + 2 * vm, 484 - HY + 2, 0x5A9A48FF);
    if (area == 0 || area == 3)
        poly4(proj_x(-24.0f, 240) - 130, proj_y(240) + bob, proj_x(-24.0f, 240), proj_y(240) + bob,
              proj_x(-24.0f, 0), 484, -vm - 40, 484, 0x3E7AC8FF);
    if (area == 0) { /* rowboats + a dragon boat out on Meadow Lake */
        for (int i = 0; i < 3; i++) {
            float d = 62 + i * 52 + (whash(i * 7 + 1) % 18);
            float gx = proj_x(-31.0f - (i % 2) * 5, d), gy = proj_y(d) + bob + sinf(R.t * 2 + i * 2.1f) * 1.2f;
            float k = proj_k(d), bw = 46 * k * 11 * 0.32f, bh = 9 * k * 11 * 0.32f;
            poly4(gx - bw / 2, gy, gx + bw / 2, gy, gx + bw * 0.3f, gy - bh, gx - bw * 0.3f, gy - bh,
                  i == 1 ? 0xD83A28FF : 0xF0F0E8FF);
            rect(gx - bw * 0.18f, gy - bh * 2.1f, bw * 0.36f, bh * 1.2f, 0xF4F0E4FF);
        }
        float d = 150, gx = proj_x(-34.0f, d), gy = proj_y(d) + bob;
        float k = proj_k(d), bw = 120 * k * 11 * 0.32f, bh = 8 * k * 11 * 0.32f;
        poly4(gx - bw / 2, gy, gx + bw / 2, gy, gx + bw * 0.42f, gy - bh, gx - bw * 0.42f, gy - bh, 0xE86828FF);
        for (int i = 0; i < 6; i++)
            disc(gx - bw * 0.36f + i * bw * 0.145f, gy - bh * 1.7f + sinf(R.t * 6 + i) * 1.5f, fmaxf(3 * k, 1.2f), 0xF0C8A0FF);
    }
    if (area == 3) { /* Willow Lake: reed beds along the shore */
        for (int i = 0; i < 22; i++) {
            float d = 6 + i * 7 + (whash(i * 11 + 3) % 4);
            float gx = proj_x(-24.5f, d) - (whash(i * 5 + 1) % 7), gy = proj_y(d) + bob;
            float rh = (14 + whash(i * 3 + 2) % 10) * proj_k(d) * 3.2f;
            thick_line(gx, gy, gx + 2, gy - rh, fmaxf(proj_k(d) * 4, 1.0f), 0x7A9A48FF);
            thick_line(gx + 3, gy, gx + 5, gy - rh * 0.8f, fmaxf(proj_k(d) * 4, 1.0f), 0xC8B078FF);
        }
    }
    poly4(CX - 52, HY, CX + 52, HY, CX + 215, 484, CX - 215, 484, 0x8A8F96FF);
    float z0 = floorf((R.cam_z - 4) / 8.0f) * 8.0f;
    for (float wz = z0; wz < R.cam_z + 200; wz += 8) {
        float d = wz - R.cam_z;
        if (d < -2) continue;
        float y = proj_y(d) + bob;
        thick_line(proj_x(-9, d), y, proj_x(9, d), y, fmaxf(proj_k(d) * 5.0f, 1.0f), col_alpha(0x5E646CFF, 0.8f));
    }
    thick_line(proj_x(-9.5f, 0) - 200, 484, proj_x(-9.5f, 220), proj_y(220) + bob, 2.5f, 0xE8E8E8FF);
    thick_line(proj_x(9.5f, 0) + 200, 484, proj_x(9.5f, 220), proj_y(220) + bob, 2.5f, 0xE8E8E8FF);
    /* tree avenue */
    {
        float b0 = floorf((R.cam_z - 8) / 16.0f) * 16.0f;
        for (int i = 12; i >= 0; i--)
            for (int side = -1; side <= 1; side += 2) {
                float d = b0 + i * 16 - R.cam_z + (side > 0 ? 8 : 0);
                if (d < 1 || d > 200) continue;
                float gx = proj_x(side * 19.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
                float th = 13 * k * 11 * 0.34f;
                thick_line(gx, gy, gx, gy - th, fmaxf(k * 7, 1.2f), 0x6B4E2EFF);
                disc(gx, gy - th - 7 * k, 11 * k + 2, 0x3E7030FF);
                disc(gx - 8 * k, gy - th, 8 * k + 1.5f, 0x35702CFF);
                disc(gx + 8 * k, gy - th, 8 * k + 1.5f, 0x47853AFF);
            }
    }
    draw_lamps_walk(bob);
    if (th == 0) { /* Meadow Lake: food carts on the right */
        float b0 = floorf((R.cam_z - 10) / 34.0f) * 34.0f + 10;
        for (int i = 8; i >= 0; i--) {
            float d = b0 + i * 34 - R.cam_z;
            if (d < 2 || d > 220) continue;
            float gx = proj_x(14.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float w = 30 * k * 11 * 0.32f, h = 16 * k * 11 * 0.32f;
            rect(gx - w / 2, gy - h, w, h, 0xC8C4B8FF);
            rect(gx - w / 2, gy - h, w, h * 0.3f, 0xD83A28FF);
            poly4(gx - w * 0.62f, gy - h - 7 * k, gx + w * 0.62f, gy - h - 7 * k,
                  gx + w * 0.3f, gy - h - 13 * k, gx - w * 0.3f, gy - h - 13 * k, 0xD83A28FF);
        }
    } else if (th == 1) { /* soccer goals */
        float b0 = floorf((R.cam_z - 20) / 85.0f) * 85.0f + 20;
        for (int i = 3; i >= 0; i--) {
            float d = b0 + i * 85 - R.cam_z;
            if (d < 2 || d > 240) continue;
            int side = (i % 2) ? 1 : -1;
            float gx = proj_x(side * 20.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float w = 26 * k * 11 * 0.32f, h = 15 * k * 11 * 0.32f;
            thick_line(gx - w / 2, gy, gx - w / 2, gy - h, fmaxf(k * 5, 1.2f), 0xF0F0E8FF);
            thick_line(gx + w / 2, gy, gx + w / 2, gy - h, fmaxf(k * 5, 1.2f), 0xF0F0E8FF);
            thick_line(gx - w / 2, gy - h, gx + w / 2, gy - h, fmaxf(k * 5, 1.2f), 0xF0F0E8FF);
        }
    } else if (th == 2) { /* Queens Theatre block on the right */
        float b0 = floorf((R.cam_z - 30) / 95.0f) * 95.0f + 30;
        for (int i = 3; i >= 0; i--) {
            float d = b0 + i * 95 - R.cam_z;
            if (d < 2 || d > 240) continue;
            float gx = proj_x(26.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float w = 34 * k * 11 * 0.32f, h = 30 * k * 11 * 0.32f;
            /* the real building: white Theaterama drum + curved glass wall */
            rect(gx - w * 0.48f, gy - h * 0.92f, w * 0.40f, h * 0.92f, 0xE3DED2FF);
            ellipse(gx - w * 0.28f, gy - h * 0.92f, w * 0.20f, h * 0.08f, 0xF2EFE6FF);
            rect(gx - w * 0.08f, gy - h * 0.85f, w * 0.56f, h * 0.85f, 0x7FB8D8FF);
            ellipse(gx + w * 0.20f, gy - h * 0.87f, w * 0.30f, h * 0.09f, 0x2E3438FF);
            rect(gx - w * 0.08f, gy - h * 0.85f, w * 0.56f, h * 0.09f, 0x6E2A4AFF);
            for (int mky = 1; mky < 6; mky++)
                thick_line(gx - w * 0.08f + mky * w * 0.093f, gy - h * 0.85f, gx - w * 0.08f + mky * w * 0.093f, gy, fmaxf(k * 4, 1.0f), 0x2A343CFF);
        }
    } else if (th == 3) { /* skatepark fence + ramps */
        for (int side = -1; side <= 1; side += 2) {
            float xn = proj_x(side * 17.0f, 1), yn = proj_y(1) + bob;
            float xf = proj_x(side * 17.0f, 150), yf = proj_y(150) + bob;
            float hn = 9 * proj_k(1) * 11 * 0.32f, hf = 9 * proj_k(150) * 11 * 0.32f;
            thick_line(xn, yn - hn, xf, yf - hf, 2.5f, 0x7E858EFF);
            thick_line(xn, yn - hn * 0.55f, xf, yf - hf * 0.55f, 2.0f, 0x9AA0A6FF);
        }
        float b0 = floorf((R.cam_z - 20) / 42.0f) * 42.0f + 20;
        for (int i = 5; i >= 0; i--) {
            float d = b0 + i * 42 - R.cam_z;
            if (d < 2 || d > 220) continue;
            int side = (i % 2) ? 1 : -1;
            float gx = proj_x(side * 21.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float w = 30 * k * 11 * 0.32f, h = 13 * k * 11 * 0.32f;
            poly4(gx - w / 2, gy, gx + w / 2, gy, gx + w * 0.22f, gy - h, gx + w * 0.22f, gy - h, 0x9AA0A6FF);
        }
    } else if (th == 4) { /* Willow Lake works depot: cones + sheds */
        float b0 = floorf((R.cam_z - 8) / 20.0f) * 20.0f + 8;
        for (int i = 10; i >= 0; i--) {
            float d = b0 + i * 20 - R.cam_z;
            if (d < 2 || d > 220) continue;
            int side = (i % 2) ? 1 : -1;
            float gx = proj_x(side * 13.5f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float h = 10 * k * 11 * 0.32f, w = 12 * k * 11 * 0.32f;
            poly4(gx - w / 2, gy, gx + w / 2, gy, gx + w * 0.2f, gy - h, gx - w * 0.2f, gy - h, 0xE86828FF);
            rect(gx - w * 0.28f, gy - h * 0.55f, w * 0.56f, h * 0.18f, 0xF4F4F4FF);
        }
        float b1 = floorf((R.cam_z - 24) / 74.0f) * 74.0f + 24;
        for (int i = 3; i >= 0; i--) {
            float d = b1 + i * 74 - R.cam_z;
            if (d < 2 || d > 240) continue;
            float gx = proj_x(-27.0f, d), gy = proj_y(d) + bob, k = proj_k(d);
            float w = 30 * k * 11 * 0.32f, h = 20 * k * 11 * 0.32f;
            rect(gx - w / 2, gy - h, w, h, 0x8A8F96FF);
            thick_line(gx - w * 0.58f, gy - h, gx + w * 0.58f, gy - h, fmaxf(k * 7, 1.5f), 0x5E646CFF);
        }
    }
    /* the Unisphere ahead as you near the fountain */
    if (area >= 4) {
        float d = (SECTOR_Z[5] + 42) - R.cam_z;
        if (d > 4 && d < 280) {
            float gx = proj_x(30.0f, d), gy = proj_y(d) + bob;
            float Rr = clampf(150 * proj_k(d) * 2.0f, 8, 135);
            float lw = fmaxf(Rr * 0.09f, 1.5f);
            float apex_y = gy - Rr * 1.32f;
            thick_line(gx - Rr * 0.42f, gy, gx, apex_y, lw, 0x9AA4B0FF);
            thick_line(gx + Rr * 0.42f, gy, gx, apex_y, lw, 0x9AA4B0FF);
            thick_line(gx, gy, gx, apex_y, lw, 0x9AA4B0FF);
            art_globe(gx, apex_y - Rr * 0.95f, Rr, R.t * 0.12f, 0.42f, 0);
            art_globe(gx, apex_y - Rr * 0.95f, Rr, R.t * 0.12f, 0.42f, 1);
        }
    }
    /* gate posts marking each area boundary */
    for (int b = 0; b < 5; b++) {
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
    int th = sector == 5 ? 0 : AREA_THEME[sector];
    if (th == 0) { /* Meadow Lake promenade / fountain pavement */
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
    } else if (th == 1) { /* soccer pitch */
        rect(-vm, 380, SCREEN_W + 2 * vm, 102, 0x5A9A48FF);
        for (float x = -vm; x < SCREEN_W + vm; x += 90)
            rect(x, 380, 45, 102, col_alpha(0x4E8A3EFF, 0.55f));
        thick_line(-vm, 384, SCREEN_W + vm, 384, 3, 0xF0F0E8FF);
        thick_line(CX, 384, CX, 482, 3, 0xF0F0E8FF);
        ellipse(CX, 438, 92, 17, 0x00000000);
        ring(CX, 438, 46, col_alpha(0xF0F0E8FF, 0.9f), 2);
        disc(CX, 438, 3, 0xF0F0E8FF);
    } else if (th == 2) { /* theatre plaza + red carpet */
        rect(-vm, 378, SCREEN_W + 2 * vm, 104, 0x6E6268FF);
        thick_line(-vm, 378, SCREEN_W + vm, 378, 4, 0x8A7A82FF);
        poly4(CX - 42, 378, CX + 42, 378, CX + 150, 484, CX - 150, 484, 0x9A2438FF);
        thick_line(CX - 42, 378, CX - 150, 484, 3, 0xC8A028FF);
        thick_line(CX + 42, 378, CX + 150, 484, 3, 0xC8A028FF);
        for (float x = -vm + 30; x < SCREEN_W + vm; x += 86)
            thick_line(x, 382, x, 482, 2, col_alpha(0x4A4248FF, 0.7f));
    } else if (th == 3) { /* skatepark concrete */
        rect(-vm, 378, SCREEN_W + 2 * vm, 104, 0xABAFB2FF);
        thick_line(-vm, 378, SCREEN_W + vm, 378, 4, 0x6A6E72FF);
        for (float x = -vm + 30; x < SCREEN_W + vm; x += 86)
            thick_line(x, 382, x, 482, 2, col_alpha(0x7E858EFF, 0.45f));
        thick_line(-vm, 424, SCREEN_W + vm, 424, 2, col_alpha(0x7E858EFF, 0.45f));
    } else { /* Willow Lake works gravel yard */
        rect(-vm, 380, SCREEN_W + 2 * vm, 102, 0xA89A7EFF);
        thick_line(-vm, 380, SCREEN_W + vm, 380, 4, 0x8A7A5EFF);
        for (int i = 0; i < 40; i++) {
            float px = -vm + (whash(i * 3) % 720), py = 392 + (whash(i * 7) % 80);
            disc(px, py, 2 + (whash(i) % 3), col_alpha(0x7E6E52FF, 0.7f));
        }
        thick_line(-vm, 430, SCREEN_W + vm, 430, 3, col_alpha(0x7E6E52FF, 0.8f));
        thick_line(-vm, 456, SCREEN_W + vm, 456, 3, col_alpha(0x7E6E52FF, 0.8f));
    }
}

static void rail_draw_back(Game *g) {
    (void)g;
    if (R.mode == R_MOVE) { draw_park_world(); return; }
    /* stopped: the pre-rendered painted backdrop of this place + its deck */
    int area = area_at(R.cam_z);
    float pan = stop_pan(area) + sinf(R.t * 0.45f) * 10;
    art_bg_pan(LOC_BG[area], pan, WHITE);
    draw_deck(area);
}

/* ------------------------------------------------------------------ actors */
static void draw_enemy(Game *g, Enemy *e) {
    float s = e->s;
    float fall = (e->state == E_KO) ? clampf(e->ko_t * 1.6f, 0, 1) : 0;
    float sink = fall * 52 * s;
    float hy = enemy_head_y(e) + sink;
    float fade = e->state == E_KO && e->ko_t > 0.75f ? clampf((1.1f - e->ko_t) / 0.35f, 0, 1) : 1;
    if (e->state == E_FLEE) fade = clampf(1.4f - e->ko_t, 0, 1) * 0.94f + 0.06f;
static const u32 AREA_SHIRT[5][3] = {
        {0xF0EDE4FF, 0xD83A28FF, 0x2868C8FF},  /* vendors: whites + aprons */
        {0xD83A28FF, 0x2868C8FF, 0xF0F0E8FF},  /* soccer kits */
        {0x6E2A6EFF, 0x2A2A3AFF, 0xC8A028FF},  /* theatre costumes */
        {0x3A6E9AFF, 0xC83A6EFF, 0x50A050FF},  /* skater hoodies */
        {0xE87828FF, 0xE87828FF, 0x3A6E9AFF},  /* park workers: hi-vis */
    };
    u32 shirt = col_alpha(e->type == T_CIV ? e->shirt : AREA_SHIRT[e->area][(int)e->seed % 3], fade),
        skin = col_alpha(e->skin, fade);
    u32 hair = col_alpha(e->hair, fade);
    float tw = (e->type == T_HEAVY ? 21 : 17) * s;

    ellipse(e->x, e->gy + 3, 26 * s, 7 * s, col_alpha(0x00000066, fade));
    /* torso (the crate covers everything below its top edge) */
    float torso_y = hy + 10 * s;
    rect(e->x - tw, torso_y, tw * 2, 46 * s, shirt);
    disc(e->x - tw, torso_y + 4 * s, 7.5f * s, shirt);
    disc(e->x + tw, torso_y + 4 * s, 7.5f * s, shirt);
    if (e->type == T_HEAVY) rect(e->x - tw, torso_y + 6 * s, tw * 2, 24 * s, col_alpha(0x36343CFF, fade));
    if (e->area == 0 && e->type != T_CIV) rect(e->x - tw, torso_y + 22 * s, tw * 2, 16 * s, col_alpha(0xF4F0E4FF, fade));
    if (e->area == 4 && e->type != T_CIV) rect(e->x - tw, torso_y + 20 * s, tw * 2, 6 * s, col_alpha(0xD8D8D8FF, fade));
    if (e->type == T_CIV) rect(e->x - 5 * s, torso_y + 18 * s, 10 * s, 10 * s, col_alpha(0xFFE040FF, fade));
    /* head */
    disc(e->x, hy, 12.5f * s, skin);
    if (e->type == T_CIV) {
        ellipse(e->x, hy - 6 * s, 12 * s, 7 * s, hair);
        disc(e->x + 10 * s, hy - 10 * s, 5 * s, hair);
    } else if (e->area == 0) { /* vendor cap / chef hat for the cook */
        if (e->type == T_HEAVY) {
            rect(e->x - 10 * s, hy - 26 * s, 20 * s, 14 * s, col_alpha(0xF4F0E4FF, fade));
            ellipse(e->x, hy - 27 * s, 12 * s, 6 * s, col_alpha(0xF4F0E4FF, fade));
            rect(e->x - 11 * s, hy - 14 * s, 22 * s, 4 * s, col_alpha(0xD83A28FF, fade));
        } else {
            ellipse(e->x, hy - 6 * s, 12 * s, 7 * s, col_alpha(0xD83A28FF, fade));
            rect(e->x - 12 * s, hy - 4 * s, 24 * s, 3.5f * s, col_alpha(0xB02818FF, fade));
        }
    } else if (e->area == 1) { /* soccer sweatband */
        ellipse(e->x, hy - 5 * s, 12 * s, 7 * s, hair);
        rect(e->x - 11 * s, hy - 6 * s, 22 * s, 5 * s, col_alpha(e->type == T_HEAVY ? 0xF0C028FF : 0xF0F0E8FF, fade));
    } else if (e->area == 2) { /* theatre: knight helmet or stage hair + ruff */
        if (e->type == T_HEAVY) {
            ellipse(e->x, hy - 4 * s, 13 * s, 10 * s, col_alpha(0x9AA4B0FF, fade));
            rect(e->x - 8 * s, hy - 2 * s, 16 * s, 3 * s, col_alpha(0x14161AFF, fade));
            thick_line(e->x, hy - 14 * s, e->x, hy - 24 * s, 4 * s, col_alpha(0xD83A28FF, fade));
        } else {
            ellipse(e->x, hy - 5 * s, 12 * s, 7 * s, hair);
            ellipse(e->x, hy + 13 * s, 15 * s, 5 * s, col_alpha(0xF4E8D8FF, fade));
        }
    } else if (e->area == 3) { /* skater: backwards cap / helmet */
        if (e->type == T_HEAVY) {
            ellipse(e->x, hy - 6 * s, 13 * s, 8 * s, col_alpha(0x36343CFF, fade));
            rect(e->x - 13 * s, hy - 5 * s, 26 * s, 3.5f * s, col_alpha(0x78682AFF, fade));
        } else {
            ellipse(e->x, hy - 6 * s, 12 * s, 7 * s, col_alpha(0x2868C8FF, fade));
            rect(e->x - 20 * s, hy - 4 * s, 10 * s, 3.5f * s, col_alpha(0x1E4A8AFF, fade));
        }
    } else { /* park workers: hard hat */
        ellipse(e->x, hy - 6 * s, 13 * s, 8 * s, col_alpha(e->type == T_HEAVY ? 0xF0C028FF : 0xF4F0E4FF, fade));
        rect(e->x - 14 * s, hy - 5 * s, 28 * s, 3.5f * s, col_alpha(e->type == T_HEAVY ? 0xD8A818FF : 0xD8D8D0FF, fade));
        if (e->type == T_HEAVY) rect(e->x - 9 * s, hy - 1 * s, 18 * s, 4 * s, col_alpha(0x14161AFF, fade));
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
    } else if (e->type == T_MOB && (e->state == E_AIM || e->state == E_RISE)) {
        thick_line(e->x + tw, torso_y + 6 * s, gun_x, gun_y, 7 * s, shirt);
        thick_line(e->x - tw, torso_y + 6 * s, e->x - 15 * s, hy - 17 * s, 7 * s, shirt);
        {
            float hx2 = e->x - 16 * s, hy2 = hy - 19 * s;
            if (e->area == 1) {
                disc(hx2, hy2, 7 * s, col_alpha(0xF0F0E8FF, fade));
                disc(hx2 - 2 * s, hy2 - 2 * s, 2 * s, col_alpha(0x14161AFF, fade));
            } else if (e->area == 3) {
                spr(SPR_BOARD, hx2, hy2, 9 * s, 1, 0.5f, col_alpha(WHITE, fade));
            } else if (e->area == 4) {
                thick_line(hx2 - 4 * s, hy2 + 5 * s, hx2 + 3 * s, hy2 - 5 * s, 4 * s, col_alpha(0x9AA4B0FF, fade));
                ring(hx2 + 4 * s, hy2 - 6 * s, 3.5f * s, col_alpha(0x9AA4B0FF, fade), 2);
            } else {
                disc(hx2, hy2, 6 * s, col_alpha(AREA_PROJ_COL[e->area], fade));
                if (e->area == 0) rect(hx2 - 2 * s, hy2 - 9 * s, 4 * s, 5 * s, col_alpha(0xC87A30FF, fade));
            }
        }
    } else {
        /* both hands on the gun, barrel toward the camera */
        thick_line(e->x - tw, torso_y + 6 * s, gun_x - 4 * s, gun_y + 3 * s, 7 * s, shirt);
        thick_line(e->x + tw, torso_y + 6 * s, gun_x, gun_y, 8 * s, shirt);
        float gw = (e->type == T_HEAVY ? 11 : 8) * s;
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
        thick_line(gun_x + 12 * s, gun_y, tx, ty, 1.6f, col_alpha(0xFF2828FF, 0.45f + 0.3f * u));
        float rr = lerpf(30.0f, 9.0f, u);
        ring(tx, ty, rr, col_alpha(0xFF4040FF, 0.9f), 2);
        disc(tx, ty, 2.5f, col_alpha(0xFF4040FF, 0.9f));
        if (sinf(R.t * (10 + 20 * u)) > -0.2f)
            text_c(e->x, hy - 30 * s, 0.85f, 0xFF4040FF, "!");
        /* aim progress pip under the crate line */
        bar(e->x - 16 * s, e->gy - 50 * s, 32 * s, 4, u, 0xFF4040FF, 0x400000FF);
    }
    if (e->type == T_CIV && e->state != E_KO && e->state != E_FLEE && e->expose > 0.4f)
        text_c(e->x, hy - 28 * s, 0.5f, 0x7FE8FFFF, "CIVILIAN!");
    if ((e->type == T_HEAVY || e->type == T_MOB) && e->hp < e->hp_max && e->state != E_KO)
        bar(e->x - 18 * s, hy - 24 * s, 36 * s, 4, e->hp / (float)e->hp_max, 0xFFC040FF, 0x402800FF);
    (void)fade;
}

static void draw_shark(Game *g) {
    (void)g;
    if (!R.shark_up) return;
    if (R.sstate == SH_CIRCLE || R.sstate == SH_TELE) {
        ellipse(R.fin_x, POOL_Y + 20, 30, 7, 0x00000040);
        if (R.sstate == SH_TELE) {
            float u = R.dur > 0 ? clampf(R.sst / R.dur, 0, 1) : 1;
            float blink = 0.5f + 0.4f * (0.5f + 0.5f * sinf(R.sst * 12));
            ring(R.x0, POOL_Y + 6, 34, col_alpha(0xFF3030FF, blink), 3);
            ring(R.x0, POOL_Y + 6, 28 + 10 * u, col_alpha(0xFFFFFFFF, blink), 3);
            text_c(R.x0, POOL_Y - 64, 1.4f, col_alpha(0xFFFF40FF, 0.4f + blink), "!");
        }
        spr(SPR_FIN, R.fin_x, R.fin_y, 1.0f, R.fin_dir, 0, WHITE);
        return;
    }
    if (R.sstate == SH_BREACH) {
        float u = clampf(R.sst / R.dur, 0, 1);
        int id = u < 0.35f ? SPR_SHARK : (u < 0.72f ? SPR_SHARK_OPEN : SPR_SHARK_THRASH);
        float vx = (R.x1 - R.x0) / R.dur;
        float vy = -cosf(u * 3.14159f) * 3.14159f * 165 / R.dur;
        float tilt = clampf(atan2f(vy, fabsf(vx) + 1.0f), -0.9f, 0.9f);
        float hgt = clampf((POOL_Y + 20 - R.by) / 180, 0, 1);
        ellipse(R.bx, POOL_Y + 10, 60 + 40 * hgt, 10, col_alpha(0x00000066, 1 - hgt * 0.5f));
        spr(id, R.bx, R.by, 1.6f, R.bdir, tilt * R.bdir, WHITE);
        if (R.hurt > 0) spr_sil(id, R.bx, R.by, 1.6f, R.bdir, tilt * R.bdir, 0xFFFFFF80);
        float ex, ey, mx, my; int exposed;
        shark_weak(&ex, &ey, &mx, &my, &exposed);
        if (exposed) {
            ring(ex, ey, 20 + 3 * sinf(R.t * 9), col_alpha(0xFFE040FF, 0.9f), 3);
            ring(mx, my, 28 + 3 * sinf(R.t * 9 + 1), col_alpha(0xFF4040FF, 0.9f), 3);
            text_c(mx, my - 44, 0.6f, 0xFFC0B0FF, "x2");
        }
        return;
    }
    if (R.sstate == SH_BITE) {
        float sc = R.bite_sc;
        float tilt = 0.12f * sinf(R.t * 3);
        spr(SPR_SHARK_OPEN, R.bite_x, R.bite_y, sc, R.bdir, tilt, WHITE);
        if (R.hurt > 0) spr_sil(SPR_SHARK_OPEN, R.bite_x, R.bite_y, sc, R.bdir, tilt, 0xFFFFFF80);
        float lineup_u = R.bite_lineup > 0 ? clampf(R.sst / R.bite_lineup, 0, 1) : 1;
        float blink = 0.45f + 0.35f * lineup_u + 0.3f * sinf(R.sst * (10 + 20 * lineup_u));
        ring(R.bite_x, R.bite_y + 10, 88, col_alpha(0xFF2020FF, blink), 5);
        ring(R.bite_x, R.bite_y + 10, 88 * (1 - lineup_u) + 14,
             col_alpha(lineup_u > 0.8f ? 0xFF4030FF : 0xFFE040FF, 0.9f), 3);
        float f = clampf(R.bite_dmg / (float)R.bite_need, 0, 1);
        text_c(clampf(R.bite_x, 145, 495), R.bite_y + 104,
               0.7f, 0xFFE040FF, R.sst >= R.bite_lineup ? "SNAP!" : "STOP IT!");
        bar(R.bite_x - 60, R.bite_y + 130, 120, 10, f, 0x60FF60FF, 0x400000FF);
        return;
    }
    /* recoil / dead: sinking */
    spr(SPR_SHARK, R.bx, R.by, 1.6f, R.bdir, 0.35f * R.bdir, R.sstate == SH_RECOIL ? WHITE : 0xC8D4E8FF);
}

static void draw_hammers(Game *g) {
    (void)g;
    for (int i = 0; i < 6; i++) {
        typeof(R.ham[0]) *h = &R.ham[i];
        if (!h->active) continue;
        float hx, hy; ham_pos(h, &hx, &hy);
        float u = clampf(h->t / h->dur, 0, 1);
        ellipse(hx, lerpf(POOL_Y + 14, 456, u), 26, 6, 0x00000050);
        float tilt = clampf((0.5f - u) * 1.6f, -0.8f, 0.8f) * (h->x1 > h->x0 ? 1 : -1);
        spr(SPR_HAMMER_LEAP, hx, hy, 1.05f, h->x1 > h->x0 ? 1 : -1, tilt, WHITE);
        if (h->spitter) ring(hx, hy, 34, col_alpha(0x50C8FFFF, 0.8f), 2);
    }
}

/* Cover that belongs to the place: food carts and trash cans, benches and
 * goals, theatre crates and curtains, skate ledges and cones, work
 * barricades, and the fountain barrier at the finale. */
static void draw_cover(int sector, float sx, float gy, float s, int barrel) {
    if (sector == 0) { /* food court */
        if (barrel) {
            rect(sx - 17 * s, gy - 38 * s, 34 * s, 40 * s, 0x7E858EFF);
            ellipse(sx, gy - 38 * s, 18 * s, 6 * s, 0x9AA0A6FF);
            rect(sx - 8 * s, gy - 34 * s, 3 * s, 34 * s, 0x6E747AFF);
            rect(sx + 5 * s, gy - 34 * s, 3 * s, 34 * s, 0x6E747AFF);
        } else {
            rect(sx - 34 * s, gy - 36 * s, 68 * s, 36 * s, 0xC8C4B8FF);
            rect(sx - 34 * s, gy - 36 * s, 68 * s, 10 * s, 0xD83A28FF);
            rect(sx - 34 * s, gy - 16 * s, 68 * s, 4 * s, 0x9A9484FF);
            disc(sx - 22 * s, gy - 2 * s, 6 * s, 0x3A3A3AFF);
            disc(sx + 22 * s, gy - 2 * s, 6 * s, 0x3A3A3AFF);
            thick_line(sx, gy - 36 * s, sx, gy - 52 * s, 3 * s, 0x8A8F96FF);
            poly4(sx - 26 * s, gy - 52 * s, sx + 26 * s, gy - 52 * s,
                  sx + 14 * s, gy - 62 * s, sx - 14 * s, gy - 62 * s, 0xD83A28FF);
        }
        return;
    }
    if (sector == 1) { /* soccer fields */
        if (barrel) {
            thick_line(sx - 26 * s, gy, sx - 26 * s, gy - 44 * s, 4 * s, 0xF0F0E8FF);
            thick_line(sx + 26 * s, gy, sx + 26 * s, gy - 44 * s, 4 * s, 0xF0F0E8FF);
            thick_line(sx - 26 * s, gy - 44 * s, sx + 26 * s, gy - 44 * s, 4 * s, 0xF0F0E8FF);
            for (int k = -2; k <= 2; k++)
                thick_line(sx + k * 11 * s, gy - 42 * s, sx + k * 11 * s, gy - 4 * s, 1.2f, col_alpha(0xFFFFFFFF, 0.5f));
        } else {
            rect(sx - 34 * s, gy - 22 * s, 68 * s, 7 * s, 0x8A6A44FF);
            rect(sx - 34 * s, gy - 40 * s, 68 * s, 10 * s, 0x7A5A38FF);
            rect(sx - 30 * s, gy - 30 * s, 5 * s, 30 * s, 0x5E4A2EFF);
            rect(sx + 25 * s, gy - 30 * s, 5 * s, 30 * s, 0x5E4A2EFF);
            rect(sx - 34 * s, gy - 15 * s, 68 * s, 4 * s, 0x6B4E2EFF);
        }
        return;
    }
    if (sector == 2) { /* Queens Theatre */
        if (barrel) {
            rect(sx - 30 * s, gy - 46 * s, 60 * s, 48 * s, 0x9A2438FF);
            for (int k = -2; k <= 2; k++)
                thick_line(sx + k * 12 * s, gy - 46 * s, sx + k * 12 * s, gy - 4 * s, 3 * s, col_alpha(0x6E1424FF, 0.8f));
            for (int k = -2; k <= 2; k++)
                disc(sx + k * 12 * s, gy - 3 * s, 3 * s, 0xC8A028FF);
        } else {
            rect(sx - 33 * s, gy - 46 * s, 66 * s, 48 * s, 0x8A6134FF);
            rect(sx - 33 * s, gy - 46 * s, 66 * s, 8 * s, 0xB8874AFF);
            disc(sx, gy - 24 * s, 9 * s, 0xF0E0B8FF);
            thick_line(sx - 20 * s, gy - 40 * s, sx + 20 * s, gy - 8 * s, 4 * s, 0x7A552CFF);
            rect_outline(sx - 33 * s, gy - 46 * s, 66 * s, 48 * s, 0x5E3F20FF, 3);
        }
        return;
    }
    if (sector == 3) { /* skatepark ledges + cones */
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
    /* park works + fountain: barricades and cones */
    if (barrel) {
        rect(sx - 17 * s, gy - 5 * s, 34 * s, 6 * s, 0xC85018FF);
        rect(sx - 13 * s, gy - 20 * s, 26 * s, 16 * s, 0xE86828FF);
        rect(sx - 8 * s, gy - 34 * s, 16 * s, 15 * s, 0xE86828FF);
        rect(sx - 4 * s, gy - 45 * s, 8 * s, 12 * s, 0xE86828FF);
        rect(sx - 10 * s, gy - 27 * s, 20 * s, 5 * s, 0xF4F4F4FF);
    } else {
        rect(sx - 35 * s, gy - 36 * s, 70 * s, 28 * s, 0xF0F0E8FF);
        for (int k = -1; k <= 1; k++)
            thick_line(sx + k * 22 * s - 6 * s, gy - 34 * s, sx + k * 22 * s + 6 * s, gy - 12 * s, 7 * s, 0xD83A28FF);
        rect(sx - 35 * s, gy - 36 * s, 70 * s, 5 * s, 0xC8C8BCFF);
        rect(sx - 30 * s, gy - 9 * s, 7 * s, 10 * s, 0x8A8F96FF);
        rect(sx + 23 * s, gy - 9 * s, 7 * s, 10 * s, 0x8A8F96FF);
    }
}

static void rail_draw_boss(Game *g) {
    /* reacting enemies first (far ones), shark, then near enemies */
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s < 1.05f) draw_enemy(g, &R.en[i]);
    draw_shark(g);
    draw_hammers(g);
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s >= 1.05f) draw_enemy(g, &R.en[i]);
}

static void rail_draw_front(Game *g) {
    float vm = view_margin;
    /* cover crates: projected live while driving, parked at the slots when stopped */
    if (R.mode == R_STOP || R.mode == R_GO || R.mode == R_BOSS || R.mode == R_DONE) {
        for (int i = 0; i < 4; i++) {
            float d = SLOT_D[i];
            float k = proj_k(d);
            float s = clampf(k * 1.85f, 0.3f, 1.25f);
            draw_cover(AREA_THEME[R.sector], CX + SLOT_WX[i] * k * 16.5f, proj_y(d) + 8, s, (int)SLOT_BARREL[i]);
        }
    } else if (R.mode == R_MOVE) {
        for (int i = 0; i < 4; i++) {
            float d = SECTOR_Z[R.sector] + SLOT_D[i] - R.cam_z;
            if (d < 1 || d > 220) continue;
            float k = proj_k(d);
            float s = clampf(k * 1.85f, 0.3f, 1.25f);
            draw_cover(AREA_THEME[R.sector], CX + SLOT_WX[i] * k * 16.5f, proj_y(d) + 6, s, (int)SLOT_BARREL[i]);
        }
    }
    /* sector status under the boss bar */
    if (R.mode == R_MOVE)
        text_c(CX, 68, 0.75f, col_alpha(0xFFE040FF, 0.85f), ">> SECTOR %d: %s >>", R.sector + 1, LOC_NAME[R.sector]);
    else if (R.mode == R_STOP) {
        int left = sector_left();
        text_c(CX, 68, 0.75f, 0xFF6060FF, "SECTOR %d - %s: %d THUG%s LEFT!", R.sector + 1, LOC_NAME[R.sector], left, left == 1 ? "" : "S");
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (R.en[i].active && R.en[i].type == T_CIV && R.en[i].state != E_FLEE) {
                text_c(CX, 96, 0.55f, 0x7FE8FFFF, "WATCH FOR CIVILIANS!");
                break;
            }
    } else if (R.mode == R_BOSS)
        text_c(CX, 68, 0.75f, 0xFF6060FF, "TAKE DOWN THE SHARK!");
    /* first-person pistol, bobbing with your steps while walking */
    float bob = (R.mode == R_MOVE) ? sinf(R.t * 9.0f) * 2.5f * clampf(R.vel / DRIVE_SPEED, 0, 1) : sinf(R.t * 1.8f) * 0.9f;
    float gx2 = CX + 92, gy2 = 468 + bob;
    thick_line(gx2 + 4, gy2 + 2, gx2 + 13, gy2 + 22, 13, 0x24282FFF);
    rect(gx2 - 8, gy2 - 34, 17, 38, 0x2A2E36FF);
    rect(gx2 - 8, gy2 - 34, 17, 9, 0x454E5EFF);
    rect(gx2 - 2, gy2 - 40, 4, 7, 0x454E5EFF);
    disc(gx2 + 3, gy2 + 4, 8, 0xC89868FF);
    disc(gx2, gy2 - 30, 2.2f, 0x14161AFF);
    /* ammo (per player, bottom-right) */
    int row = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!g->pl[i].joined) continue;
        float y = 414 + row * 18;
        text(408 - vm * 0.0f, y - 6, 0.5f, g->pl[i].color, "P%d", i + 1);
        if (R.reload[i] > 0) {
            if (sinf(R.t * 18) > -0.4f) text(446, y - 6, 0.55f, 0xFF4040FF, "RELOAD!");
        } else {
            for (int k = 0; k < MAG_SIZE; k++)
                rect(446 + k * 9, y, 5, 11, k < R.ammo[i] ? 0xFFE8B0FF : 0x4A4A4AFF);
        }
        row++;
    }
}

/* ---------------------------------------------------------------- shooting */
static int near2(float ax, float ay, float bx, float by, float rr) {
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr;
}

static int rail_shoot_ready(Game *g, int player) { (void)g; return R.reload[player] <= 0; }

static int rail_shoot(Game *g, int player, float x, float y, float r, int power) {
    if (R.reload[player] > 0) return HIT_NONE;
    if (--R.ammo[player] <= 0) {
        R.ammo[player] = 0;
        R.reload[player] = RELOAD_T;
        sound_play(SFX_RELOAD);
        game_popup(g, x, y - 14, g->pl[player].color, "RELOADING!");
    }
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
                if (e->expose > 0.35f &&
                    (near2(hx, hy, x, y, 14 * s + r) || near2(bx, by, x, y, 24 * s + r))) {
                    e->state = E_FLEE; e->t = 0; e->ko_t = 0;
                    sound_play(SFX_ERROR);
                    game_damage_team(g, DMG_CIV, hx, hy);
                    game_popup(g, hx, hy - 30, 0xFF6060FF, "CIVILIAN!");
                    return HIT_ARMOR;
                }
                continue;
            }
            /* headshot: one hit drops pistol/tosser, costs the brute double */
            if (e->expose > 0.4f && near2(hx, hy, x, y, 13 * s + 6 + r)) {
                e->hurt = 0.12f;
                if (e->type == T_HEAVY) {
                    e->hp -= 2 * power;
                    game_damage_boss(g, player, 5 * power, hx, hy);
                    if (e->hp <= 0) ko_enemy(g, e, player, 1);
                } else ko_enemy(g, e, player, 1);
                return HIT_WEAK;
            }
            /* body */
            float bx, by; enemy_center(e, &bx, &by);
            if (e->expose > 0.55f && near2(bx, by, x, y, 25 * s + 4 + r)) {
                e->hp -= power;
                e->hurt = 0.12f;
                game_damage_boss(g, player, 2 * power, bx, by);
                game_particles(g, x, y, 5, e->shirt, 180, 4, 200);
                if (e->hp <= 0) ko_enemy(g, e, player, 0);
                result = HIT_WEAK;
                if (r < 20) return result;
                continue;
            }
            /* cover absorbs the shot */
            if (x > e->x - 33 * s && x < e->x + 33 * s &&
                y > e->gy - 46 * s && y < e->gy + 2) {
                game_particles(g, x, y, 4, 0xC8A868FF, 140, 3, 320);
                if (rand() % 5 == 0) game_popup(g, x, y, 0xC8A868FF, AREA_THEME[R.sector] == 1 ? "HEDGE!" : (AREA_THEME[R.sector] == 3 ? "LEDGE!" : "CRATE!"));
                result = HIT_ARMOR;
            }
        }
    }
    if (R.shark_up && !g->boss_dead) {
        for (int i = 0; i < 6; i++) {
            typeof(R.ham[0]) *h = &R.ham[i];
            if (!h->active) continue;
            float hx, hy; ham_pos(h, &hx, &hy);
            if (near2(hx, hy, x, y, 26 + r)) {
                h->hp -= power;
                game_damage_boss(g, player, 3 * power, hx, hy);
                game_spark(g, hx, hy, 26);
                if (h->hp <= 0) {
                    h->active = 0;
                    game_damage_boss(g, player, 6, hx, hy);
                    game_popup(g, hx, hy - 26, 0x60FF60FF, "HAMMER DOWN!");
                    game_particles(g, hx, hy, 12, 0x7FC8E8FF, 240, 5, 300);
                    if (h->t / h->dur < 0.8f) game_hitstop(g, 0.04f);
                }
                return HIT_WEAK;
            }
        }
        float ex, ey, mx, my; int exposed;
        shark_weak(&ex, &ey, &mx, &my, &exposed);
        if (exposed) {
            if (near2(ex, ey, x, y, 15 + r)) {
                int dmg = 5 * power;
                game_damage_boss(g, player, dmg, ex, ey);
                R.hurt = 0.1f;
                if (R.sstate == SH_BITE) R.bite_dmg += dmg;
                return HIT_WEAK;
            }
            float mr = (R.sstate == SH_BITE ? 30 : 22) + r;
            if (near2(mx, my, x, y, mr)) {
                int mult = (R.sstate == SH_BITE && R.sst < R.bite_lineup) ? 2 : 1;
                int dmg = 4 * power * mult;
                game_damage_boss(g, player, dmg, mx, my);
                R.hurt = 0.1f;
                if (R.sstate == SH_BITE) R.bite_dmg += dmg;
                return HIT_WEAK;
            }
        }
        if (result == HIT_NONE) {
            int on_body = 0;
            if (R.sstate == SH_BREACH && fabsf(x - R.bx) < 95 && fabsf(y - R.by) < 62) on_body = 1;
            if (R.sstate == SH_BITE && fabsf(x - R.bite_x) < 95 * R.bite_sc && fabsf(y - R.bite_y) < 70 * R.bite_sc) on_body = 1;
            if ((R.sstate == SH_CIRCLE || R.sstate == SH_TELE) && near2(R.fin_x, R.fin_y, x, y, 30 + r)) on_body = 1;
            if (on_body) return HIT_ARMOR;
        }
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
    if (R.shark_up) {
        if (which % 2 == 0) { /* even bots take hammerheads */
            for (int i = 0; i < 6; i++) {
                if (!R.ham[i].active) continue;
                ham_pos(&R.ham[i], x, y);
                return 1;
            }
        }
        float ex, ey, mx, my; int exposed;
        shark_weak(&ex, &ey, &mx, &my, &exposed);
        if (exposed) { *x = mx; *y = my; return 1; } /* mouth: bigger target, counts toward the bite meter */
        for (int i = 0; i < 6; i++) {
            if (!R.ham[i].active) continue;
            ham_pos(&R.ham[i], x, y);
            return 1;
        }
    }
    return 0;
}

/* --------------------------------------------------------------- projectiles */
static void rail_draw_proj(Game *g, const Proj *p) {
    (void)g;
    float r = p->cur_r;
    ellipse(p->x + r * 0.2f, p->y + r * 0.45f, r * 0.9f, r * 0.45f, 0x00000050);
    float a = p->spin * 1.7f;
    if (p->kind == PK_FOOD) { /* hot dog */
        float dx = cosf(a), dy = sinf(a) * 0.6f;
        thick_line(p->x - dx * r * 0.62f, p->y - dy * r * 0.62f, p->x + dx * r * 0.62f, p->y + dy * r * 0.62f, r * 0.5f, 0xD88A40FF);
        thick_line(p->x - dx * r * 0.5f, p->y - dy * r * 0.5f - r * 0.1f, p->x + dx * r * 0.5f, p->y + dy * r * 0.5f - r * 0.1f, r * 0.26f, 0x9A4A20FF);
    } else if (p->kind == PK_BALL) { /* soccer ball */
        disc(p->x, p->y, r * 0.6f, 0xF0F0E8FF);
        disc(p->x + cosf(a) * r * 0.3f, p->y + sinf(a) * r * 0.3f, r * 0.18f, 0x14161AFF);
        disc(p->x + cosf(a + 2.1f) * r * 0.34f, p->y + sinf(a + 2.1f) * r * 0.34f, r * 0.14f, 0x14161AFF);
        disc(p->x - r * 0.15f, p->y - r * 0.2f, r * 0.12f, 0xFFFFFFA0);
    } else if (p->kind == PK_PIE) { /* thrown pie */
        disc(p->x, p->y, r * 0.62f, 0xB8BCC4FF);
        disc(p->x, p->y - r * 0.08f, r * 0.48f, 0xF8F2E4FF);
        disc(p->x, p->y - r * 0.22f, r * 0.13f, 0xD83A28FF);
    } else if (p->kind == PK_BOARDK) { /* flying skateboard */
        spr(SPR_BOARD, p->x, p->y, r * 1.5f, 1, p->spin * 2.2f, WHITE);
    } else if (p->kind == PK_TOOL) { /* wrench */
        float dx = cosf(a), dy = sinf(a);
        thick_line(p->x - dx * r * 0.55f, p->y - dy * r * 0.55f, p->x + dx * r * 0.3f, p->y + dy * r * 0.3f, r * 0.22f, 0x9AA4B0FF);
        ring(p->x + dx * r * 0.48f, p->y + dy * r * 0.48f, r * 0.26f, 0x9AA4B0FF, 3);
        disc(p->x - dx * r * 0.58f, p->y - dy * r * 0.58f, r * 0.16f, 0x9AA4B0FF);
    } else if (p->kind == PK_SPIT) { /* waterspout glob */
        spr(SPR_SPOUT, p->x, p->y, r * 1.3f, 1, -p->spin * 1.5f, WHITE);
    } else { /* shell fallback */
        glow(p->x, p->y, r * 0.85f, col_alpha(0xFF9A40FF, 0.55f));
        disc(p->x, p->y, r * 0.52f, 0xFF9040FF);
        disc(p->x, p->y, r * 0.28f, 0xFFD8A0FF);
    }
}

const BossDef BOSS_PARK = {
    .name = "CORONA PARK",
    .tagline = "Vendors, thespians, skaters - and the shark",
    .implemented = 1,
    .base_hp = 410,
    .hp_per_extra_player = 170,
    .init = rail_init,
    .update = rail_update,
    .draw_back = rail_draw_back,
    .draw_boss = rail_draw_boss,
    .draw_front = rail_draw_front,
    .shoot = rail_shoot,
    .demo_target = rail_demo_target,
    .shoot_ready = rail_shoot_ready,
    .draw_proj = rail_draw_proj,
};
