/* MEGAJAW: FOUNTAIN FURY - a giant great white at the Unisphere in
 * Flushing Meadows-Corona Park, Queens.
 *
 * Megajaw circles in the fountain pool (only the fin shows, and it can't be
 * hit), then BREACHES in a telegraphed leap across the screen. While it is in
 * the air its EYE and GILLS are weak points, and the MOUTH does extra damage
 * while it is open. Now and then it lines up a BITE LUNGE: a big red circle
 * marks the spot and the jaws open. Land enough damage (the STOP IT meter)
 * before the jaws snap or the bite costs the team HP.
 *
 * HAMMERHEAD minions leap over the crowd barriers in arcs; shoot them in
 * mid-air. Some spit waterspouts at the screen that can be popped (like the
 * Kraken's ink); a spout that lands splashes water over part of the screen.
 *
 * Phases by remaining HP: 1 (>60%), 2 FRENZY (<=60%: more leaps, more
 * hammerheads), 3 FEEDING FRENZY (<=25%: double breaches, and the fountain
 * erupts in telegraphed geysers that soak any crosshair standing in them so
 * it can't shoot for a moment - move out of the way).
 */
#include <math.h>
#include <stdlib.h>
#include "game.h"

#define POOL_Y 392.0f
#define POOL_RX 292.0f
#define POOL_RY 44.0f
/* the spinning Unisphere sits on the painted pedestal in bg_megajaw */
#define GLOBE_X 331.0f
#define GLOBE_Y 190.0f
#define GLOBE_R 136.0f
#define MAX_HAMMER 6
#define MAX_GEYSER 3
#define BITE_SNAP 0.15f

enum { S_CIRCLE, S_TELE, S_BREACH, S_BITE, S_RECOIL, S_DEAD };

typedef struct { float x, y, c, s, sc, dir; } Pose;

typedef struct {
    int active, hp, spitter, spat;
    float t, dur;
    float x0, y0, x1, y1, H, spit_u;
    float x, y, vx, vy, sc, ang, hurt, phase;
} Hammer;

typedef struct { int active; float x, t; } Geyser;

static struct {
    float t;
    int phase, state, last_bite, combo;
    float st, dur, atk_timer, roar;
    float circ_a, fin_x, fin_y, fin_dir;
    float x0, x1, H;                     /* planned breach path */
    float bx, by, cs, sn, scale, dir, vx, vy;
    float open, hurt;
    int weak;
    float bite_x, bite_y;
    int bite_dmg, bite_need, bite_done;
    float ham_timer, gey_timer, wild;
    float soak[MAX_PLAYERS];
    /* animation only */
    float globe_rot, hx[3], hy[3], ha[3], squash, fin_sink;
    Hammer ham[MAX_HAMMER];
    Geyser gey[MAX_GEYSER];
} J;

/* per-phase tuning (index 0 unused) */
static const float CIRCLE_T[4] = {0, 2.2f, 1.6f, 1.2f};
static const float TELE_T[4] = {0, 1.2f, 1.0f, 0.9f};
static const float BREACH_T[4] = {0, 1.8f, 1.65f, 1.5f};
static const float BITE_T[4] = {0, 2.2f, 1.9f, 1.7f};
static const float P_BITE[4] = {0, 0.40f, 0.45f, 0.50f};
static const float HAM_EVERY[4] = {0, 2.2f, 1.4f, 1.1f};
static const int HAM_CAP[4] = {0, 3, 4, 5};
static const float SPIT_P[4] = {0, 0.45f, 0.65f, 0.70f};
static const float SPOUT_SPEED[4] = {0, 0.55f, 0.62f, 0.70f};

#define DMG_BITE 24
#define DMG_SPOUT 5
#define DMG_LAND 4
#define EYE_DMG 5
#define GILL_DMG 4
#define MOUTH_DMG 8
#define HAM_KILL_DMG 10
#define BITE_NEED_BASE 30
#define BITE_NEED_PER_PLAYER 16

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }

static void pose_pt(const Pose *p, float lx, float ly, float *ox, float *oy) {
    *ox = p->x + p->dir * p->sc * (lx * p->c - ly * p->s);
    *oy = p->y + p->sc * (lx * p->s + ly * p->c);
}

static Pose shark_pose(void) { return (Pose){J.bx, J.by, J.cs, J.sn, J.scale, J.dir}; }

static void set_state(int s, float dur) { J.state = s; J.st = 0; J.dur = dur; }

/* local-space positions of the weak points (head points toward +x) */
/* matched to the painted shark sprite (tools/process_art.py prints the mapping) */
#define EYE_LX 64.0f
#define EYE_LY -10.0f
#define GILL_LX 15.0f
#define GILL_LY 3.0f
static void jaw_points(float open, float *cx, float *cy, float *ux, float *uy, float *lx, float *ly) {
    *cx = 26; *cy = 18; *ux = 100; *uy = 10;
    float vx = *ux - *cx, vy = *uy - *cy, c = cosf(open), s = sinf(open);
    *lx = *cx + vx * c - vy * s;
    *ly = *cy + vx * s + vy * c;
}

/* ------------------------------------------------------------------ setup */

