/* CORONA PARK CAMPAIGN - flagship 3D on-rails arcade lightgun campaign.
 *
 * South -> North through Flushing Meadows-Corona Park with:
 *  - Choreographed 3D camera (Willow crane-in, whip-pans, LIE/Pavilion/Rocket
 *    pitch reveals, sprint banking, and 360-degree Unisphere orbit finale).
 *  - 3 Shoot-to-Choose branching forks (8 route permutations):
 *      Fork 1: Meadow Lake Boathouse Chase (West) vs Kiosk Alley (East)
 *      Fork 2: NY State Pavilion + Sir Prop-A-Lot (West) vs Maloof Bowl (East)
 *      Fork 3: Queens Zoo + Barnaby Grizzly (West) vs Rocket Park + Apollo (East)
 *  - 7 enemy archetypes (Popper w/ Virtua Cop 3-stage lock rings, Rusher,
 *    Flanker, Shield-Bearer, Aerial 1-hit AIR KO, Elevated Sniper, Hostage Captor),
 *    Virtua Cop JUSTICE SHOT disarms, and 3 Landmark Mid-Bosses.
 *  - Destructible cover, propane hot-dog carts, hydrant water launchers, Tesla
 *    stun consoles, LIE sign drop, Theatre chandelier, F-1 rocket valve,
 *    2 Secret Bonus Rooms, 8 Hidden Golden Unisphere Emblems, and co-op crates.
 *  - 3-Act Unisphere Megajaw climax (Gills + dotted breach arc, Orbit + Pool
 *    Geysers + Pressure Valve cancel, Golden Storm Sync Break finale).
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

#define CX          320.0f
#define DRIVE_SPEED 17.5f    /* brisk arcade walking speed */
#define MAX_ENEMIES 10
#define MAX_PROPS   32
#define MAX_GEYSERS 3
#define MAX_BONUS   8

enum { R_MOVE, R_STOP, R_FORK, R_BONUS, R_BOSS, R_DONE };
enum { T_FAST, T_MOB, T_HEAVY, T_CIV };
enum { ROLE_POPPER = 0, ROLE_RUSHER, ROLE_FLANKER, ROLE_SHIELD, ROLE_AERIAL, ROLE_SNIPER, ROLE_CAPTOR, ROLE_MIDBOSS };
enum { E_WAIT, E_DUCK, E_RISE, E_AIM, E_FIRE, E_BACK, E_KO, E_FLEE, E_STUN };
enum { PK_BOOT = 1, PK_FOOD, PK_BALL, PK_BOARDK, PK_PIE, PK_BANANA, PK_FLASK, PK_SPIT };
enum { SH_CIRCLE, SH_TELE, SH_BREACH, SH_BITE, SH_RECOIL };
enum { CRATE_OVERCLOCK = 0, CRATE_MEDKIT, CRATE_MEGA, CRATE_STAR };
#define POOL_Y 362.0f
#define DMG_CHOMP 18
#define DMG_CIV   5
#define HAM_FRONT 3
#define BITE_SNAP 0.45f

static const char *const LOC_NAME[SEC_COUNT] = {
    "WILLOW LAKE", "MEADOW LAKE", "LIE & FIELDS", "MALOOF BOWL",
    "PAVILION STAGE", "QUEENS ZOO", "ROCKET PARK", "UNISPHERE FOUNTAIN"
};
static const int AREA_THEME[SEC_COUNT] = {WILLOW, MEADOW, FIELDS, SKATE, THEATRE, ZOO, SCIENCE, FOUNTAIN};

typedef struct {
    int active, type, role, state, hp, hp_max, slot, fired_once, area;
    int shield_hp, shield_max;
    int aim_target_pl;       /* player index targeted for Buddy Save / Duck */
    int rescue_pair;         /* index of paired civilian (for ROLE_CAPTOR) */
    int midboss_id;          /* 1=Sir Prop-A-Lot, 2=Barnaby Grizzly, 3=Commander Apollo */
    float charge_t, charge_dmg, charge_need; /* mid-boss charge interrupt */
    float x, gy, s;          /* screen position + scale (derived each frame) */
    float wx, wy, wz;        /* world position: lateral, elevation, z along route */
    float vx, vz;            /* movement for rushers/flankers/aerials */
    float hand_x, hand_y;    /* projected throwing hand (Justice Shot / Disarm!) */
    float expose, t, dur;    /* 0 = ducked behind cover, 1 = fully up */
    float aim_tx, aim_ty, aim_dur;
    float hurt, ko_t, seed, stun_t;
    u32 shirt, skin, hair;
} Enemy;

typedef struct {
    int active;
    float x, t, dur;
} ParkGeyser;

typedef struct {
    int active, kind, hp;    /* 0=gold target, 1=medkit, 2=mega */
    float x, y, vx, vy, phase;
} BonusTarget;

static struct {
    float t;
    int phase;               /* shark act: 1 (>65%), 2 (65..30%), 3 (<=30%) */
    int mode, sector;
    unsigned collected;
    float cam_z, vel, leg_t;
    float cam_yaw, cam_pitch, cam_roll, cam_yoff, cam_focal, cam_branch_x;
    float target_yaw, target_pitch, target_branch_x;
    float orbit_a, sky_mood;
    int route_bits;          /* bit0=Fork1(0=W/1=E), bit1=Fork2(0=Theatre/1=Skate), bit2=Fork3(0=Zoo/1=Science) */
    int fork_id;             /* 0, 1, 2 */
    int fork_votes[2];
    int fork_voter_mask[2];
    float fork_t;
    int next_sector;         /* destination sector during R_MOVE */
    int bonus_unlocked;      /* triggered via Secret Carousel Padlock / NYSCI switch */
    float bonus_t;
    BonusTarget bonus[MAX_BONUS];
    int pre_boss_floor;      /* caps stops 0..6 chip damage at 15% of boss_hp_max */
    int midboss_active;

    /* Pending spawns for the current sector */
    struct SpawnCmd { int type, role, slot; float delay, at; } queue[16];
    int queue_n;
    Enemy en[MAX_ENEMIES];
    WorldProp props[MAX_PROPS];
    int prop_n;

    /* Shark finale */
    int shark_up, sstate, last_bite, combo, bdir;
    float sst, dur, atk_timer, circ_a;
    float fin_x, fin_y, fin_dir;
    float bx, by;
    float x0, x1;
    float bite_x, bite_y, bite_sc, bite_lineup;
    int bite_dmg, bite_need, bite_done, last_bite_pl;
    int sync_eye_pl, sync_mouth_pl;
    float sync_eye_t, sync_mouth_t;
    float ham_timer, hurt, dead_t, open, slowmo_t;
    struct { int active, hp, spitter, shot; float x0, x1, t, dur; } ham[6];
    ParkGeyser geysers[MAX_GEYSERS];
    float geyser_cd, valve_stun_t;
} R;

static const int   E_HP[4]   = {1, 2, 3, 0};
static const float AIM_T[4]  = {1.15f, 1.35f, 1.70f, 0};
static const float E_DZ[4]   = {0.48f, 0.41f, 0.42f, 0};
static const int   E_DMG[4]  = {3, 4, 4, 0};
static const int   KO_DMG[4] = {3, 5, 9, 0};

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }
static int in_fight(Game *g) { return g->state == ST_FIGHT && !g->boss_dead; }
static int near2(float ax, float ay, float bx, float by, float rr) {
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr;
}

static void deal_park_chip(Game *g, int player, int dmg, float x, float y) {
    if (dmg <= 0 || g->boss_dead) return;
    int avail = g->boss_hp - R.pre_boss_floor;
    if (avail <= 0) return;
    if (dmg > avail) dmg = avail;
    game_damage_boss(g, player, dmg, x, y);
}

static ParkCamera current_cam(void) {
    ParkCamera c;
    if (R.mode == R_BOSS && R.phase >= 2) {
        c = park_camera_orbit(R.orbit_a, 78.0f, 17.5f, 0.04f, 470.0f);
    } else {
        c = park_camera_ex(R.cam_z, R.vel, R.cam_yaw, R.cam_pitch, R.cam_roll,
                           R.cam_yoff, R.cam_focal, R.cam_branch_x);
    }
    c.sky_mood = R.sky_mood;
    return c;
}

/* ------------------------------------------------------------------- props */
static WorldProp *add_prop(int kind, int area, float wx, float wy, float wz, int hp, int tag) {
    if (R.prop_n >= MAX_PROPS) return NULL;
    WorldProp *p = &R.props[R.prop_n++];
    memset(p, 0, sizeof *p);
    p->active = 1; p->kind = kind; p->area = area;
    p->wx = wx; p->wy = wy; p->wz = wz;
    p->w = 6.5f; p->h = 5.0f;
    p->hp = p->hp_max = hp;
    p->tag = tag;
    return p;
}

static void spawn_sector_props(int sector) {
    R.prop_n = 0;
    float base_z = SECTOR_Z[sector];
    if (sector < FOUNTAIN) {
        /* 4 foreground cover barriers (wooden/zoo crates degrade; meadow east has explosive propane carts!) */
        for (int i = 0; i < 4; i++) {
            float z = base_z + SLOT_D[i], wx = park_path(z) + SLOT_WX[i];
            int is_cart = (sector == MEADOW && (R.route_bits & 1) && (i == 0 || i == 2));
            int hp = is_cart ? 2 : (sector == WILLOW || sector == ZOO || sector == MEADOW ? 5 : 8);
            add_prop(is_cart ? PROP_CART : PROP_COVER, sector, wx, 0, z, hp, i);
        }
    } else {
        /* Unisphere Pool foreground barriers + Pool Pressure Valve! */
        for (int i = 0; i < 4; i++) {
            float z = base_z + SLOT_D[i], wx = park_path(z) + SLOT_WX[i];
            add_prop(PROP_COVER, FOUNTAIN, wx, 0, z, 6, i);
        }
        add_prop(PROP_POOL_VALVE, FOUNTAIN, park_path(364) + 22.0f, 0, 344.0f, 3, 0);
    }

    /* Landmark environmental hazards, secret locks & Golden Unisphere Emblems */
    if (sector == WILLOW) {
        add_prop(PROP_EMBLEM, WILLOW, park_path(14) + 25.5f, 11.0f, 14.0f, 1, 0);
    } else if (sector == MEADOW) {
        if (!(R.route_bits & 1)) {
            /* West: Boathouse Dragon Boat rolling weakpoint! */
            add_prop(PROP_DRAGON_BOAT, MEADOW, park_path(68) - 24.0f, 0, 66.0f, 6, 0);
        }
        add_prop(PROP_EMBLEM, MEADOW, park_path(66) - 20.0f, 10.0f, 66.0f, 1, 1);
    } else if (sector == FIELDS) {
        /* LIE Overpass dangling I-495 sign + NYC Fire Hydrant */
        add_prop(PROP_SIGN_DROP, FIELDS, park_path(112), 23.0f, 114.0f, 2, 0);
        add_prop(PROP_HYDRANT, FIELDS, park_path(108) - 21.0f, 0, 108.0f, 2, 0);
        add_prop(PROP_EMBLEM, FIELDS, park_path(112) + 24.0f, 12.0f, 112.0f, 1, 2);
    } else if (sector == SKATE) {
        add_prop(PROP_HYDRANT, SKATE, park_path(160) + 22.0f, 0, 160.0f, 2, 0);
        add_prop(PROP_EMBLEM, SKATE, park_path(158) - 24.0f, 11.0f, 158.0f, 1, 3);
    } else if (sector == THEATRE) {
        /* Shootable Theatre Rigging Chandelier above Sir Prop-A-Lot! */
        add_prop(PROP_CHANDELIER, THEATRE, park_path(215), 22.0f, 215.0f, 2, 0);
        add_prop(PROP_EMBLEM, THEATRE, park_path(212) - 23.0f, 13.0f, 212.0f, 1, 4);
    } else if (sector == ZOO) {
        /* Secret Carousel Padlock -> unlocks Bonus Gallery! */
        add_prop(PROP_SECRET_LOCK, ZOO, park_path(266) - 23.0f, 7.0f, 266.0f, 2, 0);
        add_prop(PROP_EMBLEM, ZOO, park_path(260) + 24.0f, 11.0f, 260.0f, 1, 5);
    } else if (sector == SCIENCE) {
        /* NYSCI Tesla Coil + Saturn V F-1 Engine Ignition Valve + Secret Lab Switch */
        add_prop(PROP_COIL, SCIENCE, park_path(314) + 21.0f, 0, 314.0f, 2, 0);
        add_prop(PROP_F1_VALVE, SCIENCE, park_path(318) - 21.0f, 0, 318.0f, 2, 0);
        add_prop(PROP_SECRET_LOCK, SCIENCE, park_path(312) - 23.0f, 8.5f, 312.0f, 2, 1);
        add_prop(PROP_EMBLEM, SCIENCE, park_path(316) + 24.0f, 13.0f, 316.0f, 1, 6);
    } else if (sector == FOUNTAIN) {
        add_prop(PROP_EMBLEM, FOUNTAIN, park_path(364) - 26.0f, 14.0f, 362.0f, 1, 7);
    }
}

/* ------------------------------------------------------------------ spawns */
static float enemy_head_y(const Enemy *e) {
    return e->gy - lerpf(38.0f, 74.0f, e->expose) * e->s;
}
static void enemy_center(const Enemy *e, float *x, float *y) {
    *x = e->x; *y = enemy_head_y(e) + 18.0f * e->s;
}

static void queue_spawn_ex(int type, int role, int slot, float delay) {
    if (R.queue_n >= 16) return;
    R.queue[R.queue_n++] = (struct SpawnCmd){type, role, slot, delay, 0};
}

static void slot_screen(const Enemy *e, float *x, float *y, float *sc) {
    float k = park_project3d(current_cam(), park_path(e->wz) + e->wx, e->wy, e->wz, x, y);
    if (k < 0) k = -k;
    float build = e->type == T_HEAVY ? 1.24f : 1.0f;
    if (e->role == ROLE_MIDBOSS) build = 1.62f;
    else if (e->area == ZOO && e->type == T_HEAVY) build = 1.40f;
    else if (e->area == ZOO && e->type == T_FAST) build = 0.84f;
    else if (e->area == SCIENCE && e->type == T_HEAVY) build = 1.32f;
    else if (e->area == WILLOW && e->type == T_HEAVY) build = 1.30f;
    *sc = k * .113f * build;
}

