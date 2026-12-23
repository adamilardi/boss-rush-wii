/* CORONA PARK CRAWL - fight on approach, holding only for surviving enemies.
 * The shark: fin telegrams, breaches (eye/mouth weak points), a STOP IT!
 * bite meter, hammerheads between attacks. Phases by remaining HP:
 * 1 (>60%), 2 FRENZY (<=60%), 3 FEEDING FRENZY (<=25%).
 *
 * Controls are the usual ones (point + A shoot, hold B charged blast) plus
 * independent selectable weapons and automatic reloads (weapons.c).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "weapons.h"
#include "sound.h"
#include "park_world.h"
#include "megajaw_mesh.h"

#define HY          232.0f   /* horizon y */
#define CX          320.0f
#define DRIVE_SPEED 15.0f    /* walking speed, world units per second */
#define MAX_ENEMIES 6

enum { R_MOVE, R_STOP, R_BOSS, R_DONE };
enum { T_FAST, T_MOB, T_HEAVY, T_CIV };
enum { E_WAIT, E_DUCK, E_RISE, E_AIM, E_FIRE, E_BACK, E_KO, E_FLEE };
enum { PK_BOOT = 1, PK_FOOD, PK_BALL, PK_BOARDK, PK_PIE, PK_BANANA, PK_FLASK, PK_SPIT };
enum { SH_CIRCLE, SH_TELE, SH_BREACH, SH_BITE, SH_RECOIL };
#define POOL_Y 362.0f
#define DMG_CHOMP 18
#define HAM_FRONT 3
#define BITE_SNAP 0.45f

static const char *const LOC_NAME[SEC_COUNT] = {
    "WILLOW LAKE", "MEADOW LAKE", "SOCCER FIELDS", "MALOOF SKATEPARK",
    "NY STATE PAVILION", "QUEENS ZOO", "NY HALL OF SCIENCE", "UNISPHERE FOUNTAIN"
};
/* Each stop 0..6 has its own unique enemy cast, props, and projectiles. */
static const int AREA_THEME[SEC_COUNT] = {WILLOW, MEADOW, FIELDS, SKATE, THEATRE, ZOO, SCIENCE, WILLOW};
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
    unsigned collected;
    float cam_z, vel, leg_t;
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
static const int   E_HP[4]    = {1, 2, 3, 0};            /* fast, mob, heavy */
static const float AIM_T[4]   = {1.15f, 1.35f, 1.75f, 0};
static const float E_DZ[4]    = {0.48f, 0.40f, 0.42f, 0};
static const int   E_DMG[4]   = {3, 4, 4, 0};
static const int   KO_DMG[4]  = {3, 5, 9, 0};            /* boss damage per KO */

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
    float k = park_ground(park_camera(R.cam_z, R.vel), e->wx, e->wz, x, y);
    float build = e->type == T_HEAVY ? 1.24f : 1.0f;
    if (e->area == ZOO && e->type == T_HEAVY) build = 1.40f; /* giant runaway grizzly bear! */
    else if (e->area == ZOO && e->type == T_FAST) build = 0.84f; /* nimble escaped monkey! */
    else if (e->area == SCIENCE && e->type == T_HEAVY) build = 1.32f; /* bulky Apollo spacesuit */
    else if (e->area == WILLOW && e->type == T_HEAVY) build = 1.30f;
    *sc = k * .113f * build;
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
        e->dur = frand(0.65f, 1.35f);
        float early = R.sector == 0 ? 1.25f : R.sector == 1 ? 1.12f : 1.0f;
        e->aim_dur = AIM_T[type] * early / (1.0f + 0.04f * (nplayers(g) - 1));
        if (type == T_CIV) { e->state = E_RISE; e->dur = 0.5f; }
        return;
    }
}

static void setup_sector(Game *g, int sector) {
    R.queue_n = 0;
    int np = nplayers(g);
    if (sector == WILLOW) {          /* Willow Lake trail: gentle warm-up (no heavy yet) */
        queue_spawn(T_FAST, 1, 0); queue_spawn(T_FAST, 2, 1.2f);
        queue_spawn(T_MOB, 3, 2.5f);
    } else if (sector == MEADOW) {   /* Meadow Lake & Boathouse: food vendors + civilian */
        queue_spawn(T_FAST, 0, 0); queue_spawn(T_CIV, 1, 0.9f);
        queue_spawn(T_MOB, 2, 1.4f); queue_spawn(T_MOB, 3, 2.7f);
    } else if (sector == FIELDS) {   /* LIE crossing & Soccer Fields: first heavy (goalie) */
        queue_spawn(T_FAST, 0, 0); queue_spawn(T_CIV, 1, 0.9f);
        queue_spawn(T_MOB, 2, 1.5f); queue_spawn(T_HEAVY, 3, 2.9f);
    } else if (sector == SKATE) {    /* Maloof Skatepark (Astral Fountain): skaters */
        queue_spawn(T_MOB, 1, 0); queue_spawn(T_FAST, 2, 0.9f);
        queue_spawn(T_MOB, 3, 1.9f); queue_spawn(T_HEAVY, 0, 3.1f);
    } else if (sector == THEATRE) {  /* Queens Theatre & NY State Pavilion: thespians + knight */
        queue_spawn(T_MOB, 1, 0); queue_spawn(T_FAST, 0, 0.9f);
        queue_spawn(T_CIV, 3, 1.3f); queue_spawn(T_HEAVY, 2, 2.4f);
    } else if (sector == ZOO) {      /* Queens Zoo & Carousel: monkeys, keepers, grizzly */
        queue_spawn(T_FAST, 3, 0); queue_spawn(T_MOB, 0, 0.9f);
        queue_spawn(T_CIV, 2, 1.4f); queue_spawn(T_HEAVY, 1, 2.6f);
    } else if (sector == SCIENCE) {  /* NY Hall of Science & Rocket Park */
        queue_spawn(T_FAST, 0, 0); queue_spawn(T_MOB, 1, 0.9f);
        queue_spawn(T_FAST, 3, 1.8f); queue_spawn(T_HEAVY, 2, 2.8f);
    }
    if (np >= 3 && sector >= SKATE && sector < FOUNTAIN) queue_spawn(T_FAST, sector % 4, 5.5f);
    (void)g;
}