static void megajaw_init(Game *g) {
    art_load_boss(ART_BOSS_MEGAJAW);
    for (int i = 0; i < MAX_PLAYERS; i++) J.soak[i] = 0;
    for (int i = 0; i < MAX_HAMMER; i++) J.ham[i].active = 0;
    for (int i = 0; i < MAX_GEYSER; i++) J.gey[i].active = 0;
    J.t = 0; J.phase = 1; J.state = S_CIRCLE; J.st = J.dur = 0;
    J.last_bite = 0; J.combo = 0; J.roar = 0;
    J.atk_timer = 4.2f; J.ham_timer = 5.0f; J.gey_timer = 3.0f; J.wild = 0;
    J.circ_a = 3.5f; J.fin_x = 320; J.fin_y = POOL_Y + 8; J.fin_dir = 1;
    J.open = 0; J.hurt = 0; J.weak = 0; J.scale = 1; J.dir = 1;
    J.bx = 320; J.by = POOL_Y + 200; J.cs = 1; J.sn = 0;
    J.bite_done = 0;
    J.globe_rot = 0; J.squash = 0; J.fin_sink = 0;
    for (int k = 0; k < 3; k++) { J.hx[k] = J.bx; J.hy[k] = J.by; J.ha[k] = 0; }
    game_banner(g, "MEGAJAW: FOUNTAIN FURY", 3.0f);
}

static void plan_breach(void) {
    int ltr = rand() & 1;
    if (rand() % 4 == 0) { /* short hop */
        J.x0 = frand(120, 300);
        J.x1 = J.x0 + frand(150, 230);
        J.H = frand(190, 230);
    } else {
        J.x0 = frand(50, 170);
        J.x1 = frand(470, 590);
        J.H = frand(230, 290);
    }
    if (!ltr) { float t = J.x0; J.x0 = J.x1; J.x1 = t; }
}

static void plan_bite(Game *g) {
    float px, py;
    int who = game_nearest_player(g, 320, 240, &px, &py);
    if (who < 0 || rand() % 3 == 0) { px = frand(150, 490); py = frand(190, 300); }
    J.bite_x = clampf(px + frand(-50, 50), 130, 510);
    J.bite_y = clampf(py, 190, 310);
    J.bite_dmg = 0;
    J.bite_need = BITE_NEED_BASE + BITE_NEED_PER_PLAYER * (nplayers(g) - 1);
    J.bite_done = 0;
}

static void begin_attack(Game *g) {
    int ph = J.phase;
    if (J.combo > 0) {
        J.combo--;
        plan_breach();
        set_state(S_TELE, 0.65f);
    } else if (!J.last_bite && (rand() % 1000) / 1000.0f < P_BITE[ph]) {
        plan_bite(g);
        J.last_bite = 1;
        set_state(S_BITE, BITE_T[ph] + BITE_SNAP);
        game_banner(g, "STOP THE BITE!", 1.3f);
    } else {
        plan_breach();
        J.last_bite = 0;
        J.combo = ph == 3 ? 1 : 0;
        set_state(S_TELE, TELE_T[ph]);
    }
}

static void splash(Game *g, float x, float y, int n) {
    game_particles(g, x, y, n / 2, 0xE8F8FFFF, 300, 6, 520);
    game_spray(g, x, y, n, WHITE, 420 + n * 6, 40, PK_DROP);
    game_fx(g, SPR_SPLASH, x, y + 8, 40 + n * 2.2f, 0.45f);
}

/* ----------------------------------------------------------------- update */

static void update_hammers(Game *g, float dt) {
    int fighting = g->state == ST_FIGHT && !g->boss_dead;
    for (int i = 0; i < MAX_HAMMER; i++) {
        Hammer *h = &J.ham[i];
        if (!h->active) continue;
        if (g->boss_dead) { h->active = 0; game_particles(g, h->x, h->y, 10, 0xE8F8FFFF, 200, 5, 300); continue; }
        h->t += dt;
        if (h->hurt > 0) h->hurt -= dt;
        float u = h->t / h->dur;
        if (u >= 1) {
            h->active = 0;
            if (fighting) {
                game_damage_team(g, DMG_LAND, h->x1, 430);
                splash(g, h->x1, 440, 12);
            }
            continue;
        }
        float ox = h->x, oy = h->y;
        h->x = lerpf(h->x0, h->x1, u);
        h->y = lerpf(h->y0, h->y1, u) - 4 * h->H * u * (1 - u);
        h->sc = lerpf(0.55f, 1.15f, u);
        h->vx = (h->x - ox) / dt; h->vy = (h->y - oy) / dt;
        float dydu = (h->y1 - h->y0) - 4 * h->H * (1 - 2 * u), dxdu = h->x1 - h->x0;
        h->ang = atan2f(dydu, fabsf(dxdu) + 0.01f);
        if (h->spitter && !h->spat && u >= h->spit_u && fighting) {
            h->spat = 1;
            float tx = frand(110, 530), ty = frand(260, 420);
            Proj *p = game_spawn_proj(g, h->x, h->y, tx, ty, SPOUT_SPEED[J.phase] * frand(0.9f, 1.1f), 70, 32, 1,
                                      DMG_SPOUT, 0x4FB8F0FF);
            if (p) p->splat = 0xBFE4FFC0;
            game_particles(g, h->x, h->y, 8, 0xBFE4FFFF, 140, 4, 100);
        }
    }
    if (!fighting) return;
    J.ham_timer -= dt;
    if (J.ham_timer <= 0) {
        int count = 0, slot = -1;
        for (int i = 0; i < MAX_HAMMER; i++) { if (J.ham[i].active) count++; else if (slot < 0) slot = i; }
        J.ham_timer = HAM_EVERY[J.phase] * frand(0.8f, 1.2f);
        if (count < HAM_CAP[J.phase] && slot >= 0) {
            Hammer *h = &J.ham[slot];
            *h = (Hammer){0};
            h->active = 1;
            h->hp = 2;
            h->x0 = frand(90, 550);
            h->y0 = POOL_Y + 6;
            h->x1 = clampf(h->x0 + frand(-210, 210), 50, 590);
            h->y1 = 500;
            h->H = frand(200, 270);
            h->dur = frand(2.0f, 2.3f);
            h->spitter = (rand() % 1000) / 1000.0f < SPIT_P[J.phase];
            h->spit_u = frand(0.30f, 0.42f);
            h->x = h->x0; h->y = h->y0; h->sc = 0.55f;
            h->phase = frand(0, 6);
            splash(g, h->x0, POOL_Y + 4, 8);
        }
    }
}