static int spawn_enemy_ex(Game *g, int type, int role, int slot) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (e->active) continue;
        static const u32 SHIRTS[7] = {0xC04040FF, 0x4060C0FF, 0x50A050FF, 0xD08020FF,
                                      0x8A4FA0FF, 0xE8E0C8FF, 0x30A0A0FF};
        static const u32 SKINS[4] = {0xF0C8A0FF, 0xD8A878FF, 0xB07848FF, 0x8A5A38FF};
        *e = (Enemy){0};
        e->active = 1; e->type = type; e->role = role; e->slot = slot;
        e->area = AREA_THEME[R.sector];
        e->seed = frand(0, 100);
        e->shirt = SHIRTS[(int)e->seed % 7];
        e->skin = SKINS[(int)(e->seed * 1.7f) % 4];
        e->hair = frand(0, 1) < 0.5f ? 0x302418FF : 0xD8D8D8FF;
        e->wx = SLOT_WX[slot % 4];
        e->wz = SECTOR_Z[R.sector] + SLOT_D[slot % 4];
        e->wy = 0;
        e->aim_target_pl = -1;
        e->rescue_pair = -1;
        e->hp = e->hp_max = E_HP[type];
        e->state = E_DUCK; e->t = 0;
        e->dur = frand(0.55f, 1.15f);
        float early = R.sector == 0 ? 1.22f : R.sector == 1 ? 1.10f : 1.0f;
        e->aim_dur = AIM_T[type] * early / (1.0f + 0.04f * (nplayers(g) - 1));

        if (role == ROLE_RUSHER) {
            e->wz = SECTOR_Z[R.sector] + 30.0f;
            e->vz = -5.8f;
            e->state = E_RISE; e->dur = 0.25f; e->expose = 1.0f;
        } else if (role == ROLE_FLANKER) {
            e->vx = (slot < 2 ? 7.5f : -7.5f);
            e->state = E_RISE; e->dur = 0.25f; e->expose = 1.0f;
        } else if (role == ROLE_SHIELD) {
            e->shield_hp = e->shield_max = 5 + nplayers(g);
            e->hp = e->hp_max = 3;
        } else if (role == ROLE_AERIAL) {
            e->wy = 9.0f;
            e->vx = (slot % 2 ? -8.5f : 8.5f);
            e->hp = e->hp_max = 1;
            e->state = E_RISE; e->dur = 0.2f; e->expose = 1.0f;
        } else if (role == ROLE_SNIPER) {
            e->wy = (R.sector == FIELDS) ? 23.0f : 14.0f;
            e->wz = SECTOR_Z[R.sector] + 22.0f;
            e->aim_dur = 1.95f;
            e->state = E_RISE; e->dur = 0.35f; e->expose = 1.0f;
        } else if (role == ROLE_CAPTOR) {
            e->hp = e->hp_max = 2;
            e->aim_dur = 3.2f; /* hostage rescue window! */
            e->state = E_RISE; e->dur = 0.3f;
        } else if (role == ROLE_MIDBOSS) {
            int np = nplayers(g);
            e->wx = 0.0f;
            e->wz = SECTOR_Z[R.sector] + 15.0f;
            e->state = E_RISE; e->dur = 0.45f; e->expose = 1.0f;
            if (R.sector == THEATRE) {
                e->midboss_id = 1; /* Sir Prop-A-Lot */
                e->hp = e->hp_max = 24 + 10 * (np - 1);
                e->shield_hp = e->shield_max = 8 + 3 * (np - 1);
                game_banner(g, "MID-BOSS: SIR PROP-A-LOT!", 2.0f);
            } else if (R.sector == ZOO) {
                e->midboss_id = 2; /* Barnaby the Grizzly */
                e->hp = e->hp_max = 28 + 12 * (np - 1);
                e->charge_need = 22.0f + 10.0f * (np - 1);
                game_banner(g, "MID-BOSS: BARNABY THE GRIZZLY!", 2.0f);
            } else {
                e->midboss_id = 3; /* Commander Apollo */
                e->hp = e->hp_max = 26 + 11 * (np - 1);
                e->wy = 6.5f;
                game_banner(g, "MID-BOSS: COMMANDER APOLLO!", 2.0f);
            }
            R.midboss_active = 1;
            sound_play(SFX_ROAR);
            game_shake(g, 8);
        }
        if (type == T_CIV) { e->state = E_RISE; e->dur = 0.45f; e->expose = 1.0f; }
        slot_screen(e, &e->x, &e->gy, &e->s);
        return i;
    }
    return -1;
}

static void setup_sector(Game *g, int sector) {
    R.queue_n = 0;
    R.midboss_active = 0;
    spawn_sector_props(sector);
    int np = nplayers(g);
    if (sector == WILLOW) {
        queue_spawn_ex(T_FAST, ROLE_POPPER, 1, 0);
        queue_spawn_ex(T_FAST, ROLE_FLANKER, 2, 1.1f);
        queue_spawn_ex(T_MOB,  ROLE_POPPER, 3, 2.3f);
    } else if (sector == MEADOW) {
        if (!(R.route_bits & 1)) {
            /* West: Boathouse Docks + Dragon Boat Chase */
            queue_spawn_ex(T_FAST, ROLE_POPPER, 0, 0);
            queue_spawn_ex(T_MOB,  ROLE_SNIPER, 1, 0.8f);
            queue_spawn_ex(T_MOB,  ROLE_FLANKER, 2, 1.7f);
            queue_spawn_ex(T_HEAVY, ROLE_POPPER, 3, 2.6f);
        } else {
            /* East: Kiosk Alley with explosive propane carts + Hostage Rescue! */
            queue_spawn_ex(T_FAST, ROLE_POPPER, 0, 0);
            queue_spawn_ex(T_CIV,  ROLE_POPPER, 1, 0.6f);
            queue_spawn_ex(T_MOB,  ROLE_CAPTOR, 2, 0.7f);
            queue_spawn_ex(T_MOB,  ROLE_POPPER, 3, 1.9f);
        }
    } else if (sector == FIELDS) {
        /* LIE Overpass Catwalk Snipers + Rushers below! */
        queue_spawn_ex(T_FAST, ROLE_SNIPER, 1, 0);
        queue_spawn_ex(T_FAST, ROLE_RUSHER, 2, 0.9f);
        queue_spawn_ex(T_MOB,  ROLE_FLANKER, 0, 1.6f);
        queue_spawn_ex(T_HEAVY, ROLE_SHIELD, 3, 2.5f);
    } else if (sector == SKATE) {
        /* Maloof Bowl Ramp Rush: airborne trick-skaters + rushers! */
        queue_spawn_ex(T_FAST, ROLE_AERIAL, 1, 0);
        queue_spawn_ex(T_MOB,  ROLE_RUSHER, 2, 0.7f);
        queue_spawn_ex(T_FAST, ROLE_AERIAL, 3, 1.5f);
        queue_spawn_ex(T_HEAVY, ROLE_SHIELD, 0, 2.4f);
    } else if (sector == THEATRE) {
        /* NY State Pavilion: Hostage Rescue + Sir Prop-A-Lot Mid-Boss! */
        queue_spawn_ex(T_CIV,  ROLE_POPPER, 3, 0.2f);
        queue_spawn_ex(T_MOB,  ROLE_CAPTOR, 1, 0.3f);
        queue_spawn_ex(T_FAST, ROLE_SNIPER, 0, 1.0f);
        queue_spawn_ex(T_HEAVY, ROLE_MIDBOSS, 2, 2.0f);
    } else if (sector == ZOO) {
        /* Queens Zoo: Aviary leaping monkeys + Barnaby the Grizzly Mid-Boss! */
        queue_spawn_ex(T_FAST, ROLE_AERIAL, 3, 0);
        queue_spawn_ex(T_FAST, ROLE_RUSHER, 0, 0.8f);
        queue_spawn_ex(T_HEAVY, ROLE_MIDBOSS, 1, 1.8f);
    } else if (sector == SCIENCE) {
        /* Rocket Park: Mad Scientists + Commander Apollo Jetpack Mid-Boss! */
        queue_spawn_ex(T_FAST, ROLE_FLANKER, 0, 0);
        queue_spawn_ex(T_MOB,  ROLE_POPPER, 3, 0.8f);
        queue_spawn_ex(T_HEAVY, ROLE_MIDBOSS, 2, 1.8f);
    }
    if (np >= 3 && sector >= FIELDS && sector < FOUNTAIN)
        queue_spawn_ex(T_FAST, ROLE_FLANKER, sector % 4, 4.2f);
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

static float shoulder_width(const Enemy *e) {
    return e->role == ROLE_MIDBOSS ? 23 : e->type == T_HEAVY ? 20 : e->type == T_FAST ? 13 : 16;
}

static void enemy_fire(Game *g, Enemy *e) {
    float px, py;
    int who = game_nearest_player(g, e->x, e->gy, &px, &py);
    if (who >= 0) { e->aim_tx = px; e->aim_ty = py; e->aim_target_pl = who; }
    float hx = e->hand_x > 1.0f ? e->hand_x : e->x + (shoulder_width(e) - 3) * e->s;
    float hy = e->hand_y > 1.0f ? e->hand_y : enemy_head_y(e) + 8 * e->s;
    int kind = area_kind(e->area);
    int ai = (e->area >= 0 && e->area < 7) ? e->area : 0;
    u32 col = AREA_PROJ_COL[ai];
    u32 splat = e->area == SCIENCE ? 0x50FF90B8 : (e->area == THEATRE ? 0xF8F0DCB8 : 0xC0B090C0);

    if (e->role == ROLE_CAPTOR) {
        /* Hostage escaped unhurt, bonus missed (no team HP penalty) */
        if (e->rescue_pair >= 0 && e->rescue_pair < MAX_ENEMIES && R.en[e->rescue_pair].active)
            R.en[e->rescue_pair].state = E_FLEE;
        e->rescue_pair = -1;
        e->role = ROLE_POPPER;
    }

    if (e->role == ROLE_MIDBOSS || e->type == T_HEAVY) {
        int spread3 = (e->role == ROLE_MIDBOSS || e->area >= THEATRE);
        for (int k = -1; k <= 1; k++) {
            if (!spread3 && k == 0) continue;
            Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx + k * 64, e->aim_ty + (k ? 16 : 0),
                                      E_DZ[e->type] * frand(0.92f, 1.06f), 70, 28, 1,
                                      e->role == ROLE_MIDBOSS ? 5 : E_DMG[e->type], col);
            if (p) { p->kind = kind; p->splat = splat; p->target_pl = (k == 0) ? e->aim_target_pl : -1; }
        }
        game_popup(g, e->x, enemy_head_y(e) - 28, 0xFFE040FF, AREA_THROW[ai]);
        game_shake(g, 5);
    } else if (e->role == ROLE_SNIPER) {
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, 0.62f, 14, 24, 1, 6, 0xFF5040FF);
        if (p) { p->kind = kind; p->splat = splat; p->target_pl = e->aim_target_pl; }
    } else if (e->type == T_FAST) {
        float arc = e->area == FIELDS ? 25 : 60;
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  arc, 28, 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = splat; p->target_pl = e->aim_target_pl; }
    } else {
        Proj *p = game_spawn_proj(g, hx, hy, e->aim_tx, e->aim_ty, E_DZ[e->type],
                                  130, 28, (e->area == THEATRE || e->area == SKATE) ? 2 : 1, E_DMG[e->type], col);
        if (p) { p->kind = kind; p->splat = splat; p->target_pl = e->aim_target_pl; }
        game_popup(g, e->x, enemy_head_y(e) - 26, 0xFFC040FF, AREA_THROW[ai]);
    }
    e->fired_once = 1;
}

/* ------------------------------------------------------------------- shark */
static SharkPose park_shark_pose(void) {
    float u = R.dur > 0 ? clampf(R.sst / R.dur, 0, 1) : 0;
    float pitch = .35f, yaw = .22f, distance = 490, gape = R.open;
    if (R.sstate == SH_BREACH) {
        pitch = -.84f * cosf(u * 3.14159f);
        yaw = .28f * sinf(u * 3.14159f);
        distance = 490 - 54 * sinf(u * 3.14159f);
        gape = .45f + .43f * sinf(u * 3.14159f);
    } else if (R.sstate == SH_BITE) {
        yaw = lerpf(.18f, 1.28f, ease(u));
        pitch = lerpf(-1.12f, -.12f, ease(u));
        distance = lerpf(660, 425, ease(u)) - 105 * ease((R.sst - R.bite_lineup) / BITE_SNAP);
        gape *= 1.15f;
    }
    SharkPose pose = {R.bx, R.by, distance, R.bdir, cosf(pitch), sinf(pitch),
                      cosf(yaw), sinf(yaw), gape, R.t * 14, 26};
    if (R.sstate == SH_BITE) {
        float mx, my;
        shark_target(&pose, SHARK_MOUTH, &mx, &my);
        pose.x += R.bite_x - mx;
        pose.y += R.bite_y + 155 * (1 - ease(R.sst / .3f)) - my + 90 * ease(R.dead_t);
    }
    return pose;
}

