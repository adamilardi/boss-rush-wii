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
#include "sound.h"
#include "megajaw_mesh.h"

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
    int bite_dmg, bite_need, bite_done, last_bite_pl;
    float ham_timer, gey_timer, wild;
    float soak[MAX_PLAYERS];
    /* animation only */
    float globe_rot, fin_sink, yaw, depth;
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

static SharkPose shark_pose(void) {
    return (SharkPose){J.bx,J.by,520 / J.scale,J.dir,J.cs,J.sn,
        cosf(J.yaw),sinf(J.yaw),J.open,J.t * (13 + 6*J.wild),
        J.state == S_DEAD ? 4 : 26 + 14*J.wild};
}

static void set_state(int s, float dur) { J.state = s; J.st = 0; J.dur = dur; }

/* ------------------------------------------------------------------ setup */

static void megajaw_init(Game *g) {
    art_load_boss(ART_BOSS_MEGAJAW);
    for (int i = 0; i < MAX_PLAYERS; i++) J.soak[i] = 0;
    for (int i = 0; i < MAX_HAMMER; i++) J.ham[i].active = 0;
    for (int i = 0; i < MAX_GEYSER; i++) J.gey[i].active = 0;
    J.t = 0; J.phase = 1; J.state = S_CIRCLE; J.st = J.dur = 0;
    J.last_bite = 0; J.combo = 0; J.roar = 0;
    J.atk_timer = 1.1f; J.ham_timer = 1.6f; J.gey_timer = 3.0f; J.wild = 0;
    J.circ_a = 3.5f; J.fin_x = 320; J.fin_y = POOL_Y + 8; J.fin_dir = 1;
    J.open = 0; J.hurt = 0; J.weak = 0; J.scale = 1; J.dir = 1;
    J.bx = 320; J.by = POOL_Y + 200; J.cs = 1; J.sn = 0;
    J.bite_done = 0;
    J.globe_rot = J.fin_sink = J.yaw = J.depth = J.vx = J.vy = 0;
    game_banner(g, "MEGAJAW: FOUNTAIN FURY", 3.0f);
}

static void plan_breach(void) {
    int ltr = rand() & 1;
    J.x0 = frand(118, 158);
    J.x1 = frand(490, 530);
    J.H = frand(230, 280);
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
    J.last_bite_pl = -1;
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
        J.bx = J.bite_x; J.by = POOL_Y+180; J.yaw = .18f; J.open = 0;
        set_state(S_BITE, BITE_T[ph] + BITE_SNAP);
    } else {
        plan_breach();
        J.last_bite = 0;
        J.combo = ph == 3 ? 1 : 0;
        set_state(S_TELE, TELE_T[ph]);
    }
    sound_play_at(J.state == S_BITE ? SFX_BITE : SFX_BREACH, J.state == S_BITE ? J.bite_x : J.x0);
    if (J.state == S_BITE) game_warn(g);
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
            int who = game_nearest_player(g, h->x, h->y, &tx, &ty);
            Proj *p = game_spawn_proj(g, h->x, h->y, tx, ty, SPOUT_SPEED[J.phase] * frand(0.9f, 1.1f), 70, 32, 1,
                                      DMG_SPOUT, 0x4FB8F0FF);
            if (p) { p->target_pl = who; p->splat = 0xBFE4FFC0; }
            sound_play_at(SFX_POP, h->x);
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
                if (!pl->joined || pl->ducking || fabsf(pl->x - ge->x) > 44) continue;
                pl->fire_cd = fmaxf(pl->fire_cd, 0.35f);
                pl->charge = 0;
                pl->charge_ready = 0;
                pl->guns.plasma = 0;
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
                sound_play_at(SFX_GEYSER, x);
                first = x;
            } else {
                do x = frand(80, 560); while (fabsf(x - first) < 140);
            }
            J.gey[slot] = (Geyser){1, x, 0};
        }
    }
}

/* A 270-degree arc around the sculpture, starting and ending on its far
 * side. Perspective projects both the warning path and the moving body. */
static void breach_path(float u, float *x, float *y, float *z) {
    float a = (1.5f*u - .25f)*M_PI;
    *z = 182*sinf(a);
    float scale = 520/(650 - *z);
    float mid = (J.x0 + J.x1)*.5f;
    float start_scale = 520/(650 + 182*.70710678f);
    float offset = (J.x1-J.x0)*.5f / (.70710678f*start_scale);
    *x = mid - scale*offset*cosf(a);
    *y = POOL_Y+50 - 4*(J.H+50)*u*(1-u);
}