static void update_geysers(Game *g, float dt) {
    int fighting = g->state == ST_FIGHT && !g->boss_dead;
    for (int i = 0; i < MAX_PLAYERS; i++) if (J.soak[i] > 0) J.soak[i] -= dt;
    for (int i = 0; i < MAX_GEYSER; i++) {
        Geyser *ge = &J.gey[i];
        if (!ge->active) continue;
        ge->t += dt;
        if (g->boss_dead || ge->t > 2.3f) { ge->active = 0; continue; }
        if (ge->t > 1.3f && fighting) { /* erupting */
            for (int p = 0; p < MAX_PLAYERS; p++) {
                Player *pl = &g->pl[p];
                if (!pl->joined || fabsf(pl->x - ge->x) > 44) continue;
                pl->fire_cd = fmaxf(pl->fire_cd, 0.35f);
                pl->charge = 0;
                if (J.soak[p] <= 0) {
                    game_popup(g, pl->x, pl->y - 30, 0x80D8FFFF, "SOAKED!");
                    pl->rumble_t = 0.25f;
                    game_particles(g, pl->x, pl->y, 14, 0xBFE4FFFF, 200, 5, 300);
                }
                J.soak[p] = 0.4f;
            }
        }
    }
    if (!fighting || J.phase < 3) return;
    J.gey_timer -= dt;
    if (J.gey_timer <= 0) {
        J.gey_timer = 4.4f * frand(0.85f, 1.15f);
        float first = -1;
        for (int k = 0; k < 2; k++) {
            int slot = -1;
            for (int i = 0; i < MAX_GEYSER; i++) if (!J.gey[i].active) { slot = i; break; }
            if (slot < 0) break;
            float x;
            if (k == 0) {
                int p = rand() % MAX_PLAYERS, tries = 8;
                while (!g->pl[p].joined && tries--) p = rand() % MAX_PLAYERS;
                x = g->pl[p].joined ? clampf(g->pl[p].x + frand(-30, 30), 70, 570) : frand(100, 540);
                first = x;
            } else {
                do x = frand(80, 560); while (fabsf(x - first) < 140);
            }
            J.gey[slot] = (Geyser){1, x, 0};
        }
    }
}

static void update_pose_breach(Game *g, float dt) {
    float u = clampf(J.st / J.dur, 0, 1);
    float ox = J.bx, oy = J.by;
    float Y0 = POOL_Y + 50, Hh = J.H + 50;
    J.bx = lerpf(J.x0, J.x1, u);
    J.by = Y0 - 4 * Hh * u * (1 - u);
    J.vx = (J.bx - ox) / dt; J.vy = (J.by - oy) / dt;
    float dydu = -4 * Hh * (1 - 2 * u), dxdu = J.x1 - J.x0;
    float ang = atan2f(dydu, fabsf(dxdu));
    J.cs = cosf(ang); J.sn = sinf(ang);
    J.dir = dxdu >= 0 ? 1 : -1;
    J.scale = 1.05f;
    J.open = u > 0.2f && u < 0.8f ? 0.95f * sinf(M_PI * (u - 0.2f) / 0.6f) : 0;
    J.weak = u > 0.1f && u < 0.92f;
    if (rand() % 2 == 0) game_particles(g, J.bx, J.by + 10, 1, 0xFFFFFFC0, 70, 3, 400);
}

static void megajaw_update_logic(Game *g, float dt);
static void megajaw_update(Game *g, float dt) {
    float ox = J.bx, oy = J.by, oa = atan2f(J.sn, J.cs);
    megajaw_update_logic(g, dt);
    /* animation only: globe spin (eases faster with the frenzy), breach trail, squash recovery */
    J.globe_rot += dt * (0.22f + 0.12f * J.phase + 0.25f * J.wild);
    J.hx[2] = J.hx[1]; J.hy[2] = J.hy[1]; J.ha[2] = J.ha[1];
    J.hx[1] = J.hx[0]; J.hy[1] = J.hy[0]; J.ha[1] = J.ha[0];
    J.hx[0] = ox; J.hy[0] = oy; J.ha[0] = oa;
    J.squash = lerpf(J.squash, 0, clampf(dt * 6, 0, 1));
    J.fin_sink = lerpf(J.fin_sink, J.state == S_TELE ? 1.0f : 0.0f, clampf(dt * 4, 0, 1));
}