static void shark_weak(float *ex, float *ey, float *mx, float *my, float *gx, float *gy, int *exposed) {
    *exposed = R.sstate == SH_BREACH ||
               (R.sstate == SH_BITE && R.sst > .3f && R.sst < R.bite_lineup);
    if (!*exposed) return;
    SharkPose pose = park_shark_pose();
    shark_target(&pose, SHARK_EYE, ex, ey);
    shark_target(&pose, SHARK_MOUTH, mx, my);
    shark_target(&pose, SHARK_GILLS, gx, gy);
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

/* ------------------------------------------------------------------- init */
static void rail_init(Game *g) {
    memset(&R, 0, sizeof R);
    art_load_boss(ART_BOSS_MEGAJAW);
    R.mode = R_STOP; R.sector = WILLOW; R.cam_z = SECTOR_Z[WILLOW];
    R.cam_yoff = -5.5f; /* Willow Lake low crane-in reveal! */
    R.cam_focal = 480.0f;
    R.pre_boss_floor = (int)(g->boss_hp_max * 0.85f);
    R.phase = 1; R.fin_x = CX - 200; R.fin_y = POOL_Y; R.fin_dir = 1; R.bdir = 1;
    R.sync_eye_pl = R.sync_mouth_pl = -1;
    setup_sector(g, WILLOW);
    game_banner(g, "CORONA PARK CAMPAIGN!", 2.8f);
}

/* ---------------------------------------------------------------- enemies */
static void set_estate(Enemy *e, int st, float dur) { e->state = st; e->t = 0; e->dur = dur; }

static void complete_hostage_rescue(Game *g, Enemy *captor, int player) {
    if (captor->rescue_pair < 0 || captor->rescue_pair >= MAX_ENEMIES) return;
    Enemy *civ = &R.en[captor->rescue_pair];
    captor->rescue_pair = -1;
    if (!civ->active || civ->state == E_FLEE) return;
    civ->state = E_FLEE; civ->t = 0; civ->ko_t = 0;
    int cap = game_team_hp_max(g);
    int heal = cap - g->team_hp;
    if (heal > 12) heal = 12;
    if (heal < 0) heal = 0;
    g->team_hp += heal;
    if (heal > 0) { g->heal_amount = heal; g->heal_flash = 1.6f; }
    if (player >= 0 && player < MAX_PLAYERS) g->pl[player].rescues++;
    sound_play_at(SFX_RESCUE, civ->x);
    char msg[32];
    snprintf(msg, sizeof msg, "RESCUED! +%d HP", heal);
    game_add_score(g, player, 1000, civ->x, enemy_head_y(civ) - 34, msg);
    game_add_overdrive(g, 16.0f);
    game_particles_k(g, civ->x, enemy_head_y(civ), 16, 0x60FF98FF, 240, 5, 100, PK_STAR);
}

static void ko_enemy(Game *g, Enemy *e, int player, int kind_tag) {
    /* kind_tag: 0=normal, 1=headshot, 2=justice disarm, 3=air ko */
    if (e->role == ROLE_CAPTOR) complete_hostage_rescue(g, e, player);
    if (e->role == ROLE_MIDBOSS) R.midboss_active = 0;
    if (e->state == E_AIM && e->aim_target_pl >= 0 && e->aim_target_pl != player && player >= 0)
        game_buddy_save(g, player, e->aim_target_pl, e->x, enemy_head_y(e));
    e->state = E_KO; e->t = 0; e->ko_t = 0;
    float hx = e->x, hy = enemy_head_y(e) - 6;
    int dmg = KO_DMG[e->type] + (kind_tag > 0 ? 4 : 0) + (e->role == ROLE_MIDBOSS ? 18 : 0);
    deal_park_chip(g, player, dmg, hx, hy);
    if (kind_tag == 1) {
        sound_play_at(SFX_HEADSHOT, hx);
        if (player >= 0 && player < MAX_PLAYERS) g->pl[player].headshots++;
        game_add_score(g, player, 350, hx, hy - 26, "HEADSHOT!");
        game_hitstop(g, 0.05f);
    } else if (kind_tag == 2) {
        sound_play_at(SFX_DISARM, hx);
        if (player >= 0 && player < MAX_PLAYERS) {
            g->pl[player].disarms++;
            Weapon w = g->pl[player].guns.selected;
            if (arsenal[w].capacity > 0 && g->pl[player].guns.rounds[w] < arsenal[w].capacity) {
                g->pl[player].guns.rounds[w] += 2;
                if (g->pl[player].guns.rounds[w] > arsenal[w].capacity)
                    g->pl[player].guns.rounds[w] = arsenal[w].capacity;
            }
        }
        game_add_score(g, player, 500, hx, hy - 26, "JUSTICE SHOT!");
        game_add_overdrive(g, 12.0f);
        game_hitstop(g, 0.06f);
    } else if (kind_tag == 3) {
        sound_play_at(SFX_HEADSHOT, hx);
        game_add_score(g, player, 450, hx, hy - 26, "AIR KO!");
        game_add_overdrive(g, 8.0f);
        game_hitstop(g, 0.05f);
    } else {
        sound_play_at(SFX_POP, hx);
        int quick = (e->state == E_AIM && e->dur > 0 && e->t / e->dur >= 0.5f);
        game_add_score(g, player, quick ? 250 : 120, hx, hy - 26, quick ? "QUICK DRAW!" : "DOWN!");
    }
    game_particles(g, hx, hy, 12, e->shirt, 220, 5, 300);
    game_spark(g, hx, hy, 32);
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
        e->expose = 0.2f;
        return;
    }
    e->t += dt;
    float ed = e->wz - R.cam_z;
    int fighting = in_fight(g) && (R.mode == R_STOP || R.mode == R_BOSS || ed < 28);
    if (g->boss_dead && e->state != E_KO) { e->state = E_FLEE; e->t = 0; }

    /* Pair newly spawned captor with active civilian */
    if (e->role == ROLE_CAPTOR && e->rescue_pair < 0) {
        for (int j = 0; j < MAX_ENEMIES; j++) {
            if (R.en[j].active && R.en[j].type == T_CIV && R.en[j].state != E_FLEE) {
                e->rescue_pair = j;
                break;
            }
        }
    }

    if (e->state == E_STUN) {
        e->stun_t -= dt;
        e->expose = 1.0f;
        if (e->stun_t <= 0) set_estate(e, E_RISE, 0.25f);
        return;
    }

    /* Archetype-specific movement while alive */
    if (e->state != E_KO && e->state != E_FLEE && e->type != T_CIV && fighting) {
        if (e->role == ROLE_RUSHER) {
            e->wz += e->vz * dt;
            if (e->wz - R.cam_z < 8.0f) {
                game_damage_team(g, 6, e->x, e->gy - 40);
                game_popup(g, e->x, enemy_head_y(e) - 20, 0xFF5050FF, "TACKLED!");
                e->wz = SECTOR_Z[R.sector] + 24.0f;
            }
        } else if (e->role == ROLE_FLANKER) {
            e->wx += e->vx * dt;
            if (e->wx < -19.0f) { e->wx = -19.0f; e->vx = fabsf(e->vx); }
            if (e->wx >  19.0f) { e->wx =  19.0f; e->vx = -fabsf(e->vx); }
        } else if (e->role == ROLE_AERIAL) {
            e->wx += e->vx * dt;
            if (e->wx < -20.0f) { e->wx = -20.0f; e->vx = fabsf(e->vx); }
            if (e->wx >  20.0f) { e->wx =  20.0f; e->vx = -fabsf(e->vx); }
            e->wy = 4.0f + fabsf(sinf(R.t * 3.6f + e->seed)) * 10.5f;
        } else if (e->role == ROLE_MIDBOSS) {
            e->wx = sinf(R.t * (e->midboss_id == 3 ? 1.8f : 1.1f)) * 13.0f;
            if (e->midboss_id == 3) e->wy = 5.5f + sinf(R.t * 2.9f) * 4.5f;
            if (e->midboss_id == 2) {
                /* Barnaby the Grizzly Bear Charge telegraph & slam! */
                e->charge_t += dt;
                if (e->charge_t >= 5.5f && e->charge_t < 7.8f) {
                    if (e->charge_t - dt < 5.5f) {
                        e->charge_dmg = 0;
                        game_warn(g);
                        game_banner(g, "STOP BEAR CHARGE!", 1.6f);
                    }
                    e->wz = lerpf(SECTOR_Z[R.sector] + 15.0f, SECTOR_Z[R.sector] + 8.5f, (e->charge_t - 5.5f) / 2.3f);
                } else if (e->charge_t >= 7.8f) {
                    sound_play(SFX_SLAM);
                    game_damage_team(g, 12, e->x, e->gy - 40);
                    game_shake(g, 12);
                    e->wz = SECTOR_Z[R.sector] + 15.0f;
                    e->charge_t = 0;
                }
            }
        }
    }

    switch (e->state) {
    case E_WAIT: case E_KO: case E_FLEE:
        e->ko_t += dt;
        if (e->state == E_FLEE) {
            e->expose = fmaxf(0.85f - e->ko_t * 1.2f, 0);
            e->x += (e->x < CX ? -90 : 90) * dt * e->s;
            if (e->ko_t > 1.4f) e->active = 0;
        } else if (e->state == E_KO && e->ko_t > 1.0f) e->active = 0;
        break;
    case E_DUCK:
        e->expose = clampf(e->expose - dt * 3.2f, 0, 1);
        if (e->t >= e->dur) {
            set_estate(e, E_RISE, e->type == T_HEAVY ? 0.40f : 0.32f);
            if (e->type == T_CIV) e->expose = 1;
        }
        break;
    case E_RISE:
        e->expose = clampf(e->expose + dt / fmaxf(e->dur, 0.05f), 0, 1);
        if (e->t >= e->dur) {
            if (e->type == T_CIV) { e->state = E_AIM; e->t = 0; e->dur = frand(3.0f, 5.0f); }
            else {
                int max_aim = R.sector == WILLOW ? 1 : 2;
                if (!fighting || (e->role != ROLE_MIDBOSS && aiming_hostiles() >= max_aim)) {
                    e->t = e->dur;
                    break;
                }
                set_estate(e, E_AIM, e->aim_dur * frand(0.92f, 1.15f) * (e->fired_once ? 0.90f : 1.0f));
                game_warn(g);
                float px, py;
                int who = game_nearest_player(g, e->x, e->gy, &px, &py);
                e->aim_target_pl = who;
                if (who >= 0) { e->aim_tx = px; e->aim_ty = py; }
                else { e->aim_tx = frand(140, 500); e->aim_ty = frand(240, 400); }
            }
        }
        break;
    case E_AIM:
        if (e->type == T_CIV) {
            if (e->t >= e->dur) set_estate(e, E_BACK, 0.4f);
            break;
        }
        if (fighting) {
            float px, py;
            int who = game_nearest_player(g, e->x, e->gy, &px, &py);
            if (who >= 0) {
                e->aim_target_pl = who;
                e->aim_tx = lerpf(e->aim_tx, px, clampf(dt * 1.4f, 0, 1));
                e->aim_ty = lerpf(e->aim_ty, py, clampf(dt * 1.4f, 0, 1));
            }
        }
        if (e->t >= e->dur) {
            if (fighting) enemy_fire(g, e);
            if (e->role == ROLE_MIDBOSS || e->role == ROLE_AERIAL || e->role == ROLE_RUSHER)
                set_estate(e, E_RISE, 0.55f);
            else
                set_estate(e, E_BACK, 0.42f);
        }
        break;
    case E_BACK:
        e->expose = clampf(e->expose - dt * 3.0f, 0, 1);
        if (e->t >= e->dur) {
            set_estate(e, E_DUCK, frand(0.75f, 1.35f) * (e->type == T_HEAVY ? 1.2f : 1.0f));
        }
        break;
    }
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

static int sector_left(void) {
    int n = 0;
    for (int i = 0; i < R.queue_n; i++) if (R.queue[i].type != T_CIV) n++;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (e->active && e->type != T_CIV && e->state != E_KO && e->state != E_FLEE) n++;
    }
    return n;
}

/* ----------------------------------------------------------- Fork & Bonus */
static const char *const FORK_LEFT[3]  = {"WEST: BOATHOUSE CHASE", "WEST: PAVILION MID-BOSS", "WEST: QUEENS ZOO"};
static const char *const FORK_RIGHT[3] = {"EAST: KIOSK EXPLOSIONS", "EAST: MALOOF RAMP RUSH", "EAST: ROCKET PARK"};

static void start_fork(Game *g, int fork_id) {
    R.mode = R_FORK;
    R.fork_id = fork_id;
    R.fork_t = 3.2f;
    R.fork_votes[0] = R.fork_votes[1] = 0;
    R.fork_voter_mask[0] = R.fork_voter_mask[1] = 0;
    R.prop_n = 0;
    float z = SECTOR_Z[R.sector] + 18.0f;
    add_prop(PROP_FORK_SIGN, R.sector, park_path(z) - 13.0f, 0, z, 2, 0);
    add_prop(PROP_FORK_SIGN, R.sector, park_path(z) + 13.0f, 0, z, 2, 1);
    sound_play(SFX_JOIN);
    game_banner(g, "SHOOT A SIGN TO CHOOSE ROUTE!", 2.4f);
}

static void finish_fork(Game *g) {
    int pick = R.fork_votes[1] > R.fork_votes[0] ? 1
             : R.fork_votes[0] > R.fork_votes[1] ? 0
             : (rand() & 1);
    if (pick) R.route_bits |= (1 << R.fork_id);
    else      R.route_bits &= ~(1 << R.fork_id);
    /* Co-op unanimous vote bonus! */
    int both_voted_same = (g->num_players > 1 && R.fork_votes[pick] == g->num_players && R.fork_votes[1 - pick] == 0);
    if (both_voted_same) {
        game_add_score(g, -1, 500, CX, 180, "TEAM SYNC! +500");
        game_add_overdrive(g, 15.0f);
    }
    R.target_branch_x = pick ? 5.0f : -5.0f;
    if (R.fork_id == 0) R.next_sector = MEADOW;
    else if (R.fork_id == 1) R.next_sector = pick ? SKATE : THEATRE;
    else R.next_sector = pick ? SCIENCE : ZOO;
    game_banner(g, pick ? FORK_RIGHT[R.fork_id] : FORK_LEFT[R.fork_id], 1.8f);
    sound_play(SFX_START);
    R.mode = R_MOVE;
    R.leg_t = 0;
    R.sector = R.next_sector;
    setup_sector(g, R.sector);
}

static void start_bonus_room(Game *g) {
    R.mode = R_BONUS;
    R.bonus_t = 6.0f;
    R.bonus_unlocked = 0;
    memset(R.bonus, 0, sizeof R.bonus);
    for (int i = 0; i < MAX_BONUS; i++) {
        BonusTarget *b = &R.bonus[i];
        b->active = 1;
        b->kind = (i == 6) ? 1 : (i == 7) ? 2 : 0;
        b->hp = 1;
        b->x = 90 + (i % 4) * 145;
        b->y = 175 + (i / 4) * 105;
        b->vx = (i % 2 ? 1 : -1) * frand(75, 130);
        b->phase = frand(0, 6.28f);
    }
    sound_play(SFX_RESCUE);
    game_banner(g, "SECRET BONUS GALLERY! SHOOT ALL TARGETS!", 2.2f);
}