/* ----------------------------------------------------------------- firing */
static int area_kind(int area) {
    static const int KINDS[7] = {PK_BOOT, PK_FOOD, PK_BALL, PK_BOARDK, PK_PIE, PK_BANANA, PK_FLASK};
    return (area >= 0 && area < 7) ? KINDS[area] : PK_BOOT;
}
static const char *const AREA_THROW[7] = {
    "OLD BOOT!", "HOT DOG!", "GOAL!", "KICKFLIP!", "PIE TIME!", "GO BANANAS!", "EUREKA!"
};
static const u32 AREA_PROJ_COL[7] = {
    0x7A5030FF, 0xD88A40FF, 0xF0F0E8FF, 0x8040C0FF, 0xF4E8D8FF, 0xFFE038FF, 0x48FF88FF
};
static const char *const AREA_COVER_MSG[7] = {
    "PLANK!", "CART!", "BENCH!", "LEDGE!", "CASE!", "CRATE!", "CONSOLE!"
};

static float shoulder_width(const Enemy *e) {
    return e->type == T_HEAVY ? 20 : e->type == T_FAST ? 13 : 16;
}

static void enemy_fire(Game *g, Enemy *e) {
    float px, py;
    int who = game_nearest_player(g, e->x, e->gy, &px, &py);
    if (who >= 0) { e->aim_tx = px; e->aim_ty = py; }
    float hx = e->x + (shoulder_width(e)-3)*e->s;
    float hy = enemy_head_y(e) + 8*e->s;
    int kind = area_kind(e->area);
    int ai = (e->area >= 0 && e->area < 7) ? e->area : 0;
    u32 col = AREA_PROJ_COL[ai];
    u32 splat = e->area == SCIENCE ? 0x50FF90B8 : (e->area == THEATRE ? 0xF8F0DCB8 : 0xC0B090C0);
    if (e->type == T_FAST) {
        float arc = e->area == FIELDS ? 25 : 60;
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  arc, 28, 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = splat; }
    } else if (e->type == T_MOB) {
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  130, 28, (e->area == THEATRE || e->area == SKATE) ? 2 : 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = splat; }
        game_popup(g, e->x, enemy_head_y(e) - 26, 0xFFC040FF, AREA_THROW[ai]);
    } else if (e->type == T_HEAVY) {
        int spread3 = e->area >= THEATRE;
        for (int k = -1; k <= 1; k++) {
            if (!spread3 && k == 0) continue; /* 2-shot fan in mid sectors, 3-shot in late sectors */
            Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx + k * 60, e->aim_ty + (k ? 16 : 0),
                                      E_DZ[e->type] * frand(0.92f, 1.05f), 70, 28, 1, E_DMG[e->type], col);
            if (p) { p->kind = kind; p->splat = splat; }
        }
        game_popup(g, e->x, enemy_head_y(e) - 28, 0xFFE040FF, AREA_THROW[ai]);
        game_shake(g, 5);
    }
    e->fired_once = 1;
}

/* Rendering, bot aim and hit tests all sample the same animated mesh. */
static SharkPose park_shark_pose(void) {
    float u=R.dur>0 ? clampf(R.sst/R.dur,0,1) : 0;
    float pitch=.35f, yaw=.22f, distance=490, gape=R.open;
    if (R.sstate==SH_BREACH) {
        pitch=-.84f*cosf(u*3.14159f);
        yaw=.28f*sinf(u*3.14159f);
        distance=490-54*sinf(u*3.14159f);
        gape=.45f+.43f*sinf(u*3.14159f);
    } else if (R.sstate==SH_BITE) {
        yaw=lerpf(.18f,1.28f,ease(u));
        pitch=lerpf(-1.12f,-.12f,ease(u));
        distance=lerpf(660,425,ease(u))-105*ease((R.sst-R.bite_lineup)/BITE_SNAP);
        gape*=1.15f;
    }
    SharkPose pose={R.bx,R.by,distance,R.bdir,cosf(pitch),sinf(pitch),
                    cosf(yaw),sinf(yaw),gape,R.t*14,26};
    if (R.sstate==SH_BITE) {
        float mx,my;
        shark_target(&pose,SHARK_MOUTH,&mx,&my);
        pose.x+=R.bite_x-mx;
        pose.y+=R.bite_y+155*(1-ease(R.sst/.3f))-my+90*ease(R.dead_t);
    }
    return pose;
}

static void shark_weak(float *ex,float *ey,float *mx,float *my,int *exposed) {
    *exposed=R.sstate==SH_BREACH ||
             (R.sstate==SH_BITE && R.sst>.3f && R.sst<R.bite_lineup);
    if (!*exposed) return;
    SharkPose pose=park_shark_pose();
    shark_target(&pose,SHARK_EYE,ex,ey);
    shark_target(&pose,SHARK_MOUTH,mx,my);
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
    R.mode = R_STOP; R.sector = 0; R.cam_z = SECTOR_Z[0];
    R.phase = 1; R.fin_x = CX - 200; R.fin_y = POOL_Y; R.fin_dir = 1; R.bdir = 1;
    setup_sector(g, 0);
    game_banner(g, "CORONA PARK!", 3.0f);
}

/* ---------------------------------------------------------------- enemies */
static void set_estate(Enemy *e, int st, float dur) { e->state = st; e->t = 0; e->dur = dur; }

static void ko_enemy(Game *g, Enemy *e, int player, int headshot) {
    e->state = E_KO; e->t = 0; e->ko_t = 0;
    sound_play_at(SFX_POP, e->x);
    int dmg = KO_DMG[e->type] + (headshot ? 3 : 0);
    float hx = e->x, hy = enemy_head_y(e) - 6;
    game_damage_boss(g, player, dmg, hx, hy);
    game_popup(g, hx, hy - 26, headshot ? 0xFFE040FF : 0x60FF60FF,
               headshot ? "HEADSHOT!" : "DOWN!");
    game_particles(g, hx, hy, 10, e->shirt, 200, 5, 300);
    game_spark(g, hx, hy, 30);
    if (headshot) game_hitstop(g, 0.05f);
}

static int aiming_hostiles(void) {
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].type != T_CIV && R.en[i].state == E_AIM) n++;
    return n;
}