static void megajaw_update_logic(Game *g, float dt) {
    J.t += dt;
    if (J.hurt > 0) J.hurt -= dt;
    if (J.roar > 0) J.roar -= dt;
    J.wild = lerpf(J.wild, J.phase >= 3 && !g->boss_dead ? 1.0f : 0.0f, dt * 2);
    int fighting = g->state == ST_FIGHT && !g->boss_dead;

    if (g->boss_dead) {
        if (J.state != S_DEAD) {
            set_state(S_DEAD, 0);
            splash(g, J.bx, clampf(J.by, 100, POOL_Y), 40);
            J.bx = 320; J.by = POOL_Y + 40; J.dir = 1; J.scale = 1.1f; J.open = 0.5f; J.weak = 0;
        }
        J.st += dt;
        J.by = lerpf(J.by, POOL_Y - 6 + sinf(J.t * 2) * 4, dt * 3);
        float a = 3.14159f + 0.12f * sinf(J.t * 1.7f);
        J.cs = cosf(a); J.sn = sinf(a);
        update_hammers(g, dt);
        update_geysers(g, dt);
        return;
    }

    if (fighting) {
        int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
        if (phase != J.phase) {
            J.phase = phase;
            J.roar = 1.5f;
            game_shake(g, 12);
            game_hitstop(g, 0.1f);
            game_rumble(g, -1, 0.35f);
            game_banner(g, phase == 2 ? "FRENZY!" : "FEEDING FRENZY!", 2.2f);
        }
    }

    J.st += dt;
    switch (J.state) {
    case S_CIRCLE:
    case S_TELE: {
        J.weak = 0;
        float speed = 0.9f + 0.25f * J.phase;
        J.circ_a += dt * speed;
        float tx = 320 + 235 * cosf(J.circ_a), ty = POOL_Y + 4 + 22 * sinf(J.circ_a);
        if (J.state == S_TELE) { tx = J.x0; ty = POOL_Y + 8; }
        float ox = J.fin_x;
        J.fin_x = lerpf(J.fin_x, tx, clampf(dt * (J.state == S_TELE ? 5 : 6), 0, 1));
        J.fin_y = lerpf(J.fin_y, ty, clampf(dt * 6, 0, 1));
        if (fabsf(J.fin_x - ox) > 0.05f) J.fin_dir = J.fin_x > ox ? 1 : -1;
        if (J.state == S_CIRCLE) {
            if (fighting && J.roar <= 0) {
                J.atk_timer -= dt;
                if (J.atk_timer <= 0) begin_attack(g);
            }
        } else if (J.st >= J.dur) {
            set_state(S_BREACH, BREACH_T[J.phase]);
            J.bx = J.x0; J.by = POOL_Y + 50;
            splash(g, J.x0, POOL_Y, 30);
            game_shake(g, 5);
            J.squash = -1; /* bursts out stretched */
            update_pose_breach(g, dt);
        }
        break;
    }
    case S_BREACH:
        update_pose_breach(g, dt);
        if (J.st >= J.dur) {
            splash(g, J.x1, POOL_Y, 36);
            game_shake(g, 7);
            J.squash = 1;
            J.fin_x = J.x1; J.fin_y = POOL_Y + 8;
            J.weak = 0; J.open = 0;
            set_state(S_CIRCLE, 0);
            J.atk_timer = J.combo > 0 ? 0.1f : CIRCLE_T[J.phase] * frand(0.85f, 1.15f);
        }
        break;
    case S_BITE: {
        float lineup = J.dur - BITE_SNAP;
        float u = clampf(J.st / J.dur, 0, 1);
        J.scale = lerpf(1.1f, 1.7f, ease(u));
        J.dir = J.bite_x < 320 ? 1 : -1;
        float ang = -1.2f;
        J.cs = cosf(ang); J.sn = sinf(ang);
        float rise = (1 - ease(J.st / 0.6f)) * 280;
        float hx = J.bite_x, hy = J.bite_y + rise;
        J.bx = hx - J.dir * J.scale * 70 * J.cs;
        J.by = hy - J.scale * 70 * J.sn;
        J.open = J.st < lineup ? 1.15f * ease(J.st / (lineup * 0.85f)) : 1.15f * (1 - (J.st - lineup) / BITE_SNAP);
        J.weak = J.st > 0.3f && J.st < lineup;
        if (J.st < 0.6f && rand() % 2 == 0) game_particles(g, J.bite_x, POOL_Y, 2, 0xFFFFFFC0, 120, 4, 400);
        if (!J.bite_done && J.bite_dmg >= J.bite_need) {
            J.bite_done = 1;
            game_damage_boss(g, -1, 25, J.bite_x, J.bite_y - 40);
            game_popup(g, J.bite_x, J.bite_y - 70, 0x60FF60FF, "STOPPED!");
            splash(g, J.bite_x, J.bite_y, 30);
            game_shake(g, 8);
            game_hitstop(g, 0.1f);
            game_rumble(g, -1, 0.2f);
            J.squash = 1;
            J.weak = 0;
            set_state(S_RECOIL, 0.9f);
            J.atk_timer = 1.8f;
        } else if (J.st >= J.dur) {
            game_damage_team(g, DMG_BITE, J.bite_x, J.bite_y);
            game_popup(g, J.bite_x, J.bite_y - 60, 0xFF6060FF, "CHOMP!");
            game_shake(g, 18);
            game_hitstop(g, 0.08f);
            splash(g, J.bite_x, J.bite_y, 30);
            J.weak = 0; J.open = 0;
            set_state(S_RECOIL, 1.0f);
            J.atk_timer = 1.6f;
        }
        break;
    }
    case S_RECOIL:
        J.weak = 0;
        J.open = lerpf(J.open, 0, dt * 8);
        J.by += (200 + 700 * J.st) * dt;
        if (J.st >= J.dur) {
            J.fin_x = J.bite_x; J.fin_y = POOL_Y + 8;
            set_state(S_CIRCLE, 0);
        }
        break;
    case S_DEAD: break;
    }
    update_hammers(g, dt);
    update_geysers(g, dt);
}