/* ------------------------------------------------------------------ shark */
static const float BITE_T[4]    = {0, 3.0f, 2.6f, 2.2f};
static const float CIRCLE_T[4]  = {0, 2.8f, 2.4f, 2.0f};
static const float HAM_EVERY[4] = {0, 6.5f, 5.5f, 4.6f};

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
        R.last_bite_pl = -1;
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

static void update_geysers(Game *g, float dt) {
    if (R.phase < 2 || g->boss_dead || R.valve_stun_t > 0) return;
    R.geyser_cd -= dt;
    if (R.geyser_cd <= 0) {
        R.geyser_cd = R.phase >= 3 ? 5.2f : 6.8f;
        int count = R.phase >= 3 ? 2 : 1;
        for (int k = 0; k < count; k++) {
            for (int i = 0; i < MAX_GEYSERS; i++) {
                if (R.geysers[i].active) continue;
                R.geysers[i] = (ParkGeyser){1, frand(110, 530), 0, 2.0f};
                game_warn(g);
                break;
            }
        }
    }
    for (int i = 0; i < MAX_GEYSERS; i++) {
        ParkGeyser *ge = &R.geysers[i];
        if (!ge->active) continue;
        float prev = ge->t;
        ge->t += dt;
        if (prev < 1.25f && ge->t >= 1.25f) {
            sound_play_at(SFX_GEYSER, ge->x);
            splash_at(g, ge->x, POOL_Y, 16);
        }
        if (ge->t >= 1.25f && ge->t < 1.9f) {
            for (int p = 0; p < MAX_PLAYERS; p++) {
                Player *pl = &g->pl[p];
                if (!pl->joined || pl->ducking) continue;
                if (fabsf(pl->x - ge->x) < 28 && pl->y >= 120 && pl->y <= POOL_Y) {
                    pl->fire_cd = fmaxf(pl->fire_cd, 0.25f);
                    pl->charge = 0; pl->guns.plasma = 0;
                }
            }
        }
        if (ge->t >= ge->dur) ge->active = 0;
    }
}

static void update_shark(Game *g, float dt) {
    if (!R.shark_up) return;
    if (R.hurt > 0) R.hurt -= dt;
    if (R.valve_stun_t > 0) R.valve_stun_t -= dt;
    if (R.sync_eye_t > 0) R.sync_eye_t -= dt;
    if (R.sync_mouth_t > 0) R.sync_mouth_t -= dt;
    int fighting = in_fight(g);

    /* Orbit the 310-ft Unisphere Reflecting Pool in Acts 2 & 3! */
    if (R.phase >= 2 && !g->boss_dead) {
        R.orbit_a += dt * (R.phase >= 3 ? 0.24f : 0.16f);
        float target_mood = R.phase >= 3 ? 0.85f : 0.35f;
        R.sky_mood = lerpf(R.sky_mood, target_mood, clampf(dt * 0.8f, 0, 1));
    }

    update_geysers(g, dt);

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
            if (p) { p->kind = PK_SPIT; p->splat = 0x7FB8D8C0; p->target_pl = who; }
            sound_play_at(SFX_POP, hx);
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
        if (R.slowmo_t > 0) { R.slowmo_t -= dt; dt *= 0.25f; }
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
            game_damage_boss(g, R.last_bite_pl, 25, R.bite_x, R.bite_y - 40);
            game_add_score(g, R.last_bite_pl, 600, R.bite_x, R.bite_y - 80, "STOPPED!");
            game_add_overdrive(g, 16.0f);
            sound_play_at(SFX_BLOCK, R.bite_x);
            splash_at(g, R.bite_x, POOL_Y, 26);
            game_shake(g, 8); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.2f);
            R.bx = R.bite_x; R.by = R.bite_y;
            set_shark_state(SH_RECOIL, 0.9f);
            R.atk_timer = 1.6f;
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
static void update_camera_choreo(Game *g, float dt) {
    /* Willow Lake opening crane-in */
    R.cam_yoff = lerpf(R.cam_yoff, 0.0f, clampf(dt * 1.4f, 0, 1));
    /* Landmark whip-pans and vertical pitch reveals */
    float tyaw = 0.0f, tpitch = 0.0f, tfocal = 480.0f, troll = 0.0f;
    if (R.mode == R_MOVE) {
        tfocal = 435.0f;
        if (!g->calm_mode) troll = 0.022f * sinf(R.t * 9.0f);
        if (R.cam_z > 98 && R.cam_z < 130) tpitch = 0.16f;       /* LIE Overpass look-up */
        else if (R.cam_z > 188 && R.cam_z < 218) tpitch = 0.14f; /* NY State Pavilion towers */
        else if (R.cam_z > 286 && R.cam_z < 316) tpitch = 0.14f; /* Rocket Park Atlas/Titan */
    } else if (R.mode == R_STOP) {
        if (R.sector == MEADOW) tyaw = (R.route_bits & 1) ? -0.04f : 0.04f;
        else if (R.sector == ZOO) tyaw = 0.04f;
        else if (R.sector == SKATE) tyaw = -0.04f;
    }
    R.cam_yaw = lerpf(R.cam_yaw, tyaw, clampf(dt * 4.5f, 0, 1));
    R.cam_pitch = lerpf(R.cam_pitch, tpitch, clampf(dt * 3.8f, 0, 1));
    R.cam_roll = lerpf(R.cam_roll, troll, clampf(dt * 6.0f, 0, 1));
    R.cam_focal = lerpf(R.cam_focal, tfocal, clampf(dt * 4.0f, 0, 1));
    R.cam_branch_x = lerpf(R.cam_branch_x, R.target_branch_x, clampf(dt * 2.5f, 0, 1));
}

static void advance_after_sector(Game *g) {
    /* Secret Bonus Room takes priority right after unlocking it! */
    if (R.bonus_unlocked) {
        start_bonus_room(g);
        return;
    }
    if (R.sector == WILLOW) {
        start_fork(g, 0); /* Fork 1: Boathouse vs Kiosks */
    } else if (R.sector == MEADOW) {
        R.mode = R_MOVE; R.leg_t = 0; R.sector = FIELDS;
        setup_sector(g, FIELDS);
    } else if (R.sector == FIELDS) {
        start_fork(g, 1); /* Fork 2: Pavilion vs Maloof */
    } else if (R.sector == SKATE || R.sector == THEATRE) {
        start_fork(g, 2); /* Fork 3: Queens Zoo vs Rocket Park */
    } else {
        /* Converge from Zoo or Rocket Park onto the Unisphere Fountain! */
        R.target_branch_x = 0.0f;
        R.mode = R_MOVE; R.leg_t = 0; R.sector = FOUNTAIN;
        setup_sector(g, FOUNTAIN);
    }
}

static void update_hand(Enemy *e);