static void update_enemy(Game *g, Enemy *e, float dt) {
    if (e->hurt > 0) e->hurt -= dt;
    if (e->state != E_FLEE && e->state != E_WAIT)
        slot_screen(e, &e->x, &e->gy, &e->s);
    if (!in_fight(g) && !g->boss_dead && e->state != E_KO && e->state != E_FLEE) {
        /* Hold behind cover during the intro banner so nobody ambushes on frame 1. */
        e->expose = 0.2f;
        return;
    }
    e->t += dt;
    float ed = e->wz - R.cam_z;
    int fighting = in_fight(g) && (R.mode == R_STOP || R.mode == R_BOSS || ed < 28);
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
                int max_aim = R.sector == WILLOW ? 1 : 2;
                if (!fighting || aiming_hostiles() >= max_aim) {
                    /* Stay visible and exposed, waiting a beat for an attack slot. */
                    e->t = e->dur;
                    break;
                }
                set_estate(e, E_AIM, e->aim_dur * frand(0.92f, 1.15f) * (e->fired_once ? 0.90f : 1.0f));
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
            set_estate(e, E_DUCK, frand(0.85f, 1.55f) * (e->type == T_HEAVY ? 1.25f : 1.0f) *
                              (1.0f - 0.04f * R.sector));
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
        R.bite_sc = 1.1f; R.open = 0;
        R.bite_dmg = 0;
        R.bite_need = 55 + 25 * (nplayers(g) - 1);
        R.bite_done = 0;
        R.last_bite = 1;
        R.bdir = R.bite_x < CX ? 1 : -1;
        R.bite_lineup = BITE_T[R.phase];
        set_shark_state(SH_BITE, R.bite_lineup + BITE_SNAP);
        sound_play_at(SFX_BITE, R.bite_x);
        game_warn(g);
    } else {
        R.last_bite = 0;
        R.combo = R.phase >= 3 ? 1 : 0;
        R.x0 = R.fin_x < CX ? frand(90, 200) : frand(440, 550);
        R.x1 = CX + (CX - R.x0) * frand(0.7f, 1.1f);
        set_shark_state(SH_TELE, 0.65f);
        sound_play_at(SFX_BREACH, R.x0);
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
            sound_play_at(SFX_BLOCK, R.bite_x);
            splash_at(g, R.bite_x, POOL_Y, 26);
            game_shake(g, 8); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.2f);
            R.bx = R.bite_x; R.by = R.bite_y;
            set_shark_state(SH_RECOIL, 0.9f);
            R.atk_timer = 1.8f;
        } else if (R.sst >= R.dur) {
            sound_play_at(SFX_SLAM, R.bite_x);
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
    int fighting = in_fight(g);

    /* During intro, only place delay==0 enemies crouched behind cover;
     * staggered wave timers start once ST_FIGHT begins. */
    if (R.mode == R_STOP || R.mode == R_MOVE) {
        for (int i = R.queue_n - 1; i >= 0; i--) {
            if (fighting) R.queue[i].at += dt;
            if (R.queue[i].at >= R.queue[i].delay && (fighting || R.queue[i].delay <= 0)) {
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
        R.cam_z = fminf(R.cam_z + 5 * dt, SECTOR_Z[FOUNTAIN] + 16);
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

    if (!fighting) return;
    if (R.mode == R_STOP && !sector_alive()) {
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *e = &R.en[i];
            if (e->active && e->type == T_CIV && e->state != E_FLEE)
                set_estate(e, E_FLEE, 0);
        }
        R.mode = R_MOVE;
        R.leg_t = 0;
        setup_sector(g, ++R.sector);
    }
    if (R.mode == R_MOVE) {
        float start = SECTOR_Z[R.sector - 1], distance = SECTOR_Z[R.sector] - start;
        R.leg_t += dt;
        float u = R.leg_t * DRIVE_SPEED / distance;
        R.vel = DRIVE_SPEED * 6 * u * (1 - u);
        R.cam_z = start + distance * ease(u);
        /* Rendering and the next input sample use this same camera pose. */
        for (int i=0;i<MAX_ENEMIES;i++) {
            Enemy *e=&R.en[i];
            if (e->active && e->state!=E_FLEE) slot_screen(e,&e->x,&e->gy,&e->s);
        }
        if (u >= 1) {
            R.vel = 0;
            if (R.sector == FOUNTAIN) {
                R.mode = R_BOSS; R.shark_up = 1;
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
            }
        }
    }
}

/* ------------------------------------------------------------------- draw */
static void rail_draw_back(Game *g) {
    (void)g;
    park_draw(park_camera(R.cam_z,R.vel),R.t);
}

/* Character mesh in head-local coordinates. +Z faces the player. Each pair
 * of elliptical sections forms a tapered, directionally lit solid. */
typedef struct { float x,y,s,sn,cs,fade,depth; int flash; } PersonPose;

static guVector person_vertex(const PersonPose *p, guVector v) {
    float z = v.z*p->cs - v.x*p->sn;
    /* Match the park frustum depth while emitting the projected mesh in
     * the HUD matrix. This lets the crate occlude a crouched worker. */
    float depth = p->depth*(1-z*p->s/480);
    float scale = p->s*p->depth/depth;
    float screen_z = 100-1000*(1-2/depth)/(1-2/600.f);
    return (guVector){p->x+(v.x*p->cs+v.z*p->sn)*scale,
                      p->y+(v.y+.08f*z)*scale, screen_z};
}

static void section(const PersonPose *p, guVector a, guVector b,
                    float ra, float rb, float depth, u32 color) {
    static const float circle[12] = {1,.866f,.5f,0,-.5f,-.866f,-1,-.866f,-.5f,0,.5f,.866f};
    float dx=b.x-a.x, dy=b.y-a.y, len=sqrtf(dx*dx+dy*dy);
    float nx=dy/len, ny=-dx/len;
    guVector prev[2] = {0};
#ifdef GEKKO
    GX_Begin(GX_QUADS,GX_VTXFMT0,48);
#endif
    for (int i=0;i<=12;i++) {
        float u=circle[i%12], v=circle[(i+9)%12];
        guVector top=person_vertex(p,(guVector){a.x+nx*ra*u,a.y+ny*ra*u,a.z+depth*ra*v});
        guVector bot=person_vertex(p,(guVector){b.x+nx*rb*u,b.y+ny*rb*u,b.z+depth*rb*v});
        if (i) {
            float light=.55f*v-.45f*u*nx+.35f*(rb-ra)/len;
            u32 c=col_lerp(color,0x101833FF,clampf(.36f-.5f*light,0,.58f));
            if (light>.68f || p->flash) c=col_lerp(c,WHITE,p->flash?.65f:.23f);
            c=col_alpha(c,p->fade);
            guVector q[4]={prev[0],top,bot,prev[1]};
#ifdef GEKKO
            for (int j=0;j<4;j++) {
                GX_Position3f32(q[j].x,q[j].y,q[j].z);
                GX_Color1u32(c);
            }
#else
            u32 colors[4]={c,c,c,c};
            GRRLIB_NGoneFilled(q,colors,4);
#endif
        }
        prev[0]=top; prev[1]=bot;
    }
#ifdef GEKKO
    GX_End();
#endif
}

static void draw_person(const Enemy *e, float hy, float fade, float *hand_x, float *hand_y) {
    int civilian = e->type == T_CIV;
    int heavy = e->type == T_HEAVY;
    int fast = e->type == T_FAST;
    int area = e->area;
    int monkey = !civilian && area == ZOO && fast;
    int bear = !civilian && area == ZOO && heavy;
    int knight = !civilian && area == THEATRE && heavy;
    int astro = !civilian && area == SCIENCE && heavy;
    int scientist = !civilian && area == SCIENCE && !heavy;

    float aim = e->state == E_AIM && !civilian ? ease(e->t / e->dur) : 0;
    float yaw = (CX - e->x) * .0013f + .12f * sinf(R.t * 3 + e->seed) - .27f * aim;
    float x, y;
    float depth = 480 / park_ground(park_camera(R.cam_z, R.vel), e->wx, e->wz, &x, &y);
    PersonPose p = {e->x, hy, e->s, sinf(yaw), cosf(yaw), fade, depth, e->hurt > 0};
    float w = shoulder_width(e);

    /* Per-section themed outfits, skin/fur, sleeves, gloves, and headgear! */
    u32 pants = 0x25416AFF, boot = 0x272337FF, sleeve = 0x25416AFF;
    u32 vest = e->shirt, tape = WHITE, hat = e->hair, face_col = e->skin, glove = boot;
    if (civilian) {
        vest = e->shirt; hat = e->hair; tape = 0xFFE040FF; sleeve = e->shirt;
    } else if (area == WILLOW) {
        /* Swamp Anglers & Yellow-Slicker Marsh Warden */
        vest = heavy ? 0xF5BE24FF : 0x527340FF;
        sleeve = heavy ? 0xF5BE24FF : 0x8F7E58FF;
        pants = 0x344632FF; /* rubber waders */
        tape = heavy ? 0x243440FF : 0xC8A055FF;
        hat = heavy ? 0xF5BE24FF : 0xCBB078FF;
    } else if (area == MEADOW) {
        /* Hot-Dog Vendors & Giant-Toque Master Chef */
        vest = 0xF6F1E2FF; sleeve = heavy ? WHITE : 0xE23B2EFF;
        tape = 0xDB281CFF; hat = heavy ? WHITE : 0xDB281CFF;
    } else if (area == FIELDS) {
        /* Queens FC Strikers & Neon-Glove Goalie */
        vest = heavy ? 0x76E638FF : (e->slot % 2 ? 0x235ECCFF : 0xE13628FF);
        sleeve = vest; pants = 0x1E2638FF; tape = WHITE;
        hat = e->hair;
        if (heavy) glove = 0xFF7224FF; /* oversized orange goalie gloves */
    } else if (area == SKATE) {
        /* 90s Maloof Skaters & Helmeted Heavy */
        static const u32 HOODIES[4] = {0x3894B8FF, 0x8C42B8FF, 0xF07428FF, 0x2E8C6AFF};
        vest = HOODIES[e->slot % 4]; sleeve = vest; pants = 0x353C4EFF;
        tape = 0xFFE040FF; hat = heavy ? 0x1E2430FF : 0xE03A2EFF;
    } else if (area == THEATRE) {
        /* Shakespearean Thespians & Gleaming Silver Prop Knight */
        if (knight) {
            vest = 0xB8C6D4FF; sleeve = 0x94A4B6FF; pants = 0x627082FF;
            tape = 0xE8B838FF; hat = 0xC4D2E0FF; glove = 0x78889AFF;
        } else {
            vest = e->slot % 2 ? 0x862258FF : 0x3A3482FF; sleeve = vest;
            tape = 0xF5C84CFF; hat = 0x681A44FF;
        }
    } else if (area == ZOO) {
        if (monkey) {
            vest = 0x7A4B28FF; sleeve = 0x7A4B28FF; pants = 0x6A3E20FF;
            face_col = 0xE6C292FF; tape = 0xE6C292FF; glove = 0x5A341AFF;
        } else if (bear) {
            vest = 0x2E8248FF; sleeve = 0x5E381EFF; pants = 0x523018FF;
            face_col = 0x643C22FF; tape = 0xF5C84CFF; glove = 0x3A2010FF;
        } else { /* Safari Zookeeper in khaki + pith helmet */
            vest = 0xCBB47CFF; sleeve = 0xCBB47CFF; pants = 0x7C6842FF;
            tape = 0x583E24FF; hat = 0xEFE6C8FF;
        }
    } else if (area == SCIENCE) {
        if (astro) {
            vest = 0xF2F6FAFF; sleeve = 0xE6EEF5FF; pants = 0xE4ECF4FF;
            tape = 0xD83828FF; hat = WHITE; glove = 0x3262B8FF;
        } else { /* Mad Scientists in white lab coats + neon goggles */
            vest = 0xF4F7FAFF; sleeve = 0xF0F4F8FF; pants = 0x36445CFF;
            tape = 0x32C88AFF; hat = 0xF5F7FAFF; glove = 0x3C2A58FF;
        }
    }

#ifdef GEKKO
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
#endif
    /* Bend the knees into the crouch, keeping boots on the ground. */
    float foot = lerpf(38, 74, e->expose);
    float belt = foot * .61f;
    for (int d = -1; d <= 1; d += 2) {
        float lx = d * w * .56f;
        guVector knee = {lx * 1.35f, (foot + belt) * .5f, 5 + 10 * (1 - e->expose)};
        section(&p, (guVector){lx, belt - 4, 0}, knee, 8, 6, 1, pants);
        section(&p, knee, (guVector){lx * 1.5f, foot - 4, 0}, 6, 5, 1, pants);
        section(&p, (guVector){lx * 1.5f, foot - 9, 0}, (guVector){lx * 1.5f, foot, 4}, 6, 8, 1.3f, boot);
    }
    section(&p, (guVector){0, 8, 0}, (guVector){0, 16, 0}, 8, w, .66f, vest);
    section(&p, (guVector){0, 16, 0}, (guVector){0, belt, 0}, w, w * .85f, .66f, vest);
    section(&p, (guVector){0, belt - 10, 0}, (guVector){0, belt - 6, 0}, w, w, .72f, tape);
    section(&p, (guVector){0, belt - 3, 0}, (guVector){0, belt + 3, 0}, w * .95f, w * .95f, .75f, boot);

    /* Special torso accessories per section */
    if (!civilian && area == THEATRE && !knight) {
        /* Ruffled white Elizabethan collar */
        section(&p, (guVector){0, 9, 0}, (guVector){0, 13, 0}, w * .85f, w * .92f, .85f, WHITE);
    } else if (astro) {
        /* Twin silver oxygen tanks on the astronaut's back */
        for (int d = -1; d <= 1; d += 2)
            section(&p, (guVector){d * 7, 12, -10}, (guVector){d * 7, belt - 4, -10}, 5.5f, 5.5f, 1, 0xC8D4E0FF);
    } else if (monkey) {
        /* Curving monkey tail swaying behind */
        float wag = sinf(R.t * 7 + e->seed) * 6;
        section(&p, (guVector){0, belt - 4, -8}, (guVector){wag, belt - 16, -15}, 3.2f, 2.4f, 1, 0x7A4B28FF);
    } else if (scientist) {
        /* Bright green/purple lab tie down the white lab coat */
        section(&p, (guVector){0, 12, w * .52f}, (guVector){0, belt - 6, w * .54f}, 3.5f, 2.0f, .5f, 0x38D488FF);
    }

    for (int d = -1; d <= 1; d += 2) {
        float lift = d == 1 ? e->expose : 0;
        float release = d == 1 ? ease((aim - .83f) / .17f) : 0;
        if (e->state == E_BACK && d == 1) {
            release = 1 - ease(e->t / .32f);
            lift = release;
        }
        if (civilian) lift = .92f + .1f * sinf(R.t * 9 + d);
        if (e->state == E_KO) lift = 1;
        guVector shoulder = {d * w * .84f, 16, 0}, elbow = {d * (w + 9), 31 - 24 * lift, 3};
        guVector hand = {d * (w + 4 + 5 * aim - 9 * release), 36 - 49 * lift + 18 * release, 13 - 18 * aim + 30 * release};
        section(&p, shoulder, elbow, 8, 6, 1, sleeve);
        section(&p, elbow, hand, 6, 5, 1, (knight || astro || bear || monkey) ? sleeve : face_col);
        float gr = (area == FIELDS && heavy) ? 8.5f : 6.0f;
        section(&p, (guVector){hand.x, hand.y - gr, hand.z}, (guVector){hand.x, hand.y + gr, hand.z}, gr, gr, 1, glove);
        if (d == 1) {
            guVector h = person_vertex(&p, hand);
            *hand_x = h.x; *hand_y = h.y;
            /* Held projectile preview while winding up */
            if (!civilian && lift > .5f && (e->state == E_RISE || e->state == E_AIM)) {
                u32 color = AREA_PROJ_COL[area < 7 ? area : 0];
                guVector mid = {hand.x, hand.y - 10, hand.z};
                if (area == SCIENCE) {
                    /* Glowing green Erlenmeyer flask */
                    section(&p, (guVector){mid.x, mid.y - 9, mid.z}, (guVector){mid.x, mid.y - 3, mid.z}, 2.5f, 2.5f, 1, 0xD8F8FFFF);
                    section(&p, (guVector){mid.x, mid.y - 3, mid.z}, (guVector){mid.x, mid.y + 6, mid.z}, 2.5f, 8.0f, 1, 0x48FF88FF);
                } else if (area == ZOO) {
                    /* Curved golden banana */
                    section(&p, (guVector){mid.x - 8, mid.y - 5, mid.z}, (guVector){mid.x, mid.y + 3, mid.z}, 2.5f, 4.2f, 1, 0xFFE038FF);
                    section(&p, (guVector){mid.x, mid.y + 3, mid.z}, (guVector){mid.x + 8, mid.y - 5, mid.z}, 4.2f, 2.5f, 1, 0xFFE038FF);
                } else if (area == WILLOW) {
                    /* Old brown rubber boot */
                    section(&p, (guVector){mid.x, mid.y - 8, mid.z}, (guVector){mid.x, mid.y + 3, mid.z}, 4.5f, 4.5f, 1, 0x7A5030FF);
                    section(&p, (guVector){mid.x, mid.y + 1, mid.z}, (guVector){mid.x + 8, mid.y + 3, mid.z}, 4.5f, 3.8f, 1, 0x5C3A20FF);
                } else {
                    float radius = area == SKATE ? 13 : 7.5f;
                    float height = area == FIELDS ? 7 : 3.5f;
                    section(&p, (guVector){mid.x, mid.y - height, mid.z}, mid, 2, radius, 1, color);
                    section(&p, mid, (guVector){mid.x, mid.y + height, mid.z}, radius, 2, 1, color);
                }
            }
        }
    }

    /* Head + custom animal snouts / ears / helmets / wild hair */
    if (astro) {
        /* Spherical white Apollo helmet with gleaming gold-mirrored bubble visor! */
        section(&p, (guVector){0, -14, 0}, (guVector){0, 0, 0}, 6, 15, 1, WHITE);
        section(&p, (guVector){0, 0, 0}, (guVector){0, 12, 0}, 15, 10, 1, WHITE);
        section(&p, (guVector){0, -6, 9}, (guVector){0, 5, 9}, 10, 9.5f, .6f, 0xF8B828FF);
        section(&p, (guVector){-3, -3, 14}, (guVector){-1, 0, 14}, 3, 2, .5f, 0xFFF7C0FF); /* specular glint */
    } else if (knight) {
        /* Gleaming silver medieval helm + dark visor slit + tall red feather plume! */
        section(&p, (guVector){0, -14, 0}, (guVector){0, 12, 0}, 12, 11, 1, 0xC6D4E2FF);
        section(&p, (guVector){0, -2, 10}, (guVector){0, 2, 10}, 9, 9, .5f, 0x1A202CFF);
        section(&p, (guVector){0, -24, -4}, (guVector){0, -13, 2}, 3, 7, 1.5f, 0xE22E28FF);
    } else {
        section(&p, (guVector){0, -7, 0}, (guVector){0, 8, 0}, 12, 11, .94f, face_col);
        section(&p, (guVector){0, 8, 0}, (guVector){0, 13, 0}, 11, 6, .94f,
                (area == WILLOW && heavy) ? 0x3E2A1CFF : face_col);
        if (bear) {
            /* Round grizzly bear ears + protruding cream snout & shiny black nose */
            for (int d = -1; d <= 1; d += 2)
                section(&p, (guVector){d * 10, -14, 0}, (guVector){d * 10, -7, 0}, 5.5f, 5.5f, .9f, 0x523018FF);
            section(&p, (guVector){0, 2, 11}, (guVector){0, 9, 12}, 7.5f, 6.5f, .8f, 0xD8B084FF);
            section(&p, (guVector){0, 1, 16}, (guVector){0, 4, 16}, 3.2f, 2.6f, .7f, 0x181414FF);
        } else if (monkey) {
            /* Big round monkey ears + brown crown tuft */
            for (int d = -1; d <= 1; d += 2)
                section(&p, (guVector){d * 13, -4, 0}, (guVector){d * 13, 3, 0}, 5.0f, 5.0f, .7f, 0x7A4B28FF);
            section(&p, (guVector){0, -12, 0}, (guVector){0, -5, 0}, 9, 12, 1, 0x7A4B28FF);
        }
        /* Eyes / glowing lab goggles / shades */
        for (int d = -1; d <= 1; d += 2) {
            if (scientist) {
                section(&p, (guVector){d * 5.2f, -3, 10}, (guVector){d * 5.2f, 4, 10}, 5.5f, 5.5f, .6f, 0x263240FF);
                section(&p, (guVector){d * 5.2f, -1.5f, 13}, (guVector){d * 5.2f, 2.5f, 13}, 3.6f, 3.6f, .5f, 0x58FF80FF);
            } else {
                section(&p, (guVector){d * 5, -2, 10}, (guVector){d * 5, 4, 10}, 4.5f, 4.2f, .6f, boot);
                section(&p, (guVector){d * 5 - 1, -1, 13}, (guVector){d * 5, 1, 13}, 1.2f, 1.2f, 1, 0x83ECFFFF);
            }
        }
        /* Section-specific hats & wild hair */
        if (civilian || area == FIELDS) {
            section(&p, (guVector){0, -14, 0}, (guVector){0, -6, 0}, 5, 13, 1, e->hair);
            if (area == FIELDS && !civilian)
                section(&p, (guVector){0, -7, 0}, (guVector){0, -4, 0}, 13, 13, 1, WHITE); /* athletic headband */
        } else if (scientist) {
            /* Wild spiky Einstein hair tufts! */
            for (int d = -1; d <= 1; d += 2) {
                section(&p, (guVector){d * 12, -13, -2}, (guVector){d * 15, -4, -1}, 6, 5, 1, 0xF2F6FAFF);
                section(&p, (guVector){d * 8, -19, -2}, (guVector){d * 10, -11, -1}, 5, 6, 1, WHITE);
            }
            section(&p, (guVector){0, -17, -2}, (guVector){0, -10, -2}, 9, 12, 1, 0xE8EEF4FF);
        } else if (bear || monkey) {
            /* Already drew animal ears/crown */
        } else if (area == MEADOW && heavy) {
            /* Giant puffy white Master Chef toque! */
            section(&p, (guVector){0, -11, 0}, (guVector){0, -4, 0}, 11, 12, 1, WHITE);
            section(&p, (guVector){0, -26, 0}, (guVector){0, -11, 0}, 15, 12, 1, WHITE);
            section(&p, (guVector){0, -30, 0}, (guVector){0, -24, 0}, 8, 15, 1, 0xF8F8F8FF);
        } else if (area == SKATE && !heavy) {
            /* Backwards skater cap */
            section(&p, (guVector){0, -14, 0}, (guVector){0, -5, 0}, 10, 13, 1, hat);
            section(&p, (guVector){0, -6, -8}, (guVector){0, -3, -8}, 10, 10, .8f, hat); /* backwards brim */
        } else if (area == THEATRE) {
            /* Velvet Shakespearean beret + golden feather plume */
            section(&p, (guVector){-2, -15, 0}, (guVector){0, -6, 0}, 15, 12, 1, hat);
            section(&p, (guVector){10, -24, 0}, (guVector){7, -12, 0}, 2.5f, 4.0f, .8f, 0xFFE040FF);
        } else if (area == ZOO) {
            /* Safari zookeeper dome pith helmet */
            section(&p, (guVector){0, -17, 0}, (guVector){0, -7, 0}, 5, 14, 1, hat);
            section(&p, (guVector){0, -7, 0}, (guVector){0, -4, 0}, 17, 17, 1, 0xDFD2B0FF);
        } else {
            /* Willow angler bucket hat / Meadow vendor cap / Skate helmet */
            section(&p, (guVector){0, -17, 0}, (guVector){0, -13, 0}, 4, 11, 1, hat);
            section(&p, (guVector){0, -13, 0}, (guVector){0, -5, 0}, 11, 14, 1, hat);
            section(&p, (guVector){0, -5, 1}, (guVector){0, -2, 1}, area == WILLOW ? 18 : 15, area == WILLOW ? 18 : 15, 1, hat);
            if (area == WILLOW)
                section(&p, (guVector){0, -8, 0}, (guVector){0, -5, 0}, 14.5f, 14.5f, 1, 0xE0442CFF); /* lure band */
        }
    }
#ifdef GEKKO
    GX_SetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
#endif
}

static void draw_enemy(Game *g, Enemy *e) {
    float s = e->s;
    float fall = (e->state == E_KO) ? clampf(e->ko_t * 1.6f, 0, 1) : 0;
    float sink = fall * 52 * s;
    float hy = enemy_head_y(e) + sink;
    float fade = e->state == E_KO && e->ko_t > 0.75f ? clampf((1.1f - e->ko_t) / 0.35f, 0, 1) : 1;
    if (e->state == E_FLEE) fade = clampf(1.4f - e->ko_t, 0, 1) * 0.94f + 0.06f;
    float gun_x,gun_y;
    draw_person(e,hy,fade,&gun_x,&gun_y);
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
        thick_line(gun_x, gun_y, tx, ty, 1.6f, col_alpha(0xFF2828FF, 0.45f + 0.3f * u));
        float rr = lerpf(30.0f, 9.0f, u);
        ring(tx, ty, rr, col_alpha(0xFF4040FF, 0.9f), 2);
        disc(tx, ty, 2.5f, col_alpha(0xFF4040FF, 0.9f));
        if (sinf(R.t * (10 + 20 * u)) > -0.2f)
            text_c(e->x, hy - 30 * s, 0.85f, 0xFF4040FF, "!");
        /* aim progress pip under the crate line */
        bar(e->x - 16 * s, e->gy - 50 * s, 32 * s, 4, u, 0xFF4040FF, 0x400000FF);
    }
    if (e->type==T_CIV && e->state!=E_FLEE && e->expose>.4f) {
        float y=hy-18*s-21;
        rect(e->x-46,y,92,18,0x062C40F0);
        text_c(e->x,y,.48f,0x90FFFFFF,"CIVILIAN");
    }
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
    SharkPose pose=park_shark_pose();
    shark_shadow(&pose,POOL_Y+10);
    shark_mesh_draw(&pose,R.hurt>0 && !g->calm_mode);
    if (g->boss_dead) return;
    float ex,ey,mx,my;
    int exposed;
    shark_weak(&ex,&ey,&mx,&my,&exposed);
    if (exposed) {
        float pulse=g->calm_mode ? 0 : 2*sinf(R.t*9);
        ring(ex,ey,17+pulse,0xFFDA40FF,3);
        ring(mx,my,(R.sstate==SH_BITE ? 32 : 24)+pulse,0xFF4058FF,3);
    }
    if (R.sstate==SH_BITE) {
        float u=clampf(R.sst/R.bite_lineup,0,1);
        ring(R.bite_x,R.bite_y,90-52*u,0xFF694DCC,3);
        float x=clampf(R.bite_x,110,530);
        float y=fminf(370,R.bite_y+82);
        rect(x-85,y,170,43,0x07152BEA);
        text_c(x,y+2,.65f,0xFFDB52FF,u>=1 ? "SNAP!" : "STOP BITE");
        bar(x-69,y+27,138,9,(float)R.bite_dmg/R.bite_need,0x52E79FFF,0x731D39FF);
    }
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
static void rail_draw_boss(Game *g) {
    /* reacting enemies first (far ones), shark, then near enemies */
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s < 1.05f) draw_enemy(g, &R.en[i]);
    draw_shark(g);
    draw_hammers(g);
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s >= 1.05f) draw_enemy(g, &R.en[i]);
}