/* ------------------------------------------------------------------- draw */

/* Frames: closed / open / bite (jaws at full gape) / thrash (curled, after a
 * stopped bite and when beaten). The tail wiggles by mesh bending (cutout-style),
 * faster when wild; breaches stretch out of the water and squash on re-entry. */
static void draw_shark(Game *g) {
    Pose p = shark_pose();
    float ang = atan2f(p.s, p.c);
    int thrash = J.state == S_RECOIL && J.bite_done;
    int id = thrash ? SPR_SHARK_THRASH : (J.open > 0.9f && J.state == S_BITE ? SPR_SHARK_BITE : (J.open > 0.3f ? SPR_SHARK_OPEN : SPR_SHARK));
    float sq = J.squash, sx = p.sc * (1 - 0.1f * sq), sy = p.sc * (1 + 0.1f * sq);
    float lineup = J.dur - BITE_SNAP;
    float rx = 0, ry = 0;
    if (J.state == S_BITE && J.st > lineup - 0.35f && J.st < lineup) { /* anticipation: trembles before the snap */
        rx = sinf(J.t * 70) * 3; ry = cosf(J.t * 63) * 2;
    }
    if (J.state == S_BITE && J.st >= lineup) { sx *= 1.12f; sy *= 1.12f; } /* the lunge */
    u32 col = J.state == S_BITE ? 0xFFE8E8FF : WHITE;
    if (thrash) {
        float a = ang + sinf(J.st * 16) * 0.35f;
        spr(id, p.x, p.y, p.sc, p.dir, a, col);
    } else {
        if (J.state == S_BREACH) /* smear: faint ghosts along the arc */
            for (int k = 2; k >= 1; k--)
                spr_wave(id, J.hx[k], J.hy[k], sx, sy, p.dir, J.ha[k], col_alpha(0xD8F0FFFF, 0.22f - k * 0.06f), 1, 0, 0, 0, 0, 0, 0);
        float amp = (J.state == S_DEAD ? 3 : 7) + 6 * J.wild, spd = J.state == S_DEAD ? 4 : 13 + 6 * J.wild;
        spr_wave(id, p.x + rx, p.y + ry, sx, sy, p.dir, ang, col, 0, 0, amp, 0.035f, J.t * spd, -30, -165);
        if (J.hurt > 0) spr_wave(id, p.x + rx, p.y + ry, sx, sy, p.dir, ang, 0xFFFFFF90, 1, 0, amp, 0.035f, J.t * spd, -30, -165);
    }
    int weak = J.weak;
    float cx, cy, ux, uy, lx, ly;
    jaw_points(J.open, &cx, &cy, &ux, &uy, &lx, &ly);
    float ex, ey;
    pose_pt(&p, EYE_LX, EYE_LY, &ex, &ey);
    if (J.state == S_BITE) disc(ex, ey, 4 * p.sc, 0xE02020C0);
    float pulse = 0.5f + 0.5f * sinf(J.t * 9);
    if (weak) {
        ring(ex, ey, (16 + pulse * 3) * p.sc, 0xFFE040FF, 3);
        float gx, gy;
        pose_pt(&p, GILL_LX, GILL_LY, &gx, &gy);
        ring(gx, gy, (22 + pulse * 3) * p.sc, 0xFF8040FF, 3);
        if (J.open > 0.35f) {
            float mx, my;
            pose_pt(&p, (cx + ux + lx) / 3, (cy + uy + ly) / 3, &mx, &my);
            ring(mx, my, (24 + pulse * 3) * p.sc, 0xFF4040FF, 3);
            text_c(mx, my - 52 * p.sc, 0.5f, 0xFF8080FF, "x2");
        }
    }
}

static void draw_fin(Game *g) {
    (void)g;
    float x = J.fin_x, y = J.fin_y + 3 * sinf(J.t * 5) + J.fin_sink * 12, d = J.fin_dir; /* bob; dives before a breach */
    float sc = (0.85f + 0.3f * ((J.fin_y - (POOL_Y - 20)) / 50.0f)) * (1 - 0.35f * J.fin_sink);
    ellipse(x, y + 6, 46 * sc, 9 * sc, 0x0E5A78A0);
    for (int k = 1; k <= 3; k++) { /* wake */
        float w = k * 16 * sc;
        thick_line(x - d * k * 14 * sc, y + 4, x - d * (k * 14 + 22) * sc, y + 4 - w * 0.25f, 2.5f, col_alpha(WHITE, 0.7f - 0.15f * k));
        thick_line(x - d * k * 14 * sc, y + 4, x - d * (k * 14 + 22) * sc, y + 4 + w * 0.25f, 2.5f, col_alpha(WHITE, 0.7f - 0.15f * k));
    }
    spr(SPR_FIN, x, y + 4, sc, d, 0.08f * sinf(J.t * 4), WHITE);
}