static void rail_update(Game *g, float dt) {
    R.t += dt;
    int fighting = in_fight(g);
    update_camera_choreo(g, dt);

    for (int i = 0; i < R.prop_n; i++) {
        if (R.props[i].hit_t > 0) R.props[i].hit_t -= dt;
        if (R.props[i].fx_t > 0) R.props[i].fx_t -= dt;
        /* Dragon Boat slowly glides along Meadow Lake shoreline */
        if (R.props[i].active && R.props[i].kind == PROP_DRAGON_BOAT && !R.props[i].triggered) {
            R.props[i].wz = 66.0f + sinf(R.t * 1.1f) * 8.0f;
        }
    }

    if (R.mode == R_STOP || (R.mode == R_MOVE && SECTOR_Z[R.sector] - R.cam_z <= 16)) {
        for (int i = R.queue_n - 1; i >= 0; i--) {
            if (fighting) R.queue[i].at += dt;
            if (R.queue[i].at >= R.queue[i].delay && (fighting || R.queue[i].delay <= 0)) {
                spawn_enemy_ex(g, R.queue[i].type, R.queue[i].role, R.queue[i].slot);
                R.queue[i] = R.queue[--R.queue_n];
            }
        }
    }
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active) {
            update_enemy(g, &R.en[i], dt);
            if (R.en[i].state == E_AIM) update_hand(&R.en[i]);
        }
    update_shark(g, dt);

    if (g->boss_dead) {
        if (R.mode != R_DONE) R.slowmo_t = 0.45f;
        R.mode = R_DONE;
        R.cam_z = fminf(R.cam_z + 5 * dt, SECTOR_Z[FOUNTAIN] + 16);
        return;
    }

    if (R.shark_up && fighting) {
        int phase = boss_hp_frac(g) > 0.65f ? 1 : (boss_hp_frac(g) > 0.30f ? 2 : 3);
        if (phase != R.phase) {
            R.phase = phase;
            game_banner(g, phase == 2 ? "ACT 2: UNISPHERE ORBIT!" : "ACT 3: FEEDING FRENZY!", 2.2f);
            game_shake(g, 12); game_hitstop(g, 0.1f); game_rumble(g, -1, 0.35f);
            sound_play(SFX_ROAR);
            if (phase == 2) R.geyser_cd = 2.0f;
            if (phase == 3) {
                R.ham_timer = .4f;
                R.geyser_cd = 1.2f;
                R.atk_timer = fminf(R.atk_timer, 1.0f);
            }
        }
    }

    if (!fighting) return;

    if (R.mode == R_FORK) {
        R.fork_t -= dt;
        if (R.fork_t <= 0 || R.fork_votes[0] + R.fork_votes[1] >= nplayers(g))
            finish_fork(g);
        return;
    }

    if (R.mode == R_BONUS) {
        R.bonus_t -= dt;
        int left = 0;
        for (int i = 0; i < MAX_BONUS; i++) {
            BonusTarget *b = &R.bonus[i];
            if (!b->active) continue;
            left++;
            b->x += b->vx * dt;
            if (b->x < 65) { b->x = 65; b->vx = fabsf(b->vx); }
            if (b->x > 575) { b->x = 575; b->vx = -fabsf(b->vx); }
            b->y += sinf(R.t * 4.0f + b->phase) * 35.0f * dt;
        }
        if (R.bonus_t <= 0 || left == 0) {
            if (left == 0) {
                game_add_score(g, -1, 1500, CX, 200, "PERFECT BONUS! +1500");
                sound_play(SFX_RESCUE);
            }
            R.mode = R_STOP;
            advance_after_sector(g);
        }
        return;
    }

    if (R.mode == R_STOP && !sector_alive()) {
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *e = &R.en[i];
            if (e->active && e->type == T_CIV && e->state != E_FLEE)
                set_estate(e, E_FLEE, 0);
        }
        advance_after_sector(g);
    }

    if (R.mode == R_MOVE) {
        float target_z = SECTOR_Z[R.sector];
        float dist = fmaxf(target_z - R.cam_z, 0.0f);
        float speed = DRIVE_SPEED * (dist > 22 ? 1.65f : 1.0f);
        if (R.sector == FOUNTAIN && dist > 16 && dist - speed * dt <= 16) {
            game_banner(g, "FINS AHEAD! WATCH THE WATER", 1.5f);
            game_warn(g);
        }
        float step = speed * dt;
        if (step < dist) {
            R.vel = speed;
            R.cam_z += step;
        } else {
            R.cam_z = target_z;
            R.vel = 0;
        }
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *e = &R.en[i];
            if (e->active && e->state != E_FLEE) {
                slot_screen(e, &e->x, &e->gy, &e->s);
                if (e->state == E_AIM) update_hand(e);
            }
        }
        if (R.cam_z >= target_z - 0.05f) {
            R.cam_z = target_z;
            R.vel = 0;
            if (R.sector == FOUNTAIN) {
                R.mode = R_BOSS; R.shark_up = 1;
                set_shark_state(SH_CIRCLE, 0);
                R.circ_a = 0; R.fin_x = CX - 235; R.fin_y = POOL_Y + 4; R.fin_dir = 1;
                R.bx = R.fin_x; R.by = R.fin_y + 26; R.bdir = 1;
                R.phase = boss_hp_frac(g) > 0.65f ? 1 : (boss_hp_frac(g) > 0.30f ? 2 : 3);
                R.atk_timer = 1.6f; R.ham_timer = 2.8f; R.geyser_cd = 4.0f;
                game_banner(g, "UNISPHERE CLIMAX: MEGAJAW!", 2.4f);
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
    park_draw_ex(current_cam(), R.t, R.props, R.prop_n);
}

typedef struct { float x, y, s, sn, cs, fade, depth; int flash; } PersonPose;

static guVector person_vertex(const PersonPose *p, guVector v) {
    float z = v.z * p->cs - v.x * p->sn;
    float depth = p->depth * (1 - z * p->s / 480);
    float scale = p->s * p->depth / depth;
    float screen_z = 100 - 1000 * (1 - 2 / depth) / (1 - 2 / 600.f);
    return (guVector){p->x + (v.x * p->cs + v.z * p->sn) * scale,
                      p->y + (v.y + .08f * z) * scale, screen_z};
}

static void section(const PersonPose *p, guVector a, guVector b,
                    float ra, float rb, float depth, u32 color) {
    static const float circle[12] = {1, .866f, .5f, 0, -.5f, -.866f, -1, -.866f, -.5f, 0, .5f, .866f};
    float dx = b.x - a.x, dy = b.y - a.y, len = sqrtf(dx * dx + dy * dy);
    float nx = dy / len, ny = -dx / len;
    guVector prev[2] = {0};
#ifdef GEKKO
    GX_Begin(GX_QUADS, GX_VTXFMT0, 48);
#endif
    for (int i = 0; i <= 12; i++) {
        float u = circle[i % 12], v = circle[(i + 9) % 12];
        guVector top = person_vertex(p, (guVector){a.x + nx * ra * u, a.y + ny * ra * u, a.z + depth * ra * v});
        guVector bot = person_vertex(p, (guVector){b.x + nx * rb * u, b.y + ny * rb * u, b.z + depth * rb * v});
        if (i) {
            float light = .55f * v - .45f * u * nx + .35f * (rb - ra) / len;
            u32 c = col_lerp(color, 0x101833FF, clampf(.36f - .5f * light, 0, .58f));
            if (light > .68f || p->flash) c = col_lerp(c, WHITE, p->flash ? .65f : .23f);
            c = col_alpha(c, p->fade);
            guVector q[4] = {prev[0], top, bot, prev[1]};
#ifdef GEKKO
            for (int j = 0; j < 4; j++) {
                GX_Position3f32(q[j].x, q[j].y, q[j].z);
                GX_Color1u32(c);
            }
#else
            u32 colors[4] = {c, c, c, c};
            GRRLIB_NGoneFilled(q, colors, 4);
#endif
        }
        prev[0] = top; prev[1] = bot;
    }
#ifdef GEKKO
    GX_End();
#endif
}

static float aim_progress(const Enemy *e) {
    return e->state == E_AIM && e->type != T_CIV ? ease(e->t / fmaxf(e->dur, .05f)) : 0;
}

static PersonPose person_pose(const Enemy *e, float hy, float fade, float aim) {
    float yaw = (CX - e->x) * .0013f + .12f * sinf(R.t * 3 + e->seed) - .27f * aim;
    float x, y;
    float k = fabsf(park_project3d(current_cam(), park_path(e->wz) + e->wx, e->wy, e->wz, &x, &y));
    float depth = 480.0f / fmaxf(k, 1.0f);
    return (PersonPose) {e->x, hy, e->s, sinf(yaw), cosf(yaw), fade, depth, e->hurt > 0};
}

static guVector throwing_hand(float w, float aim, float lift, float release) {
    return (guVector){w + 4 + 5 * aim - 9 * release, 36 - 49 * lift + 18 * release,
                      13 - 18 * aim + 30 * release};
}

static void update_hand(Enemy *e) {
    float aim = aim_progress(e);
    PersonPose pose = person_pose(e, enemy_head_y(e), 1, aim);
    guVector h = person_vertex(&pose, throwing_hand(shoulder_width(e), aim, e->expose,
                                                    ease((aim - .83f) / .17f)));
    e->hand_x = h.x;
    e->hand_y = h.y;
}

static void draw_person(Enemy *e, float hy, float fade) {
    int civilian = e->type == T_CIV;
    int heavy = e->type == T_HEAVY;
    int fast = e->type == T_FAST;
    int area = e->area;
    int monkey = !civilian && area == ZOO && fast;
    int bear = !civilian && area == ZOO && heavy;
    int knight = !civilian && area == THEATRE && heavy;
    int astro = !civilian && area == SCIENCE && heavy;
    int scientist = !civilian && area == SCIENCE && !heavy;

    float aim = aim_progress(e);
    PersonPose p = person_pose(e, hy, fade, aim);
    float w = shoulder_width(e);

    u32 pants = 0x25416AFF, boot = 0x272337FF, sleeve = 0x25416AFF;
    u32 vest = e->shirt, tape = WHITE, hat = e->hair, face_col = e->skin, glove = boot;
    if (civilian) {
        vest = e->shirt; hat = e->hair; tape = 0xFFE040FF; sleeve = e->shirt;
    } else if (area == WILLOW) {
        vest = heavy ? 0xF5BE24FF : 0x527340FF; sleeve = heavy ? 0xF5BE24FF : 0x8F7E58FF;
        pants = 0x344632FF; tape = heavy ? 0x243440FF : 0xC8A055FF; hat = heavy ? 0xF5BE24FF : 0xCBB078FF;
    } else if (area == MEADOW) {
        vest = 0xF6F1E2FF; sleeve = heavy ? WHITE : 0xE23B2EFF;
        tape = 0xDB281CFF; hat = heavy ? WHITE : 0xDB281CFF;
    } else if (area == FIELDS) {
        vest = heavy ? 0x76E638FF : (e->slot % 2 ? 0x235ECCFF : 0xE13628FF);
        sleeve = vest; pants = 0x1E2638FF; tape = WHITE; hat = e->hair;
        if (heavy) glove = 0xFF7224FF;
    } else if (area == SKATE) {
        static const u32 HOODIES[4] = {0x3894B8FF, 0x8C42B8FF, 0xF07428FF, 0x2E8C6AFF};
        vest = HOODIES[e->slot % 4]; sleeve = vest; pants = 0x353C4EFF;
        tape = 0xFFE040FF; hat = heavy ? 0x1E2430FF : 0xE03A2EFF;
    } else if (area == THEATRE) {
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
        } else {
            vest = 0xCBB47CFF; sleeve = 0xCBB47CFF; pants = 0x7C6842FF;
            tape = 0x583E24FF; hat = 0xEFE6C8FF;
        }
    } else if (area == SCIENCE) {
        if (astro) {
            vest = 0xF2F6FAFF; sleeve = 0xE6EEF5FF; pants = 0xE4ECF4FF;
            tape = 0xD83828FF; hat = WHITE; glove = 0x3262B8FF;
        } else {
            vest = 0xF4F7FAFF; sleeve = 0xF0F4F8FF; pants = 0x36445CFF;
            tape = 0x32C88AFF; hat = 0xF5F7FAFF; glove = 0x3C2A58FF;
        }
    }

#ifdef GEKKO
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
#endif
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

    /* 3D Front Shield for Shield-Bearers & Sir Prop-A-Lot! */
    if (e->shield_hp > 0 && e->state != E_KO) {
        u32 sc = knight ? 0xC8D8E8FF : 0x526C8AFF;
        section(&p, (guVector){-6, 10, 18}, (guVector){-6, belt + 4, 18}, w * 0.95f, w * 0.85f, 0.25f, sc);
        section(&p, (guVector){-6, 18, 21}, (guVector){-6, 30, 21}, 8.0f, 5.0f, 0.2f, 0xFFE048FF);
    }

    if (!civilian && area == THEATRE && !knight) {
        section(&p, (guVector){0, 9, 0}, (guVector){0, 13, 0}, w * .85f, w * .92f, .85f, WHITE);
    } else if (astro) {
        for (int d = -1; d <= 1; d += 2)
            section(&p, (guVector){d * 7, 12, -10}, (guVector){d * 7, belt - 4, -10}, 5.5f, 5.5f, 1, 0xC8D4E0FF);
    } else if (monkey) {
        float wag = sinf(R.t * 7 + e->seed) * 6;
        section(&p, (guVector){0, belt - 4, -8}, (guVector){wag, belt - 16, -15}, 3.2f, 2.4f, 1, 0x7A4B28FF);
    } else if (scientist) {
        section(&p, (guVector){0, 12, w * .52f}, (guVector){0, belt - 6, w * .54f}, 3.5f, 2.0f, .5f, 0x38D488FF);
    }

    for (int d = -1; d <= 1; d += 2) {
        float lift = d == 1 ? e->expose : 0;
        float release = d == 1 ? ease((aim - .83f) / .17f) : 0;
        if (e->state == E_BACK && d == 1) { release = 1 - ease(e->t / .32f); lift = release; }
        if (civilian) lift = .92f + .1f * sinf(R.t * 9 + d);
        if (e->state == E_KO) lift = 1;
        guVector shoulder = {d * w * .84f, 16, 0}, elbow = {d * (w + 9), 31 - 24 * lift, 3};
        guVector hand = throwing_hand(w, aim, lift, release);
        hand.x *= d;
        section(&p, shoulder, elbow, 8, 6, 1, sleeve);
        section(&p, elbow, hand, 6, 5, 1, (knight || astro || bear || monkey) ? sleeve : face_col);
        float gr = (area == FIELDS && heavy) ? 8.5f : 6.0f;
        section(&p, (guVector){hand.x, hand.y - gr, hand.z}, (guVector){hand.x, hand.y + gr, hand.z}, gr, gr, 1, glove);
        if (d == 1) {
            if (!civilian && lift > .5f && (e->state == E_RISE || e->state == E_AIM)) {
                u32 color = AREA_PROJ_COL[area < 7 ? area : 0];
                guVector mid = {hand.x, hand.y - 10, hand.z};
                if (area == SCIENCE) {
                    section(&p, (guVector){mid.x, mid.y - 9, mid.z}, (guVector){mid.x, mid.y - 3, mid.z}, 2.5f, 2.5f, 1, 0xD8F8FFFF);
                    section(&p, (guVector){mid.x, mid.y - 3, mid.z}, (guVector){mid.x, mid.y + 6, mid.z}, 2.5f, 8.0f, 1, 0x48FF88FF);
                } else if (area == ZOO) {
                    section(&p, (guVector){mid.x - 8, mid.y - 5, mid.z}, (guVector){mid.x, mid.y + 3, mid.z}, 2.5f, 4.2f, 1, 0xFFE038FF);
                    section(&p, (guVector){mid.x, mid.y + 3, mid.z}, (guVector){mid.x + 8, mid.y - 5, mid.z}, 4.2f, 2.5f, 1, 0xFFE038FF);
                } else {
                    float radius = area == SKATE ? 13 : 7.5f;
                    float height = area == FIELDS ? 7 : 3.5f;
                    section(&p, (guVector){mid.x, mid.y - height, mid.z}, mid, 2, radius, 1, color);
                    section(&p, mid, (guVector){mid.x, mid.y + height, mid.z}, radius, 2, 1, color);
                }
            }
        }
    }

    if (astro) {
        section(&p, (guVector){0, -14, 0}, (guVector){0, 0, 0}, 6, 15, 1, WHITE);
        section(&p, (guVector){0, 0, 0}, (guVector){0, 12, 0}, 15, 10, 1, WHITE);
        section(&p, (guVector){0, -6, 9}, (guVector){0, 5, 9}, 10, 9.5f, .6f, 0xF8B828FF);
    } else if (knight) {
        section(&p, (guVector){0, -14, 0}, (guVector){0, 12, 0}, 12, 11, 1, 0xC6D4E2FF);
        section(&p, (guVector){0, -2, 10}, (guVector){0, 2, 10}, 9, 9, .5f, 0x1A202CFF);
        section(&p, (guVector){0, -24, -4}, (guVector){0, -13, 2}, 3, 7, 1.5f, 0xE22E28FF);
    } else {
        section(&p, (guVector){0, -7, 0}, (guVector){0, 8, 0}, 12, 11, .94f, face_col);
        section(&p, (guVector){0, 8, 0}, (guVector){0, 13, 0}, 11, 6, .94f, (area == WILLOW && heavy) ? 0x3E2A1CFF : face_col);
        if (bear) {
            for (int d = -1; d <= 1; d += 2)
                section(&p, (guVector){d * 10, -14, 0}, (guVector){d * 10, -7, 0}, 5.5f, 5.5f, .9f, 0x523018FF);
            section(&p, (guVector){0, 2, 11}, (guVector){0, 9, 12}, 7.5f, 6.5f, .8f, 0xD8B084FF);
            section(&p, (guVector){0, 1, 16}, (guVector){0, 4, 16}, 3.2f, 2.6f, .7f, 0x181414FF);
        } else if (monkey) {
            for (int d = -1; d <= 1; d += 2)
                section(&p, (guVector){d * 13, -4, 0}, (guVector){d * 13, 3, 0}, 5.0f, 5.0f, .7f, 0x7A4B28FF);
            section(&p, (guVector){0, -12, 0}, (guVector){0, -5, 0}, 9, 12, 1, 0x7A4B28FF);
        }
        for (int d = -1; d <= 1; d += 2) {
            if (scientist) {
                section(&p, (guVector){d * 5.2f, -3, 10}, (guVector){d * 5.2f, 4, 10}, 5.5f, 5.5f, .6f, 0x263240FF);
                section(&p, (guVector){d * 5.2f, -1.5f, 13}, (guVector){d * 5.2f, 2.5f, 13}, 3.6f, 3.6f, .5f, 0x58FF80FF);
            } else {
                section(&p, (guVector){d * 5, -2, 10}, (guVector){d * 5, 4, 10}, 4.5f, 4.2f, .6f, boot);
            }
        }
        if (civilian || area == FIELDS) {
            section(&p, (guVector){0, -14, 0}, (guVector){0, -6, 0}, 5, 13, 1, e->hair);
        } else if (scientist) {
            section(&p, (guVector){0, -17, -2}, (guVector){0, -10, -2}, 9, 12, 1, 0xE8EEF4FF);
        } else if (!bear && !monkey) {
            section(&p, (guVector){0, -15, 0}, (guVector){0, -5, 0}, 10, 14, 1, hat);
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
    float fade = e->state == E_KO && e->ko_t > 0.7f ? clampf((1.0f - e->ko_t) / 0.3f, 0, 1) : 1;
    if (e->state == E_FLEE) fade = clampf(1.4f - e->ko_t, 0, 1) * 0.94f + 0.06f;
    draw_person(e, hy, fade);

    if (e->state == E_KO || e->state == E_STUN) {
        for (int k = 0; k < 3; k++) {
            float a = R.t * 6 + k * 2.1f + e->seed;
            spr(SPR_SPARK, e->x + cosf(a) * 17 * s, hy - 15 * s + sinf(a) * 5 * s, 5 * s, 1, a, col_alpha(0xFFE040FF, fade));
        }
        if (e->state == E_STUN) text_c(e->x, hy - 28 * s, 0.50f, 0x60F0FFFF, "STUNNED!");
    }

    /* Aerial 1-hit AIR KO indicator */
    if (e->role == ROLE_AERIAL && e->state != E_KO && e->state != E_FLEE) {
        ring(e->x, hy + 10 * s, 26 * s, 0xFFE848DD, 2);
        text_c(e->x, hy - 26 * s, 0.44f, 0xFFE848FF, "AIR!");
    }

    /* Virtua Cop 3-stage lock-on ring (Green -> Yellow -> Flashing Red) + Justice Shot hand ring! */
    if (e->state == E_AIM && e->type != T_CIV && in_fight(g)) {
        float u = e->dur > 0 ? clampf(e->t / e->dur, 0, 1) : 1;
        u32 lc = u < 0.50f ? 0x50E878FF : u < 0.80f ? 0xFFE040FF
               : (sinf(R.t * 28.0f) > 0 ? WHITE : 0xFF3830FF);
        float rr = lerpf(32.0f, 11.0f, u) * s;
        ring(e->x, hy + 16 * s, rr, lc, u >= 0.80f ? 3 : 2);
        if (u >= 0.80f) ring(e->x, hy + 16 * s, rr + 6, 0xFF3830CC, 2);
        /* Faint laser line to targeted player */
        thick_line(e->hand_x, e->hand_y, e->aim_tx, e->aim_ty, 1.4f, col_alpha(lc, 0.45f));
        /* Glowing cyan hand reticle hinting Virtua Cop JUSTICE SHOT disarm! */
        if (e->hand_x > 1.0f) ring(e->hand_x, e->hand_y, 10 * s, 0x70FFE8CC, 2);
        if (u >= 0.50f) text_c(e->x, hy - 30 * s, 0.80f, lc, "!");
    }

    /* Hostage rescue tether */
    if (e->role == ROLE_CAPTOR && e->state != E_KO && e->rescue_pair >= 0 && R.en[e->rescue_pair].active) {
        Enemy *civ = &R.en[e->rescue_pair];
        thick_line(e->x, hy + 12 * s, civ->x, enemy_head_y(civ) + 12 * civ->s, 2.5f, 0xFF9030CC);
        text_c(e->x, hy - 44 * s, 0.48f, 0xFFE850FF, "RESCUE!");
    }

    /* Mid-boss HP & Bear Charge meter */
    if (e->role == ROLE_MIDBOSS && e->state != E_KO) {
        bar(e->x - 36, hy - 34 * s, 72, 7, e->hp / (float)e->hp_max, 0xFF6048FF, 0x201018FF);
        if (e->shield_hp > 0)
            bar(e->x - 36, hy - 42 * s, 72, 5, e->shield_hp / (float)e->shield_max, 0x70E0FFFF, 0x102438FF);
        if (e->midboss_id == 2 && e->charge_t >= 5.5f && e->charge_t < 7.8f) {
            bar(e->x - 48, e->gy + 6, 96, 10, e->charge_dmg / fmaxf(e->charge_need, 1), 0xFFE848FF, 0x481018FF);
            text_c(e->x, e->gy + 19, 0.46f, 0xFFE848FF, "STOP CHARGE!");
        }
    } else if ((e->type == T_HEAVY || e->type == T_MOB || e->role == ROLE_SHIELD) && e->hp < e->hp_max && e->state != E_KO) {
        bar(e->x - 18 * s, hy - 24 * s, 36 * s, 4, e->hp / (float)e->hp_max, 0xFFC040FF, 0x402800FF);
    }

    if (e->type == T_CIV && e->state != E_FLEE && e->expose > .4f) {
        float y = hy - 18 * s - 21;
        ring(e->x, hy + 16 * s, 26 * s, 0x60FF98AA, 2);
        rect(e->x - 42, y, 84, 18, 0x062C40F0);
        text_c(e->x, y, .46f, 0x90FFFFFF, "HELP!");
    }
}

static void draw_prop_overlays(Game *g) {
    ParkCamera cam = current_cam();
    for (int i = 0; i < R.prop_n; i++) {
        WorldProp *p = &R.props[i];
        if (!p->active || p->triggered) continue;
        if (R.mode == R_FORK && p->kind != PROP_FORK_SIGN) continue;
        float sx, sy;
        float k = park_project3d(cam, p->wx, p->wy + 3.5f, p->wz, &sx, &sy);
        if (k <= 0) continue;
        if (p->kind == PROP_CART) {
            ring(sx + k * 2.2f, sy + k * 0.5f, clampf(k * 1.6f, 10, 22), 0xFF4830DD, 2);
            text_c(sx, sy - 20, 0.40f, 0xFF9048FF, "BOOM!");
        } else if (p->kind == PROP_HYDRANT) {
            ring(sx, sy, clampf(k * 1.4f, 10, 20), 0x68E8FFDD, 2);
        } else if (p->kind == PROP_COIL) {
            ring(sx, sy - k * 2.0f, clampf(k * 1.5f, 10, 22), 0x68F0FFDD, 2);
            text_c(sx, sy - k * 3.5f - 14, 0.38f, 0x68F0FFFF, "TESLA!");
        } else if (p->kind == PROP_SIGN_DROP) {
            ring(sx, sy + k * 1.0f, clampf(k * 1.6f, 12, 24), 0xFFE848DD, 2);
            text_c(sx, sy - 18, 0.42f, 0xFFE848FF, "DROP SIGN!");
        } else if (p->kind == PROP_CHANDELIER) {
            ring(sx, sy, clampf(k * 1.8f, 12, 26), 0xFFE848DD, 2);
            text_c(sx, sy - 20, 0.42f, 0xFFE848FF, "DROP RIG!");
        } else if (p->kind == PROP_F1_VALVE) {
            ring(sx, sy, clampf(k * 1.5f, 12, 24), 0xFF6038DD, 2);
            text_c(sx, sy - 20, 0.40f, 0xFFA048FF, "F-1 BLAST!");
        } else if (p->kind == PROP_POOL_VALVE && R.phase >= 2) {
            ring(sx, sy, clampf(k * 1.5f, 12, 22), 0xFF5040DD, 2);
            text_c(sx, sy - 20, 0.40f, 0x70FFE8FF, "VALVE!");
        } else if (p->kind == PROP_SECRET_LOCK) {
            ring(sx, sy, clampf(k * 1.5f, 12, 22), 0xFFE848EE, 3);
            text_c(sx, sy - 20, 0.40f, 0xFFE848FF, "SECRET!");
        } else if (p->kind == PROP_DRAGON_BOAT) {
            ring(sx, sy, clampf(k * 1.8f, 14, 26), 0xFFE848EE, 3);
            text_c(sx, sy - 22, 0.44f, 0xFFE848FF, "DRAGON HEAD!");
        } else if (p->kind == PROP_EMBLEM) {
            ring(sx, sy, clampf(k * 1.1f, 9, 18), 0xFFE848CC, 2);
        } else if (p->kind == PROP_FORK_SIGN && R.mode == R_FORK) {
            int side = p->tag;
            const char *lbl = side ? FORK_RIGHT[R.fork_id] : FORK_LEFT[R.fork_id];
            rect(sx - 96, sy - 30, 192, 54, 0x0A2418E8);
            rect_outline(sx - 96, sy - 30, 192, 54, 0xFFE848FF, 3);
            text_c(sx, sy - 22, 0.40f, 0xFFE860FF, "%s", lbl);
            bar(sx - 74, sy + 6, 148, 10, R.fork_votes[side] / (float)nplayers(g), 0x60FF90FF, 0x102818FF);
        }
    }
    (void)g;
}

static void draw_shark(Game *g) {
    if (!R.shark_up) return;
    /* Fountain Geysers (Act 2 & 3) */
    for (int i = 0; i < MAX_GEYSERS; i++) {
        ParkGeyser *ge = &R.geysers[i];
        if (!ge->active) continue;
        if (ge->t < 1.25f) {
            float u = ge->t / 1.25f;
            u32 gc = u > 0.75f ? 0xFF4038FF : 0xFFE850FF;
            rect(ge->x - 28, 120, 56, POOL_Y - 120, col_alpha(gc, .22f));
            ring(ge->x, POOL_Y, 38 - 18 * u, gc, 3);
            bar(ge->x - 24, POOL_Y + 12, 48, 6, u, gc, 0x102438FF);
        } else {
            rect(ge->x - 28, 120, 56, POOL_Y - 120, 0x70E4FF88);
            rect(ge->x - 14, 120, 28, POOL_Y - 120, 0xE0FCFFAA);
        }
    }

    if (R.sstate == SH_CIRCLE || R.sstate == SH_TELE) {
        ellipse(R.fin_x, POOL_Y + 20, 30, 7, 0x00000040);
        if (R.sstate == SH_TELE) {
            float u = R.dur > 0 ? clampf(R.sst / R.dur, 0, 1) : 1;
            float blink = 0.5f + 0.4f * (0.5f + 0.5f * sinf(R.sst * 12));
            /* Dotted red breach arc preview! */
            for (int k = 1; k < 7; k++) {
                float bu = k / 7.0f;
                float px = lerpf(R.x0, R.x1, bu);
                float py = POOL_Y + 24 - sinf(bu * 3.14159f) * 165;
                disc(px, py, 4.0f, col_alpha(0xFF4838FF, blink));
            }
            ring(R.x0, POOL_Y + 6, 34, col_alpha(0xFF3030FF, blink), 3);
            ring(R.x0, POOL_Y + 6, 28 + 10 * u, col_alpha(WHITE, blink), 3);
            text_c(R.x0, POOL_Y - 64, 1.4f, col_alpha(0xFFFF40FF, 0.4f + blink), "!");
        }
        spr(SPR_FIN, R.fin_x, R.fin_y, 1.0f, R.fin_dir, 0, WHITE);
        return;
    }
    SharkPose pose = park_shark_pose();
    shark_shadow(&pose, POOL_Y + 10);
    shark_mesh_draw(&pose, R.hurt > 0 && !g->calm_mode);
    if (g->boss_dead) return;
    float ex, ey, mx, my, gx, gy;
    int exposed;
    shark_weak(&ex, &ey, &mx, &my, &gx, &gy, &exposed);
    if (exposed) {
        float pulse = g->calm_mode ? 0 : 2 * sinf(R.t * 9);
        ring(ex, ey, 17 + pulse, 0xFFDA40FF, 3);
        ring(gx, gy, 15 + pulse, 0xFF9040DD, 2);
        ring(mx, my, (R.sstate == SH_BITE ? 32 : 24) + pulse, 0xFF4058FF, 3);
    }
    if (R.sstate == SH_BITE) {
        float u = clampf(R.sst / R.bite_lineup, 0, 1);
        u32 bc = u < 0.5f ? 0xFFE048CC : u < 0.8f ? 0xFF8838DD : 0xFF3030FF;
        ring(R.bite_x, R.bite_y, 90 - 52 * u, bc, 3);
        float x = clampf(R.bite_x, 110, 530);
        float y = fminf(360, R.bite_y + 80);
        rect(x - 85, y, 170, 43, 0x07152BEA);
        text_c(x, y + 2, .62f, 0xFFDB52FF, u >= 1 ? "SNAP!" : (R.phase >= 3 ? "SYNC BREAK!" : "STOP BITE!"));
        bar(x - 69, y + 27, 138, 9, (float)R.bite_dmg / R.bite_need, 0x52E79FFF, 0x731D39FF);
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
        if (h->spitter) {
            u32 sc = (!h->shot && u > 0.25f) ? 0xFFE848FF : 0x50C8FFFF;
            ring(hx, hy, 34, col_alpha(sc, 0.85f), 2);
            if (!h->shot && u > 0.28f) text_c(hx, hy - 36, 0.56f, 0xFFE848FF, "!");
        }
    }
}

static void draw_bonus_room(void) {
    if (R.mode != R_BONUS) return;
    for (int i = 0; i < MAX_BONUS; i++) {
        BonusTarget *b = &R.bonus[i];
        if (!b->active) continue;
        u32 c = b->kind == 1 ? 0x58FF88FF : b->kind == 2 ? 0x70E8FFFF : 0xFFE048FF;
        glow(b->x, b->y, 34, col_alpha(c, 0.45f));
        disc(b->x, b->y, 20, c);
        ring(b->x, b->y, 24, WHITE, 2);
        text_c(b->x, b->y - 8, 0.40f, 0x081828FF, b->kind == 1 ? "+HP" : b->kind == 2 ? "MEGA" : "500");
    }
}

static void rail_draw_boss(Game *g) {
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s < 1.05f) draw_enemy(g, &R.en[i]);
    draw_shark(g);
    if (R.shark_up && R.sstate == SH_BITE && g->num_players > 1)
        text_c(CX, 106 + (g->safe_area ? 12.0f : 0.0f), .51f, 0xFFE848FF, R.sync_eye_t > 0 ? "PARTNER: MOUTH!" :
               R.sync_mouth_t > 0 ? "PARTNER: EYE!" : "SYNC: EYE + MOUTH");
    draw_hammers(g);
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (R.en[i].active && R.en[i].s >= 1.05f) draw_enemy(g, &R.en[i]);
    draw_prop_overlays(g);
    draw_bonus_room();
}

/* ----------------------------------------------------------- Supply Drops */
/* Sector 0 (WILLOW) keeps W_RIFLE at the exact (22, 19) position tested by tools/test-weapons.sh! */
static const Weapon supplies[SEC_COUNT] = {
    W_RIFLE, W_SHOTGUN, W_GRENADE, W_PLASMA, W_MINIGUN, W_MEGA, W_RIFLE, W_MEGA
};
static const int crate_kind[SEC_COUNT] = {
    CRATE_OVERCLOCK, CRATE_MEDKIT, CRATE_OVERCLOCK, CRATE_STAR,
    CRATE_OVERCLOCK, CRATE_MEGA, CRATE_MEDKIT, CRATE_MEGA
};

static float supply_position(float *x, float *y) {
    if (R.collected & (1u << R.sector)) return 0;
    if (R.mode == R_FORK || R.mode == R_BONUS) return 0;
    float z = SECTOR_Z[R.sector] + 19;
    float k = park_ground(R.sector == WILLOW ? park_camera(R.cam_z, R.vel) : current_cam(),
                          R.sector % 2 ? -22 : 22, z, x, y);
    *y -= k * (17 + .55f * sinf(R.t * 3));
    return clampf(k * 2.6f, 17, 27);
}

static int park_pickup(Game *g, int player, float x, float y) {
    float cx, cy, r = supply_position(&cx, &cy);
    if (!r || fabsf(cx - x) > r * 1.35f || fabsf(cy - y) > r) return 0;
    R.collected |= 1u << R.sector;
    int ck = crate_kind[R.sector];
    if (ck == CRATE_MEDKIT) {
        int cap = game_team_hp_max(g);
        int heal = cap - g->team_hp;
        if (heal > 15) heal = 15;
        if (heal < 0) heal = 0;
        g->team_hp += heal;
        g->heal_amount = heal; g->heal_flash = 1.6f;
        sound_play_at(SFX_RESCUE, cx);
        char msg[32];
        snprintf(msg, sizeof msg, "+%d TEAM HP!", heal);
        game_popup(g, cx, cy - 26, 0x60FF90FF, msg);
    } else if (ck == CRATE_MEGA) {
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (g->pl[i].joined && g->pl[i].mega < MEGA_MAX) g->pl[i].mega++;
        sound_play_at(SFX_JOIN, cx);
        game_popup(g, cx, cy - 26, 0x70E8FFFF, "TEAM +1 MEGA!");
    } else if (ck == CRATE_STAR) {
        game_add_score(g, player, 1000, cx, cy - 26, "BONUS +1000!");
        game_add_overdrive(g, 18.0f);
        sound_play_at(SFX_CHAIN_UP, cx);
    } else {
        weapons_grant_overclock(g, player, supplies[R.sector]);
    }
    game_particles_k(g, cx, cy, 16, 0xFFE868FF, 180, 4, 100, PK_STAR);
    return 1;
}

static void draw_pickup(Game *g) {
    float x, y, r = supply_position(&x, &y);
    if (!r || g->boss_dead) return;
    int ck = crate_kind[R.sector];
    const WeaponSpec *spec = &arsenal[supplies[R.sector]];
    u32 col = ck == CRATE_MEDKIT ? 0x58FF88FF : ck == CRATE_MEGA ? 0x70E8FFFF
            : ck == CRATE_STAR ? 0xFFE848FF : 0xFFD848FF;
    const char *lbl = ck == CRATE_MEDKIT ? "+15 HP" : ck == CRATE_MEGA ? "MEGA CORE"
                    : ck == CRATE_STAR ? "STAR 1000" : spec->name;
    float w = r * 1.28f;
    glow(x, y, r * 2.5f, col_alpha(col, .52f));
    rect(x - w, y - r * .73f, 2 * w, r * 1.46f, 0x0B1B33FF);
    rect_outline(x - w, y - r * .73f, 2 * w, r * 1.46f, col, 2);
    rect(x - r * .4f, y - r * .11f, r * .8f, r * .22f, WHITE);
    rect(x - r * .11f, y - r * .4f, r * .22f, r * .8f, WHITE);
    rect(x - 46, y + r * .73f, 92, 18, 0x07162CEB);
    text_c(x, y + r * .73f, .46f, col, "%s", lbl);
}

static void rail_draw_front(Game *g) {
    float pad = g->safe_area ? 12.0f : 0.0f;
    float y = 60.0f + pad;
    rect(116, y, 408, 28, 0x081830DF);
    rect(116, y, 4, 28, 0xFFCD42FF);
    for (int i = 0; i < SEC_COUNT; i++) {
        u32 ink = i == R.sector ? 0xFFCF45FF : i < R.sector ? 0x56E6C2FF : 0x516783FF;
        rect(128 + i * 10, i == R.sector ? y + 7 : y + 11, 7, i == R.sector ? 14 : 6, ink);
    }
    float nz = fminf(0.50f, 196.0f / fmaxf(1, text_width(LOC_NAME[R.sector], 1)));
    text_c(324, y + 5, nz, WHITE, "%s", LOC_NAME[R.sector]);
    int left = sector_left();
    if (R.mode == R_FORK)
        text_c(474, y + 5, .48f, 0xFFE850FF, "FORK %.0fs", ceilf(R.fork_t));
    else if (R.mode == R_BONUS)
        text_c(474, y + 5, .48f, 0xFFE850FF, "BONUS %.0fs", ceilf(R.bonus_t));
    else if (R.sector == FOUNTAIN)
        text_c(474, y + 5, .48f, 0xFFCC4AFF, "ACT %d", R.phase);
    else if (left)
        text_c(474, y + 5, .48f, 0xFFCC4AFF, "%d LEFT", left);
    else text_c(474, y + 5, .48f, 0x56E6C2FF, "CLEAR");

    /* Off-screen directional threat chevrons for aiming enemies outside the viewport */
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (!e->active || e->type == T_CIV || e->state != E_AIM) continue;
        if (e->x < -view_margin + 12)
            text(-view_margin + 12 + pad, 230, 0.72f, 0xFF4838FF, "<< !");
        else if (e->x > 640 + view_margin - 12)
            text(640 + view_margin - 56 - pad, 230, 0.72f, 0xFF4838FF, "! >>");
    }

    draw_pickup(g);
}