/* Shoot the floating supply case. The same world projection drives its
 * hit test and artwork, including when the camera rounds a bend. */
static const Weapon supplies[SEC_COUNT]={
    W_RIFLE,W_SHOTGUN,W_GRENADE,W_PLASMA,W_MINIGUN,W_MEGA,W_RIFLE,W_MEGA
};

static float supply_position(float *x,float *y) {
    if (R.collected & (1u<<R.sector)) return 0;
    float z=SECTOR_Z[R.sector]+19;
    float k=park_ground(park_camera(R.cam_z,R.vel),R.sector%2 ? -22 : 22,z,x,y);
    *y-=k*(17+.55f*sinf(R.t*3));
    return clampf(k*2.6f,17,27);
}

static int park_pickup(Game *g,int player,float x,float y) {
    float cx,cy,r=supply_position(&cx,&cy);
    if (!r || fabsf(cx-x)>r*1.35f || fabsf(cy-y)>r) return 0;
    R.collected|=1u<<R.sector;
    weapons_grant(g,player,supplies[R.sector]);
    game_particles_k(g,cx,cy,16,0x8AFFFFFF,180,4,100,PK_STAR);
    return 1;
}

static void draw_pickup(Game *g) {
    float x,y,r=supply_position(&x,&y);
    if (!r || g->boss_dead) return;
    const WeaponSpec *spec=&arsenal[supplies[R.sector]];
    float w=r*1.28f;
    glow(x,y,r*2.5f,col_alpha(spec->accent,.52f));
    rect(x-w,y-r*.73f,2*w,r*1.46f,0x0B1B33FF);
    rect_outline(x-w,y-r*.73f,2*w,r*1.46f,spec->accent,2);
    rect(x-w*.28f,y-r*.92f,w*.56f,r*.21f,spec->accent);
    for (int j=-1;j<=1;j+=2)
        rect(x+j*w*.74f-r*.07f,y-r*.7f,r*.14f,r*1.4f,spec->accent);
    rect(x-r*.4f,y-r*.11f,r*.8f,r*.22f,WHITE);
    rect(x-r*.11f,y-r*.4f,r*.22f,r*.8f,WHITE);
    rect(x-42,y+r*.73f,84,18,0x07162CEB);
    text_c(x,y+r*.73f,.49f,spec->accent,"%s",spec->name);
}