static void draw_hammer(Hammer *h) {
    float dir = (h->x1 - h->x0) >= 0 ? 1 : -1;
    float u = h->t / h->dur;
    if (u < 0.45f) { /* rising: the arched leap frame, stretched along the jump at first */
        float st = 1 + 0.25f * (1 - clampf(u / 0.2f, 0, 1));
        spr_wave(SPR_HAMMER_LEAP, h->x, h->y, h->sc / st, h->sc * st, dir, h->ang + 0.45f, WHITE, 0, 0, 0, 0, 0, 0, 0);
        if (h->hurt > 0) spr_wave(SPR_HAMMER_LEAP, h->x, h->y, h->sc / st, h->sc * st, dir, h->ang + 0.45f, 0xFFFFFFA0, 1, 0, 0, 0, 0, 0, 0);
    } else { /* falling: straight body, tail thrashing */
        spr_wave(SPR_HAMMER, h->x, h->y, h->sc * 1.12f, h->sc * 1.12f, dir, h->ang, WHITE, 0, 0, 6, 0.06f, J.t * 18 + h->phase, -10, -62);
        if (h->hurt > 0) spr_sil(SPR_HAMMER, h->x, h->y, h->sc * 1.12f, dir, h->ang, 0xFFFFFFA0);
    }
    if (h->spitter) ring(h->x, h->y - 4 * h->sc, 34 * h->sc, col_alpha(0x4FB8F0FF, 0.6f + 0.3f * sinf(J.t * 10)), 2);
}

static void jet(float x, float y, float h, float w, float t) {
    float sway = sinf(t * 2.3f + x * 0.1f) * 0.04f;
    spr_xy(SPR_JET, x, y + 3, h * (0.35f + w * 0.06f), h, sway, 0xFFFFFFE8);
}

static void draw_jets(int front) {
    /* rows of jets; the front row is short so it never hides the action */
    for (int row = 0; row < 3; row++) {
        if ((row == 2) != (front != 0)) continue;
        int n = row == 0 ? 12 : (row == 1 ? 10 : 8);
        float rowy = row == 0 ? -0.55f : (row == 1 ? 0.05f : 0.62f);
        for (int j = 0; j < n; j++) {
            float fx = (j + 0.5f) / n * 2 - 1;
            float x = 320 + fx * POOL_RX * (row == 0 ? 0.9f : 0.82f);
            float y = POOL_Y + rowy * POOL_RY * sqrtf(fmaxf(0, 1 - fx * fx * 0.7f));
            float base = (row == 2 ? 42 : 62 + 36 * sinf(j * 1.7f + row)) * (0.75f + 0.25f * sinf(J.t * 3 + j * 0.9f));
            float h = base * (1 + J.wild * 1.0f) + J.wild * (10 * sinf(J.t * 11 + j * 2.3f));
            jet(x, y, h, row == 2 ? 3.5f : 4.5f, J.t + j);
        }
    }
}

/* Unisphere orbit rings: tilted circles drawn as steel-band ribbons, split so
 * the far half goes behind the globe and the near half in front. */
static void draw_rings(int front) {
    static const float TILT[3][2] = {{0.35f, 1.20f}, {-0.55f, 1.05f}, {0.95f, 1.32f}};
    for (int r = 0; r < 3; r++) {
        float a = TILT[r][0], b = TILT[r][1], R = GLOBE_R * (r == 2 ? 1.22f : 1.3f);
        float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
        float px[40], py[40];
        int n = 0;
        for (int k = 0; k <= 48; k++) {
            float th = k / 48.0f * 6.28318f + J.globe_rot * 0.15f * (r - 1);
            float X = cosf(th) * R, Y = 0, Z = sinf(th) * R;
            float Y1 = Y * cb - Z * sb, Z1 = Y * sb + Z * cb;     /* tilt about x */
            float X2 = X * ca - Y1 * sa, Y2 = X * sa + Y1 * ca;   /* roll about z */
            int vis = (Z1 >= 0) == (front != 0);
            if (vis && n < 40) { px[n] = GLOBE_X + X2; py[n] = GLOBE_Y - Y2; n++; }
            if ((!vis || k == 48) && n > 1) { spr_ribbon(SPR_RING_BAND, px, py, n, 4.5f, front ? WHITE : 0xB8B8C0FF, 0); n = 0; }
            if (!vis) n = 0;
        }
    }
}

static void megajaw_draw_back(Game *g) {
    (void)g;
    art_bg(ART_BG_MEGAJAW, 0, J.phase >= 3 ? 0xFFE0D8FF : WHITE);
    float tilt = 0.32f;  /* the axis leans back a little, like the real sculpture photographed from below */
    draw_rings(0);
    art_globe(GLOBE_X, GLOBE_Y, GLOBE_R, J.globe_rot, tilt, 0);
    art_globe(GLOBE_X, GLOBE_Y, GLOBE_R, J.globe_rot, tilt, 1);
    draw_rings(1);
    draw_jets(0);
}