static void update_pose_breach(Game *g, float dt) {
    float u = clampf(J.st / J.dur, 0, 1);
    float ox = J.bx, oy = J.by;
    breach_path(u,&J.bx,&J.by,&J.depth);
    J.vx = (J.bx - ox) / dt; J.vy = (J.by - oy) / dt;
    float nx, ny, nz;
    breach_path(u+.001f,&nx,&ny,&nz);
    float dx = nx-J.bx, dy = ny-J.by, dz = nz-J.depth;
    /* Keep the model's local +Z flank visible as it rounds each end. */
    J.dir = J.x1 > J.x0 ? 1 : -1;
    float angle = atan2f(dy, J.dir*dx);
    J.cs = cosf(angle); J.sn = sinf(angle);
    J.yaw = atan2f(dz, sqrtf(dx*dx+dy*dy));
    J.scale = 520/(650-J.depth);
    J.open = u > 0.2f && u < 0.8f ? 0.95f * sinf(M_PI * (u - 0.2f) / 0.6f) : 0;
    J.weak = u > 0.1f && u < 0.92f;
    if (rand() % 2 == 0) game_particles(g, J.bx, J.by + 10, 1, 0xFFFFFFC0, 70, 3, 400);
}

static void megajaw_update_logic(Game *g, float dt);
static void megajaw_update(Game *g, float dt) {
    megajaw_update_logic(g, dt);
    J.globe_rot += dt * (0.22f + 0.12f * J.phase + 0.25f * J.wild);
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
            J.bx = 320; J.by = POOL_Y + 40; J.dir = 1; J.scale = 1.1f; J.yaw = 0.16f; J.open = 0.5f; J.weak = 0;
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
            sound_play(SFX_ROAR);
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
            update_pose_breach(g, dt);
        }
        break;
    }
    case S_BREACH:
        update_pose_breach(g, dt);
        if (J.st >= J.dur) {
            splash(g, J.x1, POOL_Y, 36);
            game_shake(g, 7);
            J.fin_x = J.x1; J.fin_y = POOL_Y + 8;
            J.weak = 0; J.open = 0;
            set_state(S_CIRCLE, 0);
            J.atk_timer = J.combo > 0 ? 0.1f : CIRCLE_T[J.phase] * frand(0.85f, 1.15f);
        }
        break;
    case S_BITE: {
        float lineup = J.dur - BITE_SNAP;
        float u = clampf(J.st / J.dur, 0, 1);
        J.yaw = lerpf(.18f,1.28f,ease(u));
        float distance = lerpf(660,425,ease(u)) - 105*ease((J.st-lineup)/BITE_SNAP);
        J.scale = 520/distance;
        J.dir = J.bite_x < 320 ? 1 : -1;
        float ang = lerpf(-1.12f,-.12f,ease(u));
        J.cs = cosf(ang); J.sn = sinf(ang);
        J.open = J.st < lineup ? 1.15f * ease(J.st / (lineup * 0.85f)) : 1.15f * (1 - (J.st - lineup) / BITE_SNAP);
        SharkPose pose = shark_pose();
        float mx, my;
        shark_target(&pose,SHARK_MOUTH,&mx,&my);
        J.bx += J.bite_x - mx;
        J.by += J.bite_y + (1-ease(J.st/.6f))*280 - my;
        J.vx = J.vy = 0;
        J.weak = J.st > 0.3f && J.st < lineup;
        if (J.st < 0.6f && rand() % 2 == 0) game_particles(g, J.bite_x, POOL_Y, 2, 0xFFFFFFC0, 120, 4, 400);
        if (!J.bite_done && J.bite_dmg >= J.bite_need) {
            J.bite_done = 1;
            game_damage_boss(g, J.last_bite_pl, 25, J.bite_x, J.bite_y - 40);
            game_add_score(g, J.last_bite_pl, 600, J.bite_x, J.bite_y - 40, NULL);
            game_add_overdrive(g, 16.0f);
            game_popup(g, J.bite_x, J.bite_y - 70, 0x60FF60FF, "STOPPED!");
            sound_play_at(SFX_BLOCK, J.bite_x);
            splash(g, J.bite_x, J.bite_y, 30);
            game_shake(g, 8);
            game_hitstop(g, 0.1f);
            game_rumble(g, -1, 0.2f);
            J.weak = 0;
            set_state(S_RECOIL, 0.9f);
            J.atk_timer = 1.8f;
        } else if (J.st >= J.dur) {
            sound_play_at(SFX_SLAM, J.bite_x);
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

static void draw_shark(void) {
    SharkPose p = shark_pose();
    shark_mesh_draw(&p,J.hurt > 0);
    if (!J.weak) return;
    static const float radius[] = {16,22,24};
    static const u32 colors[] = {0xFFE040FF,0xFF8040FF,0xFF4040FF};
    float pulse = 1.5f + 1.5f*sinf(J.t*9);
    for (int i=0; i<SHARK_TARGET_COUNT; ++i) {
        if (i == SHARK_MOUTH && J.open <= .35f) continue;
        float x,y;
        float scale = shark_target(&p,i,&x,&y);
        if (i == SHARK_EYE) glow(x,y,18*scale,0xFF762E80);
        ring(x,y,(radius[i]+pulse)*scale,colors[i],3);
        if (i == SHARK_MOUTH) text_c(x,y-52*scale,.5f,0xFF8080FF,"x2");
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
    int id = art_frame(SPR_HAMMER_LEAP,(u-.25f)/.4f);
    float bend = 6*ease((u-.32f)/.35f);
    float ang = h->ang + .45f*(1-ease((u-.25f)/.4f));
    art_shadow(id,h->x,lerpf(POOL_Y,500,u),fmaxf(0,POOL_Y-h->y),h->sc,dir);
    spr_wave(id,h->x,h->y,h->sc,h->sc,dir,ang,WHITE,0,0,bend,.06f,J.t*18+h->phase,-10,-62);
    if (h->hurt > 0) spr_sil(id,h->x,h->y,h->sc,dir,ang,0xFFFFFFA0);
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
    art_bg(ART_BG_MEGAJAW, J.t, J.phase >= 3 ? 0xFFAAA0FF : (J.phase == 2 ? 0xBAD3E8FF : WHITE));
    float tilt = 0.32f;  /* the axis leans back a little, like the real sculpture photographed from below */
    if (J.state == S_BREACH && J.depth < 0) draw_shark();
    draw_rings(0);
    art_globe(GLOBE_X, GLOBE_Y, GLOBE_R, J.globe_rot, tilt, 0);
    art_globe(GLOBE_X, GLOBE_Y, GLOBE_R, J.globe_rot, tilt, 1);
    draw_rings(1);
    if (J.state == S_BREACH || J.state == S_BITE) {
        SharkPose pose = shark_pose();
        shark_shadow(&pose,POOL_Y+9);
    }
    draw_jets(0);
}

static void megajaw_draw_boss(Game *g) {
    if (J.state == S_TELE) { /* dark shape swelling under the water */
        float u = clampf(J.st / J.dur, 0, 1);
        ellipse(J.x0, POOL_Y + 6, 20 + 70 * u, 6 + 14 * u, 0x0A4A6AB0);
    }
    if (J.state == S_BITE) {
        float b = 0.5f + 0.5f * sinf(J.st * 12);
        disc(J.bite_x, J.bite_y, 88, col_alpha(0xFF2020FF, 0.10f + 0.16f * b));
    }
    if (J.state == S_CIRCLE || J.state == S_TELE) draw_fin(g);
    else if (J.state != S_BREACH || J.depth >= 0) draw_shark();
}

static void megajaw_draw_front(Game *g) {
    (void)g;
    draw_jets(1);
    /* geysers */
    for (int i = 0; i < MAX_GEYSER; i++) {
        Geyser *ge = &J.gey[i];
        if (!ge->active) continue;
        float blink = 0.35f + 0.35f * (0.5f + 0.5f * sinf(ge->t * 12));
        if (ge->t < 1.3f) {
            float gu = clampf(ge->t / 1.3f, 0, 1);
            u32 gc = gu > 0.75f ? 0xFF3030FF : 0xFFE848FF;
            rect(ge->x - 44, 0, 88, SCREEN_H, col_alpha(0xFF3030FF, blink * 0.35f));
            rect_outline(ge->x - 44, 0, 88, SCREEN_H, col_alpha(gc, blink), 3);
            ellipse(ge->x, POOL_Y + 10, 44 + 6 * sinf(J.t * 20), 11, col_alpha(0xFFFFFFFF, 0.6f));
            bar(ge->x - 32, POOL_Y + 22, 64, 7, gu, gc, 0x182038FF);
            text_c(ge->x, 95, 0.65f, WHITE, "MOVE AIM");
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
        float blink = 0.4f + 0.5f * (0.5f + 0.5f * sinf(J.st * 12));
        for (int k = 1; k < 18; k++) {
            float u = k / 18.0f;
            float x,y,z;
            breach_path(u,&x,&y,&z);
            disc(x, y, 4 + 2 * sinf(J.t * 8 + k), col_alpha(0xFF3030FF, blink));
        }
        ring(J.x1, POOL_Y + 6, 34, col_alpha(0xFF3030FF, blink), 3);
        ring(J.x0, POOL_Y + 6, 28 + 10 * u0, col_alpha(0xFFFFFFFF, blink), 3);
        text_c(J.x0, POOL_Y - 70, 1.4f, col_alpha(0xFFFF40FF, 0.4f + blink), "!");
    }
    if (J.state == S_BITE) {
        float lineup = J.dur - BITE_SNAP, u = clampf(J.st / lineup, 0, 1);
        float blink = 0.45f + 0.35f * u + 0.3f * sinf(J.st * (10 + 20 * u));
        ring(J.bite_x, J.bite_y, 88, col_alpha(0xFF2020FF, blink), 5);
        ring(J.bite_x, J.bite_y, 88 * (1 - u) + 14, col_alpha(u > 0.8f ? 0xFF4030FF : 0xFFE040FF, 0.9f), 3);
        float f = clampf(J.bite_dmg / (float)J.bite_need, 0, 1);
        float prompt_y=fminf(J.bite_y+100,380);
        text_c(clampf(J.bite_x, 145, 495), prompt_y, 0.7f, 0xFFE040FF,
               J.st >= lineup ? "SNAP!" : (J.weak ? "SHOOT WEAK SPOTS!" : "BITE INCOMING!"));
        bar(J.bite_x - 60, prompt_y + 26, 120, 10, f, 0x60FF60FF, 0x400000FF);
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
            sound_play_at(SFX_POP, h->x);
            game_damage_boss(g, player, HAM_KILL_DMG, h->x, h->y - 20);
            game_add_score(g, player, 250, h->x, h->y - 20, NULL);
            game_add_overdrive(g, 6.0f);
            game_popup(g, h->x, h->y - 40, 0x60FF60FF, "SPLASH!");
            splash(g, h->x, h->y, 16);
            game_spark(g, h->x, h->y, 44);
            game_rumble(g, player, 0.1f);
            h->active = 0;
        }
        result = HIT_SIDE_TARGET;
        if (r < 20) return result;
    }
    if (J.weak && (J.state == S_BREACH || J.state == S_BITE)) {
        SharkPose p = shark_pose();
        float ex,ey,gx,gy,mx,my;
        float es = shark_target(&p,SHARK_EYE,&ex,&ey);
        float gs = shark_target(&p,SHARK_GILLS,&gx,&gy);
        float ms = shark_target(&p,SHARK_MOUTH,&mx,&my);
        int hit_m = (J.open > 0.35f && near(mx, my, x, y, 26 * ms + r));
        int hit_e = near(ex, ey, x, y, 23 * es + r);
        int hit_g = near(gx, gy, x, y, 22 * gs + r);
        if (hit_m || hit_e || hit_g) {
            /* Score single highest-value weak spot reached so wide blasts don't triple-dip */
            int dmg = hit_m ? MOUTH_DMG * power : hit_e ? EYE_DMG * power : GILL_DMG * power;
            float wx = hit_m ? mx : hit_e ? ex : gx;
            float wy = hit_m ? my : hit_e ? ey : gy;
            if (hit_m) {
                game_popup(g, mx, my - 30, 0xFF8080FF, "MOUTH BONUS!");
                game_add_overdrive(g, 2.5f);
                if (power >= 2) sound_play_at(SFX_HEADSHOT, mx);
            }
            game_damage_boss(g, player, dmg, wx, wy);
            J.hurt = 0.1f;
            if (J.state == S_BITE) { J.bite_dmg += dmg; J.last_bite_pl = player; }
            game_particles(g, wx, wy, 8, 0xFF6060FF, 160, 4, 100);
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
        SharkPose p = shark_pose();
        float tx,ty;
        int target = SHARK_EYE;
        if (J.open > .35f) target = which % 2 ? SHARK_GILLS : SHARK_MOUTH;
        shark_target(&p,target,&tx,&ty);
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
    .base_hp = 310,
    .hp_per_extra_player = 150,
    .init = megajaw_init,
    .update = megajaw_update,
    .draw_back = megajaw_draw_back,
    .draw_boss = megajaw_draw_boss,
    .draw_front = megajaw_draw_front,
    .shoot = megajaw_shoot,
    .demo_target = megajaw_demo_target,
};