static void rail_draw_front(Game *g) {
    /* The route stays visible while the camera closes on the next wave. */
    float pad = g->safe_area ? 12.0f : 0.0f;
    float y = 60.0f + pad;
    rect(116, y, 408, 28, 0x081830DF);
    rect(116, y, 4, 28, 0xFFCD42FF);
    for (int i=0;i<SEC_COUNT;i++) {
        u32 ink=i==R.sector ? 0xFFCF45FF : i<R.sector ? 0x56E6C2FF : 0x516783FF;
        rect(128+i*10, i==R.sector ? y+7 : y+11, 7, i==R.sector ? 14 : 6, ink);
    }
    float nz = fminf(0.50f, 196.0f / fmaxf(1, text_width(LOC_NAME[R.sector], 1)));
    text_c(324, y+5, nz, WHITE, "%s", LOC_NAME[R.sector]);
    int left=sector_left();
    if (R.sector==FOUNTAIN)
        text_c(474, y+5, .48f, 0xFFCC4AFF, "MEGAJAW");
    else if (left)
        text_c(474, y+5, .48f, 0xFFCC4AFF, "%d LEFT", left);
    else text_c(474, y+5, .48f, 0x56E6C2FF, "CLEAR");
    for (int i=0;i<MAX_ENEMIES;i++)
        if (R.en[i].active && R.en[i].type==T_CIV && R.en[i].state!=E_FLEE) {
            text_c(CX, y+32, .5f, 0xABFFFFFF, "PROTECT CIVILIANS");
            break;
        }
    draw_pickup(g);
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
                float cr = fminf(r, 18.0f); /* wide explosives don't punish faraway civilians */
                if (e->expose > 0.35f &&
                    (near2(hx, hy, x, y, 14 * s + cr) || near2(bx, by, x, y, 24 * s + cr))) {
                    e->state = E_FLEE; e->t = 0; e->ko_t = 0;
                    sound_play_at(SFX_ERROR, hx);
                    game_damage_team(g, DMG_CIV, hx, hy);
                    game_popup(g, hx, hy - 30, 0xFF6060FF, "CIVILIAN!");
                    if (r<20) return HIT_ARMOR;
                    if (result==HIT_NONE) result=HIT_ARMOR;
                }
                continue;
            }
            int blast = r >= 25.0f; /* grenade / plasma / charged / mega blast through cover */
            /* headshot: one hit drops fast/mob, costs heavy double */
            if (e->expose > 0.30f && near2(hx, hy, x, y, 14 * s + 6 + r)) {
                e->hurt = 0.14f;
                if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.50f); /* flinch delays shot */
                if (e->type == T_HEAVY) {
                    int effective=(e->hp+1)/2;
                    e->hp -= 2 * power;
                    game_damage_boss(g,player,5*(power<effective?power:effective) + (power >= 5 ? 4 : 0),hx,hy);
                    if (e->hp <= 0) ko_enemy(g, e, player, 1);
                } else {
                    if (power >= 5) game_damage_boss(g, player, 3, hx, hy);
                    ko_enemy(g, e, player, 1);
                }
                result=HIT_SIDE_TARGET;
                if (r<20) return result;
                continue;
            }
            /* body (explosive/piercing blasts also hit enemies crouched behind cover) */
            float bx, by; enemy_center(e, &bx, &by);
            if ((blast || e->expose > 0.40f) && near2(bx, by, x, y, 26 * s + 4 + r)) {
                int crouched = e->expose <= 0.40f;
                int effective=power<e->hp?power:e->hp;
                e->hp -= power;
                e->hurt = 0.14f;
                if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.50f);
                game_damage_boss(g, player, 2 * effective + (power >= 5 ? 4 : 0), bx, by);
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
                if (rand() % 5 == 0) {
                    int th = AREA_THEME[R.sector];
                    game_popup(g, x, y, 0xC8A868FF, AREA_COVER_MSG[th < 7 ? th : 0]);
                }
                if (result==HIT_NONE) result=HIT_ARMOR;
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
    float a = p->spin * 1.8f;
    float dx = cosf(a), dy = sinf(a);
    if (p->kind == PK_BOOT) { /* tumbling old rubber fishing boot */
        float bx = p->x, by = p->y;
        thick_line(bx - dy * r * 0.55f, by + dx * r * 0.55f, bx + dy * r * 0.35f, by - dx * r * 0.35f, r * 0.46f, 0x7A5030FF);
        thick_line(bx + dy * r * 0.25f, by - dx * r * 0.25f, bx + dy * r * 0.25f + dx * r * 0.55f, by - dx * r * 0.25f + dy * r * 0.55f, r * 0.40f, 0x5C3A20FF);
        thick_line(bx - dy * r * 0.55f, by + dx * r * 0.55f, bx - dy * r * 0.38f, by + dx * r * 0.38f, r * 0.50f, 0xD8A854FF);
    } else if (p->kind == PK_FOOD) { /* mustard-drizzled hot dog */
        float sx = dx, sy = dy * 0.6f;
        thick_line(p->x - sx * r * 0.65f, p->y - sy * r * 0.65f, p->x + sx * r * 0.65f, p->y + sy * r * 0.65f, r * 0.52f, 0xE6A454FF);
        thick_line(p->x - sx * r * 0.54f, p->y - sy * r * 0.54f - r * 0.08f, p->x + sx * r * 0.54f, p->y + sy * r * 0.54f - r * 0.08f, r * 0.28f, 0xB84426FF);
        thick_line(p->x - sx * r * 0.42f, p->y - sy * r * 0.42f - r * 0.14f, p->x + sx * r * 0.42f, p->y + sy * r * 0.42f - r * 0.14f, r * 0.10f, 0xFFE038FF);
    } else if (p->kind == PK_BALL) { /* soccer ball */
        disc(p->x, p->y, r * 0.62f, 0xF4F4ECFF);
        disc(p->x + cosf(a) * r * 0.3f, p->y + sinf(a) * r * 0.3f, r * 0.19f, 0x14161AFF);
        disc(p->x + cosf(a + 2.1f) * r * 0.34f, p->y + sinf(a + 2.1f) * r * 0.34f, r * 0.15f, 0x14161AFF);
        disc(p->x - r * 0.15f, p->y - r * 0.2f, r * 0.13f, 0xFFFFFFB0);
    } else if (p->kind == PK_PIE) { /* whipped-cream pie with cherry */
        disc(p->x, p->y, r * 0.64f, 0xB8BCC4FF);
        disc(p->x, p->y - r * 0.08f, r * 0.50f, 0xFFF7E8FF);
        disc(p->x, p->y - r * 0.22f, r * 0.14f, 0xE03028FF);
    } else if (p->kind == PK_BOARDK) { /* flying skateboard */
        spr(SPR_BOARD, p->x, p->y, r * 1.5f, 1, p->spin * 2.2f, WHITE);
    } else if (p->kind == PK_BANANA) { /* spinning curved golden banana */
        float x0 = p->x - dx * r * 0.58f, y0 = p->y - dy * r * 0.58f;
        float x2 = p->x + dx * r * 0.58f, y2 = p->y + dy * r * 0.58f;
        float xm = p->x - dy * r * 0.38f, ym = p->y + dx * r * 0.38f;
        thick_line(x0, y0, xm, ym, r * 0.34f, 0xFFE238FF);
        thick_line(xm, ym, x2, y2, r * 0.34f, 0xFFD020FF);
        disc(x0, y0, r * 0.12f, 0x6B4A24FF);
        disc(x2, y2, r * 0.12f, 0x6B4A24FF);
    } else if (p->kind == PK_FLASK) { /* glowing bubbling Erlenmeyer science flask */
        glow(p->x, p->y, r * 1.15f, 0x48FF8880);
        disc(p->x + dy * r * 0.14f, p->y - dx * r * 0.14f, r * 0.52f, 0x3CE878FF);
        disc(p->x + dy * r * 0.10f, p->y - dx * r * 0.10f, r * 0.34f, 0xB8FFD0FF);
        thick_line(p->x, p->y, p->x - dy * r * 0.62f, p->y + dx * r * 0.62f, r * 0.26f, 0xD8F8FFFF);
        ring(p->x + dy * r * 0.14f, p->y - dx * r * 0.14f, r * 0.52f, 0xE8FCFFFF, 2);
    } else if (p->kind == PK_SPIT) { /* waterspout glob */
        spr(SPR_SPOUT, p->x, p->y, r * 1.3f, 1, -p->spin * 1.5f, WHITE);
    } else {
        glow(p->x, p->y, r * 0.85f, col_alpha(0xFF9A40FF, 0.55f));
        disc(p->x, p->y, r * 0.52f, 0xFF9040FF);
        disc(p->x, p->y, r * 0.28f, 0xFFD8A0FF);
    }
}

const BossDef BOSS_PARK = {
    .name = "CORONA PARK",
    .tagline = "Willow Lake to the Unisphere Fountain",
    .implemented = 1,
    .base_hp = 490,
    .hp_per_extra_player = 170,
    .init = rail_init,
    .update = rail_update,
    .draw_back = rail_draw_back,
    .draw_boss = rail_draw_boss,
    .draw_front = rail_draw_front,
    .shoot = rail_shoot,
    .demo_target = rail_demo_target,
    .rail = 1,
    .pickup = park_pickup,
    .draw_proj = rail_draw_proj,
};