static void megajaw_draw_boss(Game *g) {
    if (J.state == S_TELE) { /* dark shape swelling under the water */
        float u = clampf(J.st / J.dur, 0, 1);
        ellipse(J.x0, POOL_Y + 6, 20 + 70 * u, 6 + 14 * u, 0x0A4A6AB0);
    }
    if (J.state == S_BITE) {
        float u = clampf(J.st / J.dur, 0, 1);
        float b = 0.5f + 0.5f * sinf(J.t * (12 + 16 * u));
        disc(J.bite_x, J.bite_y, 88, col_alpha(0xFF2020FF, 0.10f + 0.16f * b));
    }
    if (J.state == S_CIRCLE || J.state == S_TELE) draw_fin(g);
    else if (J.state == S_BREACH || J.state == S_BITE || J.state == S_RECOIL || J.state == S_DEAD) draw_shark(g);
}

static void megajaw_draw_front(Game *g) {
    draw_jets(1);
    /* geysers */
    for (int i = 0; i < MAX_GEYSER; i++) {
        Geyser *ge = &J.gey[i];
        if (!ge->active) continue;
        float blink = 0.35f + 0.35f * (sinf(J.t * (12 + ge->t * 10)) > 0);
        if (ge->t < 1.3f) {
            rect(ge->x - 40, 70, 80, POOL_Y - 70, col_alpha(0xFF3030FF, blink * 0.35f));
            rect_outline(ge->x - 40, 70, 80, POOL_Y - 70, col_alpha(0xFF3030FF, blink), 3);
            ellipse(ge->x, POOL_Y + 10, 44 + 6 * sinf(J.t * 20), 11, col_alpha(0xFFFFFFFF, 0.6f));
            text_c(ge->x, 210, 1.6f, col_alpha(0xFFFF40FF, 0.5f + blink), "!");
        } else {
            float u = (ge->t - 1.3f) / 1.0f;
            float h = POOL_Y - 55 - (u > 0.8f ? (u - 0.8f) * 5 * (POOL_Y - 55) * 0.6f : 0);
            float w = 34 * (u < 0.1f ? u * 10 : 1);
            spr_xy(SPR_JET, ge->x, POOL_Y + 10, w * 6.5f, h + 30, sinf(J.t * 9) * 0.03f, 0xFFFFFFF0);
            for (int k = 0; k < 7; k++)
                disc(ge->x + sinf(J.t * 9 + k * 1.7f) * w * 1.5f, POOL_Y - h * (0.3f + 0.1f * k) + fmodf(J.t * 80 + k * 31, 30), 5,
                     0xFFFFFFB0);
            ellipse(ge->x, POOL_Y + 10, 60, 14, 0xFFFFFFA0);
        }
    }
    for (int i = 0; i < MAX_HAMMER; i++) if (J.ham[i].active) draw_hammer(&J.ham[i]);
    /* breach telegraph: dotted flight path, landing ring */
    if (J.state == S_TELE) {
        float u0 = clampf(J.st / J.dur, 0, 1);
        float blink = 0.4f + 0.5f * (sinf(J.t * (10 + u0 * 20)) > 0);
        float Y0 = POOL_Y + 50, Hh = J.H + 50;
        for (int k = 1; k < 18; k++) {
            float u = k / 18.0f;
            float x = lerpf(J.x0, J.x1, u), y = Y0 - 4 * Hh * u * (1 - u);
            disc(x, y, 4 + 2 * sinf(J.t * 8 + k), col_alpha(0xFF3030FF, blink));
        }
        ring(J.x1, POOL_Y + 6, 34, col_alpha(0xFF3030FF, blink), 3);
        ring(J.x0, POOL_Y + 6, 28 + 10 * u0, col_alpha(0xFFFFFFFF, blink), 3);
        text_c(J.x0, POOL_Y - 70, 1.4f, col_alpha(0xFFFF40FF, 0.4f + blink), "!");
    }
    if (J.state == S_BITE) {
        float lineup = J.dur - BITE_SNAP, u = clampf(J.st / lineup, 0, 1);
        float blink = 0.5f + 0.4f * (sinf(J.t * (12 + 16 * u)) > 0);
        ring(J.bite_x, J.bite_y, 88, col_alpha(0xFF2020FF, blink), 5);
        ring(J.bite_x, J.bite_y, 88 * (1 - u) + 14, col_alpha(0xFFE040FF, 0.9f), 3);
        float f = clampf(J.bite_dmg / (float)J.bite_need, 0, 1);
        text_c(J.bite_x, J.bite_y + 100, 0.7f, 0xFFE040FF, "STOP IT!");
        bar(J.bite_x - 60, J.bite_y + 126, 120, 10, f, 0x60FF60FF, 0x400000FF);
    }
}

/* ------------------------------------------------------------------ shoot */

static int near(float ax, float ay, float bx, float by, float rr) {
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr;
}