/* ---------------------------------------------------------------- shooting */
/* Match draw_single_cover's shrinking height and two-unit depth. */
static int cover_contains(WorldProp *p, float x, float y) {
    if (p->kind != PROP_COVER || !p->active || p->triggered || p->hp <= 0) return 0;
    ParkCamera c = current_cam();
    float h = p->h * fmaxf(.35f, p->hp / (float)p->hp_max) + .55f;
    float sx, top, bottom, bx;
    float k = park_project3d(c, p->wx, h, p->wz - 1.8f, &sx, &top);
    park_project3d(c, p->wx, 0, p->wz - 3.8f, &bx, &bottom);
    return k > 0 && y >= top && y <= bottom &&
           x >= fminf(sx, bx) - k*p->w*.5f && x <= fmaxf(sx, bx) + k*p->w*.5f;
}

static int damage_cover(Game *g, WorldProp *p, int player, float x, float y, float r, int power) {
    p->hit_t = 0.12f;
    int cdmg = (r < 20 && player >= 0 && g->pl[player].guns.selected == W_RIFLE) ? power * 2 : power;
    p->hp -= cdmg;
    game_particles(g, x, y, 6, 0xC8A868FF, 160, 4, 300);
    if (p->hp <= 0) {
        p->triggered = 1;
        if (player >= 0 && player < MAX_PLAYERS) g->pl[player].props_broken++;
        sound_play_at(SFX_SHIELD_BREAK, x);
        game_add_score(g, player, 150, x, y - 16, "COVER SHREDDED!");
        game_particles(g, x, y, 14, 0xD8B070FF, 240, 5, 320);
    }
    return HIT_ARMOR;
}