static int megajaw_shoot(Game *g, int player, float x, float y, float r, int power) {
    int result = HIT_NONE;
    for (int i = 0; i < MAX_HAMMER; i++) { /* hammerheads first: they are in front */
        Hammer *h = &J.ham[i];
        if (!h->active) continue;
        if (!near(h->x, h->y, x, y, 34 * h->sc + 8 + r)) continue;
        h->hp -= power;
        h->hurt = 0.1f;
        game_damage_boss(g, player, 2, h->x, h->y);
        game_particles(g, h->x, h->y, 6, 0xBFE4FFFF, 140, 4, 200);
        if (h->hp <= 0) {
            game_damage_boss(g, player, HAM_KILL_DMG, h->x, h->y - 20);
            game_popup(g, h->x, h->y - 40, 0x60FF60FF, "SPLASH!");
            splash(g, h->x, h->y, 16);
            game_spark(g, h->x, h->y, 44);
            game_rumble(g, player, 0.1f);
            h->active = 0;
        }
        result = HIT_WEAK;
        if (r < 20) return result;
    }
    if (J.weak && (J.state == S_BREACH || J.state == S_BITE)) {
        Pose p = shark_pose();
        float ex, ey, gx, gy, mx, my;
        pose_pt(&p, EYE_LX, EYE_LY, &ex, &ey);
        pose_pt(&p, GILL_LX, GILL_LY, &gx, &gy);
        float cx, cy, ux, uy, lx, ly;
        jaw_points(J.open, &cx, &cy, &ux, &uy, &lx, &ly);
        pose_pt(&p, (cx + ux + lx) / 3, (cy + uy + ly) / 3, &mx, &my);
        int hit_any = 0, dmg = 0;
        float ax = x, ay = y;
        if (near(ex, ey, ax, ay, (16 + 7) * p.sc + r)) { dmg += EYE_DMG * power; hit_any = 1; }
        if (J.open > 0.35f && near(mx, my, ax, ay, 26 * p.sc + r)) { dmg += MOUTH_DMG * power; hit_any = 1; game_popup(g, mx, my - 30, 0xFF8080FF, "CHOMP x2"); }
        if (near(gx, gy, ax, ay, 22 * p.sc + r)) { dmg += GILL_DMG * power; hit_any = 1; }
        if (hit_any) {
            game_damage_boss(g, player, dmg, ax, ay);
            J.hurt = 0.1f;
            if (J.state == S_BITE) J.bite_dmg += dmg;
            game_particles(g, ax, ay, 8, 0xFF6060FF, 160, 4, 100);
            return HIT_WEAK;
        }
    }
    if (result) return result;
    if (J.state == S_CIRCLE || J.state == S_TELE) {
        if (near(J.fin_x, J.fin_y - 16, x, y, 30 + r)) return HIT_ARMOR; /* the fin can't be hurt */
    } else if (J.state == S_BREACH || J.state == S_BITE) {
        if (near(J.bx, J.by, x, y, 70 * J.scale + r)) return HIT_ARMOR;
    }
    return HIT_NONE;
}

static int in_geyser(float x) {
    for (int i = 0; i < MAX_GEYSER; i++)
        if (J.gey[i].active && fabsf(J.gey[i].x - x) < 60) return 1;
    return 0;
}

static int megajaw_demo_target(Game *g, int which, float *x, float *y) {
    if (which % 2 == 1) { /* odd players pop spouts first */
        float bz = -1;
        for (int i = 0; i < MAX_PROJ; i++)
            if (g->proj[i].active && g->proj[i].z > bz) { bz = g->proj[i].z; *x = g->proj[i].x; *y = g->proj[i].y; }
        if (bz >= 0) return 1;
    }
    if (J.weak && (J.state == S_BREACH || J.state == S_BITE)) {
        Pose p = shark_pose();
        float cx, cy, ux, uy, lx, ly, tx, ty;
        jaw_points(J.open, &cx, &cy, &ux, &uy, &lx, &ly);
        if (J.open > 0.35f && which % 2 == 0) pose_pt(&p, (cx + ux + lx) / 3, (cy + uy + ly) / 3, &tx, &ty);
        else if (which % 2 == 0 || J.open <= 0.35f) pose_pt(&p, EYE_LX, EYE_LY, &tx, &ty);
        else pose_pt(&p, GILL_LX, GILL_LY, &tx, &ty);
        if (!in_geyser(tx)) { *x = tx + J.vx * 0.12f; *y = ty + J.vy * 0.12f; return 1; }
    }
    float bu = -1;
    for (int i = 0; i < MAX_HAMMER; i++) {
        Hammer *h = &J.ham[(i + which) % MAX_HAMMER];
        if (!h->active || in_geyser(h->x)) continue;
        float u = h->t / h->dur;
        if (u > bu) { bu = u; *x = h->x + h->vx * 0.1f; *y = h->y + h->vy * 0.1f; }
    }
    return bu >= 0;
}

const BossDef BOSS_MEGAJAW = {
    .name = "MEGAJAW",
    .tagline = "Fountain Fury at the Unisphere",
    .implemented = 1,
    .base_hp = 356,
    .hp_per_extra_player = 150,
    .init = megajaw_init,
    .update = megajaw_update,
    .draw_back = megajaw_draw_back,
    .draw_boss = megajaw_draw_boss,
    .draw_front = megajaw_draw_front,
    .shoot = megajaw_shoot,
    .demo_target = megajaw_demo_target,
};