static int shoot_props(Game *g, int player, float x, float y, float r, int power) {
    ParkCamera cam = current_cam();
    int hit = HIT_NONE;
    for (int i = 0; i < R.prop_n; i++) {
        WorldProp *p = &R.props[i];
        if (!p->active || p->triggered) continue;
        if (R.mode == R_FORK && p->kind != PROP_FORK_SIGN) continue;
        float sx, sy;
        float k = park_project3d(cam, p->wx, p->wy + 3.0f, p->wz, &sx, &sy);
        if (k <= 0) continue;
        float pr = clampf(k * (p->kind == PROP_FORK_SIGN ? 4.8f : p->kind == PROP_COVER ? 3.2f : 2.2f), 16, 68);
        if (!near2(x, y, sx, sy, pr + r)) continue;

        if (p->kind == PROP_FORK_SIGN && R.mode == R_FORK) {
            int side = p->tag & 1;
            p->hit_t = 0.14f;
            if (player < 0 || player >= MAX_PLAYERS ||
                ((R.fork_voter_mask[0] | R.fork_voter_mask[1]) & (1 << player))) return HIT_NONE;
            R.fork_votes[side]++;
            R.fork_voter_mask[side] |= (1 << player);
            sound_play_at(SFX_MENU, sx);
            game_popup(g, sx, sy - 34, 0xFFE848FF, side ? "EAST!" : "WEST!");
            return HIT_SIDE_TARGET;
        }
        if (p->kind == PROP_EMBLEM) {
            p->triggered = 1;
            g->emblems_mask |= (1 << (p->tag & 7));
            if (player >= 0 && player < MAX_PLAYERS) g->pl[player].props_broken++;
            sound_play_at(SFX_CHAIN_UP, sx);
            game_add_score(g, player, 750, sx, sy - 20, "EMBLEM! +750");
            game_particles_k(g, sx, sy, 16, 0xFFE848FF, 240, 5, 80, PK_STAR);
            return HIT_SIDE_TARGET;
        }
        if (p->kind == PROP_SECRET_LOCK) {
            p->hit_t = 0.14f;
            p->hp -= power;
            if (p->hp <= 0) {
                p->triggered = 1;
                R.bonus_unlocked = 1;
                sound_play_at(SFX_RESCUE, sx);
                game_add_score(g, player, 600, sx, sy - 24, "SECRET UNLOCKED!");
                game_particles_k(g, sx, sy, 20, 0xFFE848FF, 260, 5, 100, PK_STAR);
            }
            return HIT_SIDE_TARGET;
        }
        if (p->kind == PROP_COVER) {
            if (r < 25) continue; /* direct impacts resolved before enemy hits */
            return damage_cover(g, p, player, sx, sy, r, power);
        }
        /* Explosive / Hazard Props! */
        p->hit_t = 0.14f;
        p->hp -= power;
        if (p->hp <= 0) {
            p->triggered = 1;
            p->fx_t = 1.0f;
            if (player >= 0 && player < MAX_PLAYERS) g->pl[player].props_broken++;
            if (p->kind == PROP_CART) {
                sound_play_at(SFX_EXPLODE, sx);
                game_shake(g, 11);
                game_add_score(g, player, 400, sx, sy - 26, "CHAIN BLAST!");
                game_particles(g, sx, sy, 28, 0xFF8830FF, 320, 7, 220);
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].type != T_CIV && R.en[e].state != E_KO &&
                        fabsf(R.en[e].x - sx) < 165) ko_enemy(g, &R.en[e], player, 0);
            } else if (p->kind == PROP_HYDRANT) {
                sound_play_at(SFX_GEYSER, sx);
                game_add_score(g, player, 300, sx, sy - 26, "HYDRANT LAUNCH!");
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].type != T_CIV && R.en[e].state != E_KO && R.en[e].role != ROLE_MIDBOSS) {
                        R.en[e].role = ROLE_AERIAL; R.en[e].wy = 10.0f; R.en[e].hp = 1;
                    }
            } else if (p->kind == PROP_COIL) {
                sound_play_at(SFX_SHIELD_BREAK, sx);
                game_add_score(g, player, 350, sx, sy - 26, "TESLA STUN!");
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].type != T_CIV && R.en[e].state != E_KO) {
                        R.en[e].state = E_STUN; R.en[e].stun_t = 2.5f;
                    }
            } else if (p->kind == PROP_SIGN_DROP) {
                sound_play_at(SFX_SLAM, sx);
                game_shake(g, 10);
                game_add_score(g, player, 500, sx, sy - 20, "SIGN DROP!");
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].type != T_CIV && R.en[e].state != E_KO && R.en[e].wy < 4.0f)
                        ko_enemy(g, &R.en[e], player, 0);
            } else if (p->kind == PROP_CHANDELIER) {
                sound_play_at(SFX_SLAM, sx);
                game_shake(g, 12);
                game_add_score(g, player, 700, sx, sy - 20, "CHANDELIER DROP!");
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].role == ROLE_MIDBOSS && R.en[e].state != E_KO) {
                        R.en[e].shield_hp = 0;
                        R.en[e].hp -= (R.en[e].hp_max * 2) / 5;
                        R.en[e].state = E_STUN; R.en[e].stun_t = 2.4f;
                        if (R.en[e].hp <= 0) ko_enemy(g, &R.en[e], player, 1);
                    }
            } else if (p->kind == PROP_F1_VALVE) {
                sound_play_at(SFX_EXPLODE, sx);
                game_shake(g, 12);
                game_add_score(g, player, 600, sx, sy - 24, "F-1 IGNITION!");
                for (int e = 0; e < MAX_ENEMIES; e++)
                    if (R.en[e].active && R.en[e].type != T_CIV && R.en[e].state != E_KO) {
                        if (R.en[e].role == ROLE_MIDBOSS) R.en[e].hp -= 10;
                        if (R.en[e].role == ROLE_MIDBOSS && R.en[e].hp > 0) {
                            R.en[e].state = E_STUN;
                            R.en[e].stun_t = 2.0f;
                        }
                        else ko_enemy(g, &R.en[e], player, 0);
                    }
            } else if (p->kind == PROP_POOL_VALVE) {
                sound_play_at(SFX_BLOCK, sx);
                R.valve_stun_t = 5.0f;
                for (int j = 0; j < MAX_GEYSERS; j++) R.geysers[j].active = 0;
                game_add_score(g, player, 500, sx, sy - 24, "GEYSERS CUT!");
            } else if (p->kind == PROP_DRAGON_BOAT) {
                sound_play_at(SFX_EXPLODE, sx);
                splash_at(g, sx, sy + 20, 26);
                game_add_score(g, player, 1500, sx, sy - 24, "DRAGON CAPSIZED!");
                game_add_overdrive(g, 20.0f);
            }
        }
        return HIT_SIDE_TARGET;
    }
    return hit;
}

static int park_interact(Game *g, int player, float x, float y, int pressed) {
    if (R.mode != R_FORK) return 0;
    if (pressed) shoot_props(g, player, x, y, 0, 0);
    return 1;
}

static int rail_shoot(Game *g, int player, float x, float y, float r, int power) {
    if (R.mode == R_FORK) return HIT_NONE;
    /* Secret Bonus Room target shooting */
    if (R.mode == R_BONUS) {
        for (int i = 0; i < MAX_BONUS; i++) {
            BonusTarget *b = &R.bonus[i];
            if (!b->active || !near2(x, y, b->x, b->y, 26 + r)) continue;
            b->active = 0;
            sound_play_at(SFX_CHAIN_UP, b->x);
            game_particles_k(g, b->x, b->y, 12, 0xFFE860FF, 220, 4, 80, PK_STAR);
            if (b->kind == 1) {
                int cap = game_team_hp_max(g);
                int h = cap - g->team_hp; if (h > 15) h = 15; if (h < 0) h = 0;
                g->team_hp += h;
                char msg[32];
                snprintf(msg, sizeof msg, "+%d HP!", h);
                game_popup(g, b->x, b->y - 20, 0x60FF98FF, msg);
            } else if (b->kind == 2) {
                if (player >= 0 && g->pl[player].mega < MEGA_MAX) g->pl[player].mega++;
                game_popup(g, b->x, b->y - 20, 0x70E8FFFF, "+1 MEGA!");
            } else {
                game_add_score(g, player, 500, b->x, b->y - 20, "+500!");
            }
            return HIT_SIDE_TARGET;
        }
        return HIT_NONE;
    }

    int result = HIT_NONE;
    int dual_crit = (r < 20 && player >= 0 && g->pl[player].guns.selected == W_DUAL);
    int plasma_pierce = (r == 40 && player >= 0 && g->pl[player].guns.selected == W_PLASMA);

    /* Test the projected front face before the crouching body behind it. */
    if (r < 25 && !plasma_pierce) {
        for (int j = 0; j < R.prop_n; j++) {
            WorldProp *p = &R.props[j];
            if (cover_contains(p, x, y))
                return damage_cover(g, p, player, x, y, r, power);
        }
    }
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (!e->active || e->state == E_KO || e->state == E_FLEE || e->state == E_WAIT) continue;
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
                if (r < 20) return HIT_ARMOR;
                if (result == HIT_NONE) result = HIT_ARMOR;
            }
            continue;
        }
        int blast = r >= 25.0f;

        /* 1. Aerial 1-hit AIR KO! */
        if (e->role == ROLE_AERIAL && near2(e->x, hy + 12 * s, x, y, 28 * s + r)) {
            ko_enemy(g, e, player, 3);
            result = HIT_SIDE_TARGET;
            if (r < 20) return result;
            continue;
        }

        /* 2. Virtua Cop JUSTICE SHOT (Disarm aiming hand!) */
        if (e->state == E_AIM && e->hand_x > 1.0f && near2(e->hand_x, e->hand_y, x, y, 13 * s + 5 + fminf(r, 12.0f))) {
            if (e->role == ROLE_MIDBOSS) {
                e->hp -= 4 * power;
                e->state = E_STUN; e->stun_t = 1.6f;
                sound_play_at(SFX_DISARM, e->hand_x);
                game_add_score(g, player, 400, e->hand_x, e->hand_y - 24, "DISARM STUN!");
                if (e->hp <= 0) ko_enemy(g, e, player, 2);
            } else {
                ko_enemy(g, e, player, 2);
                /* Shooting a Mad Scientist's glowing green flask blasts adjacent foes! */
                if (e->area == SCIENCE) {
                    game_particles(g, e->hand_x, e->hand_y, 18, 0x58FF88FF, 260, 6, 160);
                    game_popup(g, e->hand_x, e->hand_y - 44, 0x58FF88FF, "FLASK BOOM!");
                }
            }
            result = HIT_FLOOR_WEAK;
            if (r < 20) return result;
            continue;
        }

        /* 3. Headshot (bypasses front shield on precision aim!) */
        if (e->expose > 0.30f && near2(hx, hy, x, y, 14 * s + 6 + r)) {
            e->hurt = 0.14f;
            if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.50f);
            int hdmg = 2 * power + (dual_crit ? 1 : 0);
            if (e->role == ROLE_MIDBOSS && e->midboss_id == 2 && e->charge_t >= 5.5f && e->charge_t < 7.8f) {
                e->charge_dmg += hdmg * 3;
                if (e->charge_dmg >= e->charge_need) {
                    e->charge_t = 0; e->state = E_STUN; e->stun_t = 2.0f;
                    sound_play_at(SFX_BLOCK, hx);
                    game_popup(g, hx, hy - 36, 0x60FF98FF, "CHARGE STOPPED!");
                }
            }
            if (e->type == T_HEAVY || e->role == ROLE_MIDBOSS || e->role == ROLE_SHIELD) {
                e->hp -= hdmg;
                deal_park_chip(g, player, 4 * power, hx, hy);
                if (e->hp <= 0) ko_enemy(g, e, player, 1);
            } else {
                ko_enemy(g, e, player, 1);
            }
            result = HIT_FLOOR_WEAK;
            if (r < 20) return result;
            continue;
        }

        /* 4. Body / Shield hit */
        float bx, by; enemy_center(e, &bx, &by);
        int covered = 0;
        for (int j = 0; j < R.prop_n; j++) {
            WorldProp *p = &R.props[j];
            if (p->active && !p->triggered && p->hp > 0 && p->kind == PROP_COVER &&
                p->tag == e->slot % 4 && fabsf(p->wz - e->wz) < 1 &&
                fabsf(p->wx - park_path(e->wz) - e->wx) <= p->w * .5f && cover_contains(p, bx, by)) covered = 1;
        }
        if ((!covered || blast || plasma_pierce || e->expose > 0.40f) && near2(bx, by, x, y, 26 * s + 4 + r)) {
            if (e->shield_hp > 0 && !plasma_pierce && r < 40.0f) {
                e->shield_hp -= power;
                e->hurt = 0.08f;
                if (e->shield_hp <= 0) {
                    sound_play_at(SFX_SHIELD_BREAK, bx);
                    game_add_score(g, player, 300, bx, by - 30, "SHIELD BREAK!");
                    game_particles(g, bx, by, 18, 0x90E0FFFF, 260, 5, 240);
                    e->state = E_STUN; e->stun_t = 1.4f;
                } else {
                    sound_play_at(SFX_TINK, bx);
                }
                result = e->shield_hp <= 0 ? HIT_SIDE_TARGET : HIT_ARMOR;
                if (r < 20) return result;
                continue;
            }
            int crouched = e->expose <= 0.40f;
            e->hp -= power;
            e->hurt = 0.14f;
            if (e->role == ROLE_RUSHER) e->wz += 3.5f; /* stagger rushers back! */
            if (e->state == E_AIM) e->t = fmaxf(0, e->t - 0.50f);
            if (e->role == ROLE_MIDBOSS && e->midboss_id == 2 && e->charge_t >= 5.5f && e->charge_t < 7.8f) {
                e->charge_dmg += power * 2;
                if (e->charge_dmg >= e->charge_need) {
                    e->charge_t = 0; e->state = E_STUN; e->stun_t = 2.0f;
                    sound_play_at(SFX_BLOCK, bx);
                    game_popup(g, bx, by - 36, 0x60FF98FF, "CHARGE STOPPED!");
                }
            }
            deal_park_chip(g, player, 2 * power, bx, by);
            game_particles(g, x, y, blast ? 10 : 5, e->shirt, 200, 4, 200);
            if (e->hp <= 0) {
                ko_enemy(g, e, player, 0);
                if (crouched) game_popup(g, bx, by - 44, 0xFFB840FF, "COVER BLAST!");
            }
            result = HIT_SIDE_TARGET;
            if (r < 20) return result;
            continue;
        }
    }

    /* Interactive 3D World Props (fork signs, emblems, carts, hydrants, valves, cover) */
    if (result == HIT_NONE || r >= 20) {
        int ph = shoot_props(g, player, x, y, r, power);
        if (ph != HIT_NONE && result == HIT_NONE) result = ph;
    }

    /* Unisphere Megajaw Finale (capped to 1 weak spot per splash blast, hammerheads return HIT_SIDE_TARGET) */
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
                    game_add_score(g, player, 250, hx, hy - 26, "HAMMER DOWN!");
                    game_particles(g, hx, hy, 12, 0x7FC8E8FF, 240, 5, 300);
                    if (h->t / h->dur < 0.8f) game_hitstop(g, 0.04f);
                }
                return HIT_SIDE_TARGET;
            }
        }
        float ex, ey, mx, my, gx, gy; int exposed;
        shark_weak(&ex, &ey, &mx, &my, &gx, &gy, &exposed);
        if (exposed) {
            float mr = (R.sstate == SH_BITE ? 30 : 22) + r;
            int hit_m = near2(mx, my, x, y, mr);
            int hit_e = near2(ex, ey, x, y, 16 + r);
            int hit_g = near2(gx, gy, x, y, 18 + r);
            if (hit_m || hit_e || hit_g) {
                /* Pick single best weak spot so wide blasts never triple-dip */
                int mult = (R.sstate == SH_BITE && R.sst < R.bite_lineup) ? 2 : 1;
                int dmg = hit_m ? (4 * power * mult) : hit_e ? (5 * power) : (4 * power);
                float wx = hit_m ? mx : hit_e ? ex : gx;
                float wy = hit_m ? my : hit_e ? ey : gy;
                if (R.sstate == SH_BITE && hit_e && !hit_m) { R.sync_eye_pl = player; R.sync_eye_t = 0.45f; }
                if (R.sstate == SH_BITE && hit_m) { R.sync_mouth_pl = player; R.sync_mouth_t = 0.45f; }
                /* Co-op SYNC BREAK when two players hit Eye + Mouth simultaneously during Bite! */
                if (R.sstate == SH_BITE && g->num_players > 1 &&
                    R.sync_eye_t > 0 && R.sync_mouth_t > 0 &&
                    R.sync_eye_pl >= 0 && R.sync_mouth_pl >= 0 && R.sync_eye_pl != R.sync_mouth_pl) {
                    R.sync_eye_t = R.sync_mouth_t = 0;
                    dmg += 20;
                    game_add_score(g, player, 800, wx, wy - 44, "SYNC BREAK!");
                    game_add_overdrive(g, 22.0f);
                    sound_play(SFX_OVERDRIVE);
                }
                game_damage_boss(g, player, dmg, wx, wy);
                R.hurt = 0.1f;
                if (R.sstate == SH_BITE) { R.bite_dmg += dmg; R.last_bite_pl = player; }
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
    /* Vote at branching forks (varies across seeds/players to exercise all 8 routes!) */
    if (R.mode == R_FORK) {
        int want = ((int)(R.t * 10) + R.fork_id + which) & 1;
        for (int i = 0; i < R.prop_n; i++) {
            if (R.props[i].active && R.props[i].kind == PROP_FORK_SIGN && (R.props[i].tag & 1) == want) {
                park_project3d(current_cam(), R.props[i].wx, 5.0f, R.props[i].wz, x, y);
                return 1;
            }
        }
        return 0;
    }
    if (R.mode == R_BONUS) {
        for (int i = 0; i < MAX_BONUS; i++) {
            if (!R.bonus[i].active) continue;
            *x = R.bonus[i].x; *y = R.bonus[i].y;
            return 1;
        }
        return 0;
    }
    if (which % 2 == 1) {
        float bz = -1;
        for (int i = 0; i < MAX_PROJ; i++)
            if (g->proj[i].active && g->proj[i].z > bz) { bz = g->proj[i].z; *x = g->proj[i].x; *y = g->proj[i].y; }
        if (bz >= 0) return 1;
    }
    Enemy *aiming = NULL, *up = NULL;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &R.en[i];
        if (!e->active || e->type == T_CIV || e->state == E_KO || e->state == E_FLEE) continue;
        if (e->state == E_AIM && e->expose > 0.5f) { aiming = e; break; }
        if (e->expose > 0.5f && !up) up = e;
    }
    Enemy *tgt = aiming ? aiming : up;
    if (tgt) {
        if (tgt->expose > 0.7f) { *x = tgt->x; *y = enemy_head_y(tgt); }
        else enemy_center(tgt, x, y);
        return 1;
    }
    if (R.shark_up) {
        if (which % 2 == 0) {
            for (int i = 0; i < 6; i++) {
                if (!R.ham[i].active) continue;
                ham_pos(&R.ham[i], x, y);
                return 1;
            }
        }
        float ex, ey, mx, my, gx, gy; int exposed;
        shark_weak(&ex, &ey, &mx, &my, &gx, &gy, &exposed);
        if (exposed) { *x = mx; *y = my; return 1; }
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
    if (p->kind == PK_BOOT) {
        float bx = p->x, by = p->y;
        thick_line(bx - dy * r * 0.55f, by + dx * r * 0.55f, bx + dy * r * 0.35f, by - dx * r * 0.35f, r * 0.46f, 0x7A5030FF);
        thick_line(bx + dy * r * 0.25f, by - dx * r * 0.25f, bx + dy * r * 0.25f + dx * r * 0.55f, by - dx * r * 0.25f + dy * r * 0.55f, r * 0.40f, 0x5C3A20FF);
    } else if (p->kind == PK_FOOD) {
        float sx = dx, sy = dy * 0.6f;
        thick_line(p->x - sx * r * 0.65f, p->y - sy * r * 0.65f, p->x + sx * r * 0.65f, p->y + sy * r * 0.65f, r * 0.52f, 0xE6A454FF);
        thick_line(p->x - sx * r * 0.54f, p->y - sy * r * 0.54f - r * 0.08f, p->x + sx * r * 0.54f, p->y + sy * r * 0.54f - r * 0.08f, r * 0.28f, 0xB84426FF);
        thick_line(p->x - sx * r * 0.42f, p->y - sy * r * 0.42f - r * 0.14f, p->x + sx * r * 0.42f, p->y + sy * r * 0.42f - r * 0.14f, r * 0.10f, 0xFFE038FF);
    } else if (p->kind == PK_BALL) {
        disc(p->x, p->y, r * 0.62f, 0xF4F4ECFF);
        disc(p->x + cosf(a) * r * 0.3f, p->y + sinf(a) * r * 0.3f, r * 0.19f, 0x14161AFF);
    } else if (p->kind == PK_PIE) {
        disc(p->x, p->y, r * 0.64f, 0xB8BCC4FF);
        disc(p->x, p->y - r * 0.08f, r * 0.50f, 0xFFF7E8FF);
        disc(p->x, p->y - r * 0.22f, r * 0.14f, 0xE03028FF);
    } else if (p->kind == PK_BOARDK) {
        spr(SPR_BOARD, p->x, p->y, r * 1.5f, 1, p->spin * 2.2f, WHITE);
    } else if (p->kind == PK_BANANA) {
        float x0 = p->x - dx * r * 0.58f, y0 = p->y - dy * r * 0.58f;
        float x2 = p->x + dx * r * 0.58f, y2 = p->y + dy * r * 0.58f;
        float xm = p->x - dy * r * 0.38f, ym = p->y + dx * r * 0.38f;
        thick_line(x0, y0, xm, ym, r * 0.34f, 0xFFE238FF);
        thick_line(xm, ym, x2, y2, r * 0.34f, 0xFFD020FF);
    } else if (p->kind == PK_FLASK) {
        glow(p->x, p->y, r * 1.15f, 0x48FF8880);
        disc(p->x + dy * r * 0.14f, p->y - dx * r * 0.14f, r * 0.52f, 0x3CE878FF);
        ring(p->x + dy * r * 0.14f, p->y - dx * r * 0.14f, r * 0.52f, 0xE8FCFFFF, 2);
    } else if (p->kind == PK_SPIT) {
        spr(SPR_SPOUT, p->x, p->y, r * 1.3f, 1, -p->spin * 1.5f, WHITE);
    } else {
        disc(p->x, p->y, r * 0.52f, 0xFF9040FF);
    }
}

const BossDef BOSS_PARK = {
    .name = "CORONA PARK",
    .tagline = "Branching Queens campaign to Unisphere Megajaw",
    .implemented = 1,
    .base_hp = 520,
    .hp_per_extra_player = 180,
    .init = rail_init,
    .update = rail_update,
    .draw_back = rail_draw_back,
    .draw_boss = rail_draw_boss,
    .draw_front = rail_draw_front,
    .shoot = rail_shoot,
    .demo_target = rail_demo_target,
    .rail = 1,
    .pickup = park_pickup,
    .interact = park_interact,
    .draw_proj = rail_draw_proj,
};
