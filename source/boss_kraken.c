/* KRAKEN ATTACK - a giant sea monster rising from a stormy ocean.
 *
 * Weak points: two eyes (big damage, close when hurt) and the glowing tip of
 * each tentacle. Tentacles telegraph slams (red column) and sweeps (red band)
 * by rearing up and flashing; shoot the tip enough during the warning to
 * BLOCK the attack. The beak spits ink blobs that fly at the screen; shoot
 * them before they splat the team.
 *
 * Phases by remaining HP: 1 (>60%), 2 ENRAGED (<=60%), 3 LAST STAND (<=25%).
 */
#include <math.h>
#include <stdlib.h>
#include "game.h"
#include "sound.h"

#define NUM_TENT 4
#define WATER_Y 345.0f
#define EYE_R 26.0f
#define TIP_R 17.0f

enum { T_IDLE, T_WINDUP, T_STRIKE, T_RECOVER, T_RETURN, T_RETREAT, T_GONE, T_RISE };
enum { ATK_SLAM, ATK_SWEEP };

typedef struct {
    int state, kind;
    float t, dur;
    float bx, by, side;
    float tx, ty;          /* current tip */
    float fx, fy;          /* lerp from */
    float gx, gy;          /* lerp goal / strike target */
    int hp, hp_max;
    float hurt;
    /* animation only (never read by gameplay) */
    float vx, vy;          /* smoothed tip velocity -> drag / follow-through */
    float hx[3], hy[3];    /* recent tip positions for the slam smear */
    float squash;          /* tip squash after an impact */
} Tentacle;

typedef struct {
    float dx, dy;
    int hp, hp_max;
    float closed, hurt;
} Eye;

static struct {
    float t, rise, sink;
    float x, y;
    int phase;
    float roar;
    float attack_timer, ink_timer, mouth;
    float lightning;
    float gape, squash, lean;    /* body squash-and-stretch / anticipation lean (animation only) */
    Eye eye[2];
    Tentacle ten[NUM_TENT];
} K;

static const float BASE_X[NUM_TENT] = {85, 195, 445, 555};

/* per-phase tuning: index 0 unused */
static const float ATTACK_EVERY[4] = {0, 3.6f, 2.9f, 2.4f};
static const float WINDUP_SECS[4] = {0, 1.7f, 1.4f, 1.2f};
static const float INK_EVERY[4] = {0, 3.0f, 3.4f, 2.8f};
static const int INK_VOLLEY[4] = {0, 1, 2, 3};
static const float INK_SPEED[4] = {0, 0.30f, 0.36f, 0.42f};
static const int TIP_HP[4] = {0, 6, 7, 8};

#define DMG_SLAM 8
#define DMG_SWEEP 10
#define DMG_INK 4

static int num_players(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }

static void tent_goal(Tentacle *t, int state, float dur, float gx, float gy) {
    t->state = state; t->t = 0; t->dur = dur;
    t->fx = t->tx; t->fy = t->ty; t->gx = gx; t->gy = gy;
}

static void idle_pos(int i, float *x, float *y) {
    Tentacle *t = &K.ten[i];
    *x = t->bx + t->side * 25 + sinf(K.t * 1.7f + i * 1.3f) * 28;
    *y = 205 + sinf(K.t * 1.1f + i * 2.1f) * 32 + (K.y - 215) * 0.6f;
}

static void kraken_init(Game *g) {
    (void)g;
    art_load_boss(ART_BOSS_KRAKEN);
    K.t = 0; K.rise = 0; K.sink = 0; K.phase = 1; K.roar = 0;
    K.gape = 0; K.attack_timer = 2.5f; K.ink_timer = 4.0f; K.mouth = 0; K.lightning = 0;
    K.x = 320; K.y = 215; K.squash = 0; K.lean = 0;
    for (int e = 0; e < 2; e++) {
        K.eye[e] = (Eye){e ? 50 : -50, 28, 14, 14, 0, 0};
    }
    for (int i = 0; i < NUM_TENT; i++) {
        Tentacle *t = &K.ten[i];
        t->bx = BASE_X[i]; t->by = WATER_Y + 18; t->side = BASE_X[i] < 320 ? -1 : 1;
        t->tx = t->bx; t->ty = t->by + 40;
        t->hp = t->hp_max = TIP_HP[1];
        t->hurt = 0; t->vx = t->vy = 0; t->squash = 0;
        for (int k = 0; k < 3; k++) { t->hx[k] = t->tx; t->hy[k] = t->ty; }
        float ix, iy;
        idle_pos(i, &ix, &iy);
        tent_goal(t, T_RISE, 1.2f + i * 0.25f, ix, iy);
    }
}

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

static void start_attack(Game *g, int i, int kind) {
    Tentacle *t = &K.ten[i];
    t->kind = kind;
    float gx;
    if (kind == ATK_SLAM) {
        /* aim near a random player's crosshair so it feels personal */
        int p = rand() % MAX_PLAYERS, tries = 8;
        while (!g->pl[p].joined && tries--) p = rand() % MAX_PLAYERS;
        gx = g->pl[p].joined ? clampf(g->pl[p].x + frand(-60, 60), 90, 550) : frand(100, 540);
    } else {
        gx = t->side < 0 ? 680 : -40; /* sweep toward the other side */
    }
    tent_goal(t, T_WINDUP, WINDUP_SECS[K.phase], t->bx - t->side * 10, 55);
    game_warn(g);
    t->gx = gx; /* stash strike target in gx; goal pos computed in update */
    t->gy = 55;
    t->fx = t->tx; t->fy = t->ty;
}

static void tentacle_blocked(Game *g, int i, int player) {
    Tentacle *t = &K.ten[i];
    sound_play_at(SFX_BLOCK, t->tx);
    int attacking = (t->state == T_WINDUP || t->state == T_STRIKE);
    game_damage_boss(g, player, attacking ? 15 : 10, t->tx, t->ty);
    game_add_score(g, player, attacking ? 400 : 250, t->tx, t->ty - 30, NULL);
    game_add_overdrive(g, attacking ? 14.0f : 8.0f);
    game_popup(g, t->tx, t->ty - 30, 0x60FF60FF, attacking ? "BLOCKED!" : "SNAP!");
    game_particles(g, t->tx, t->ty, 18, 0xC8FF50FF, 280, 6, 250);
    game_particles_k(g, t->tx, t->ty, 12, 0xF0FFB0FF, 420, 4, 200, PK_STREAK);
    game_spark(g, t->tx, t->ty, 54);
    game_hitstop(g, attacking ? 0.09f : 0.06f);
    game_rumble(g, player, 0.15f);
    K.squash = -0.6f; /* the whole kraken flinches */
    tent_goal(t, T_RETREAT, 0.7f, t->bx, t->by + 60);
}

static void anim_tentacle(Tentacle *t, float ox, float oy, float dt) {
    /* smoothed velocity drives drag on the body; history drives the smear */
    if (dt > 0) {
        t->vx = lerpf(t->vx, (t->tx - ox) / dt, clampf(dt * 10, 0, 1));
        t->vy = lerpf(t->vy, (t->ty - oy) / dt, clampf(dt * 10, 0, 1));
    }
    t->hx[2] = t->hx[1]; t->hy[2] = t->hy[1];
    t->hx[1] = t->hx[0]; t->hy[1] = t->hy[0];
    t->hx[0] = ox; t->hy[0] = oy;
    if (t->squash > 0) t->squash -= dt * 5;
}

static void update_tentacle_logic(Game *g, int i, float dt);
static void update_tentacle(Game *g, int i, float dt) {
    Tentacle *t = &K.ten[i];
    float ox = t->tx, oy = t->ty;
    update_tentacle_logic(g, i, dt);
    anim_tentacle(t, ox, oy, dt);
}

static void update_tentacle_logic(Game *g, int i, float dt) {
    Tentacle *t = &K.ten[i];
    t->t += dt;
    if (t->hurt > 0) t->hurt -= dt;
    float u = t->dur > 0 ? t->t / t->dur : 1;
    float ix, iy;
    idle_pos(i, &ix, &iy);

    if (g->boss_dead) { /* go limp and sink */
        t->tx = lerpf(t->tx, t->bx + t->side * 40, dt * 1.5f);
        t->ty = lerpf(t->ty, t->by + 140, dt * 1.2f);
        return;
    }

    switch (t->state) {
    case T_IDLE:
        t->tx = lerpf(t->tx, ix, dt * 4); t->ty = lerpf(t->ty, iy, dt * 4);
        break;
    case T_RISE:
    case T_RETURN:
        t->tx = lerpf(t->fx, ix, ease(u)); t->ty = lerpf(t->fy, iy, ease(u));
        if (u >= 1) { t->state = T_IDLE; }
        break;
    case T_WINDUP: {
        float rx = t->bx - t->side * 10, ry = 55;
        t->tx = lerpf(t->fx, rx, ease(u * 2.5f)) + sinf(K.t * 40) * 4 * u;
        t->ty = lerpf(t->fy, ry, ease(u * 2.5f));
        if (u >= 1) {
            float gx = t->gx;
            t->state = T_STRIKE; t->t = 0;
            t->fx = t->tx; t->fy = t->ty;
            if (t->kind == ATK_SLAM) { t->dur = 0.22f; t->gx = gx; t->gy = 378; }
            else { t->dur = 1.0f; t->gx = gx; t->gy = 368; }
        }
        break;
    }
    case T_STRIKE:
        if (t->kind == ATK_SLAM) {
            float e = u * u;
            t->tx = lerpf(t->fx, t->gx, e); t->ty = lerpf(t->fy, t->gy, e);
        } else {
            float startx = t->side < 0 ? -40 : 680;
            if (u < 0.15f) { /* drop down to sweep height at the edge */
                float v = u / 0.15f;
                t->tx = lerpf(t->fx, startx, v); t->ty = lerpf(t->fy, t->gy, v);
            } else {
                float v = (u - 0.15f) / 0.85f;
                t->tx = lerpf(startx, t->gx, v); t->ty = t->gy + sinf(v * 9) * 12;
            }
        }
        if (u >= 1) {
            int dmg = t->kind == ATK_SLAM ? DMG_SLAM : DMG_SWEEP;
            float sx = clampf(t->tx, 60, 580);
            sound_play_at(SFX_SLAM, sx);
            game_damage_team(g, dmg, sx, t->ty);
            game_particles(g, clampf(t->tx, 20, 620), t->ty + 10, 16, 0xBFE8FFFF, 320, 6, 500);
            game_spray(g, clampf(t->tx, 20, 620), t->ty + 10, 22, WHITE, 520, 60, PK_DROP);
            game_fx(g, SPR_SPLASH, clampf(t->tx, 40, 600), t->ty + 30, t->kind == ATK_SLAM ? 120 : 90, 0.5f);
            game_shake(g, t->kind == ATK_SLAM ? 16 : 12);
            game_hitstop(g, 0.05f);
            t->squash = 1; K.squash = 0.7f;
            tent_goal(t, T_RECOVER, 1.1f, clampf(t->tx, 40, 600), t->ty);
            t->tx = t->gx; t->ty = t->gy;
        }
        break;
    case T_RECOVER:
        t->tx = t->gx + sinf(K.t * 6) * 3; t->ty = t->gy;
        if (u >= 1) tent_goal(t, T_RETURN, 0.7f, ix, iy);
        break;
    case T_RETREAT:
        t->tx = lerpf(t->fx, t->gx, ease(u)); t->ty = lerpf(t->fy, t->gy, ease(u));
        if (u >= 1) { t->state = T_GONE; t->t = 0; t->dur = K.phase >= 3 ? 3.0f : 4.5f; }
        break;
    case T_GONE: {
        int all_shut = (K.eye[0].closed > 0 && K.eye[1].closed > 0);
        if (all_shut) t->t += dt * 0.6f; /* trim dead time when eyes are closed */
        if (u >= 1) {
            t->hp = t->hp_max = TIP_HP[K.phase];
            t->tx = t->bx; t->ty = t->by + 60;
            tent_goal(t, T_RISE, 0.9f, ix, iy);
        }
        break;
    }
    }
}

static void kraken_update(Game *g, float dt) {
    K.t += dt;
    int open = K.mouth > 0.08f || K.roar > 0 || (K.ink_timer < 0.22f && K.ink_timer > 0) || g->boss_dead;
    K.gape = clampf(K.gape + (open ? 5 : -5)*dt,0,1);
    if (K.rise < 1) K.rise = clampf(K.rise + dt / 2.5f, 0, 1);
    if (K.mouth > 0) K.mouth -= dt;
    if (K.lightning > 0) K.lightning -= dt;
    for (int e = 0; e < 2; e++) {
        Eye *ey = &K.eye[e];
        if (ey->hurt > 0) ey->hurt -= dt;
        if (ey->closed > 0) {
            ey->closed -= dt;
            if (ey->closed <= 0) ey->hp = ey->hp_max;
        }
    }
    if (g->boss_dead) {
        K.sink += dt * 0.3f;
        if (rand() % 3 == 0) game_particles(g, K.x + frand(-120, 120), WATER_Y + frand(-10, 20), 2, 0xDFF4FFFF, 120, 5, -120);
    }
    /* squash recovers with a springy overshoot; lean follows attack wind-ups */
    K.squash = lerpf(K.squash, 0, clampf(dt * 7, 0, 1));
    float lean_goal = 0;
    for (int i = 0; i < NUM_TENT; i++)
        if (K.ten[i].state == T_WINDUP) lean_goal += K.ten[i].side * 0.05f * ease(K.ten[i].t / (K.ten[i].dur * 0.6f));
    K.lean = lerpf(K.lean, lean_goal, clampf(dt * 5, 0, 1));
    float rise_off = (1 - ease(K.rise)) * 280 + K.sink * 300;
    K.y = 215 + rise_off + sinf(K.t * 1.3f) * 6;
    for (int i = 0; i < NUM_TENT; i++) update_tentacle(g, i, dt);

    if (g->state != ST_FIGHT || g->boss_dead) return;

    int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
    if (phase != K.phase) {
        K.phase = phase;
        K.roar = 1.6f;
        game_shake(g, 14);
        game_hitstop(g, 0.1f);
        game_rumble(g, -1, 0.35f);
        game_banner(g, phase == 2 ? "THE KRAKEN IS ENRAGED!" : "LAST STAND!", 2.2f);
        sound_play(SFX_ROAR);
        K.lightning = 0.4f;
        for (int e = 0; e < 2; e++) {
            int new_max = 14 + phase * 3;
            if (K.eye[e].hp_max > 0)
                K.eye[e].hp = (K.eye[e].hp * new_max + K.eye[e].hp_max - 1) / K.eye[e].hp_max;
            K.eye[e].hp_max = new_max;
            if (K.eye[e].closed > 0) { K.eye[e].closed = 0; K.eye[e].hp = K.eye[e].hp_max; }
        }
    }
    if (K.phase >= 2 && rand() % 400 == 0) K.lightning = 0.35f;
    if (K.roar > 0) { K.roar -= dt; return; }

    float speed_up = 1.0f - 0.07f * (num_players(g) - 1);
    K.attack_timer -= dt;
    if (K.attack_timer <= 0) {
        int count = (K.phase == 3 && rand() % 2 == 0) || (K.phase == 2 && rand() % 4 == 0) ? 2 : 1;
        for (int c = 0; c < count; c++) {
            int idle[NUM_TENT], n = 0;
            for (int i = 0; i < NUM_TENT; i++) if (K.ten[i].state == T_IDLE) idle[n++] = i;
            if (!n) break;
            int pick = idle[rand() % n];
            int kind = (K.phase >= 2 && rand() % 3 == 0) ? ATK_SWEEP : ATK_SLAM;
            start_attack(g, pick, kind);
        }
        K.attack_timer = ATTACK_EVERY[K.phase] * speed_up * frand(0.85f, 1.15f);
    }
    K.ink_timer -= dt;
    if (K.ink_timer <= 0) {
        K.mouth = 0.6f;
        K.squash = 0.5f; /* spit recoil */
        sound_play_at(SFX_BREACH, K.x);
        game_particles_k(g, K.x, K.y + 92, 10, 0x4A1A6AFF, 260, 5, 300, PK_STREAK);
        int n = INK_VOLLEY[K.phase] + (num_players(g) >= 3 ? 1 : 0);
        for (int k = 0; k < n; k++) {
            float tx = n == 1 ? frand(120, 520) : 90 + (460.0f / (n - 1)) * k + frand(-30, 30);
            float ty = frand(300, 430);
            int who = k == n / 2 ? game_nearest_player(g, K.x, K.y, &tx, &ty) : -1;
            Proj *p = game_spawn_proj(g, K.x + frand(-10, 10), K.y + 78, tx, ty, INK_SPEED[K.phase] * frand(0.9f, 1.1f),
                            90, 34, K.phase >= 3 ? 2 : 1, DMG_INK, 0x4A1A6AFF);
            if (p) p->target_pl = who;
        }
        K.ink_timer = INK_EVERY[K.phase] * speed_up * frand(0.85f, 1.15f);
    }
}

/* ------------------------------------------------------------------ draw */

static u32 kraken_tint(Game *g) {
    (void)g;
    static const u32 tint[4] = {0, WHITE, 0xFFB8D0FF, 0xFF9090FF};
    return tint[K.phase];
}

static void kraken_draw_back(Game *g) {
    (void)g;
    u32 tint = K.phase >= 3 ? 0xFFB0A0FF : (K.phase >= 2 ? 0xF0C8D8FF : WHITE);
    art_bg(ART_BG_KRAKEN, K.t, tint);
    if (K.lightning > 0) rect(-view_margin, 0, SCREEN_W+2*view_margin, SCREEN_H, col_alpha(0xFFFFFFFF, K.lightning * 1.6f));
}

static void draw_eye(Game *g, int e) {
    Eye *ey = &K.eye[e];
    float ex = K.x + ey->dx, ey_ = K.y + ey->dy;
    float dir = e ? -1 : 1;
    if (ey->closed > 0 || g->boss_dead) {
        float squeeze = ey->closed > 3.6f ? 1.25f - (4.0f - ey->closed) * 0.6f : 1; /* pops shut */
        spr_xy(SPR_EYE_SHUT, ex, ey_, (EYE_R + 5) * dir * squeeze, (EYE_R + 5) / squeeze, 0, kraken_tint(g));
        return;
    }
    float pulse = 0.5f + 0.5f * sinf(K.t * 6 + e);
    ring(ex, ey_, EYE_R + 9 + pulse * 3, col_alpha(0xFFE040FF, 0.35f + pulse * 0.4f), 3);
    float pop = 1 + (ey->hurt > 0 ? ey->hurt * 1.2f : 0);  /* hit: eye bulges then settles */
    spr(SPR_EYE_WHITE, ex, ey_, (EYE_R + 3) * pop, dir, 0, ey->hurt > 0 ? 0xFF9090FF : (K.phase >= 2 ? 0xFFE0C0FF : WHITE));
    float px = ex, py = ey_ + 40;
    game_nearest_player(g, ex, ey_, &px, &py);
    float dx = px - ex, dy = py - ey_, d = sqrtf(dx * dx + dy * dy) + 0.01f;
    float pr = K.phase >= 3 ? 12 : 15;
    spr(SPR_EYE_IRIS, ex + dx / d * 9, ey_ + dy / d * 9, pr, 1, 0, K.phase >= 3 ? 0xFF8060FF : WHITE);
    glow(ex+dx/d*9,ey_+dy/d*9,pr*1.6f,col_alpha(0xFFA43AFF,.26f+.18f*pulse));
    if (K.phase >= 2) { /* angry brow */
        float s = e ? -1 : 1;
        thick_line(ex - 30 * s, ey_ - 36, ex + 22 * s, ey_ - 22, 9, 0x3A1050FF);
    }
    /* centered eye HP bar (stays neat across all phases) */
    bar(ex - 22, ey_ + EYE_R + 8, 44, 5, ey->hp / (float)ey->hp_max, 0xFFE040FF, 0x200828C0);
}

/* Body scale: idle breathing + anticipation puff before an ink spit + squash
 * (positive = squashed flat, negative = stretched tall / flinch). */
static void body_scale(float *sx, float *sy) {
    float breathe = 0.018f * sinf(K.t * 2.2f);
    float puff = K.ink_timer < 0.5f && K.ink_timer > 0 && K.roar <= 0 ? 0.05f * ease((0.5f - K.ink_timer) / 0.5f) : 0;
    float sq = K.squash;
    *sx = 1 + breathe * 0.6f + puff + sq * 0.07f;
    *sy = 1 - breathe + puff * 0.6f - sq * 0.08f + (K.roar > 0 ? 0.04f : 0);
}

static void kraken_draw_boss(Game *g) {
    float x = K.x, y = K.y;
    float sx, sy;
    body_scale(&sx, &sy);
    int id = art_frame(SPR_KRAKEN_BODY,K.gape);
    art_shadow(id,x,428,K.rise*80,sx,1);
    float ang = K.lean + (g->boss_dead ? 0.12f * K.sink : 0);
    spr_xy(id, x, y, sx, sy, ang, kraken_tint(g));
    if (g->boss_hit_flash > 0) spr_sil_xy(id, x, y, sx, sy, ang, 0xFFFFFF70);
    if (K.roar > 0) spr_sil_xy(id, x, y, sx, sy, ang, col_alpha(0xFF2020FF, 0.25f + 0.25f * sinf(K.t * 30)));
    draw_eye(g, 0);
    draw_eye(g, 1);
    /* Beak ink-spit telegraph glow (shootable to cancel!) */
    if (!g->boss_dead && g->state == ST_FIGHT && K.ink_timer > 0 && K.ink_timer < 0.5f && K.roar <= 0) {
        float u = (0.5f - K.ink_timer) / 0.5f;
        glow(K.x, K.y + 78, 22 + 18 * u, 0xA848FF90);
        ring(K.x, K.y + 78, 30 - 12 * u, 0xFF80FFFF, 3);
        text_c(K.x, K.y + 42, 0.52f, 0xFFB0FFFF, "!");
    }
}

static void tentacle_point(Tentacle *t, int i, float u, float *x, float *y) {
    float cx = (t->bx + t->tx) / 2 + t->side * (50 + 25 * sinf(K.t * 1.5f + i)), cy = fminf(t->by, t->ty) - 30;
    if (t->state == T_STRIKE && t->kind == ATK_SWEEP) cy = t->ty - 60;
    float a = (1 - u) * (1 - u), b = 2 * (1 - u) * u, c = u * u;
    *x = a * t->bx + b * cx + c * t->tx;
    *y = a * t->by + b * cy + c * t->ty;
}

static int tip_visible(Tentacle *t) { return t->state != T_GONE && t->ty < SCREEN_H + 20 && t->ty < t->by + 50; }

static void draw_warning(Game *g, Tentacle *t) {
    (void)g;
    float u = t->dur > 0 ? clampf(t->t / t->dur, 0, 1) : 0;
    float blink = 0.35f + 0.45f * u + 0.25f * sinf(t->t * (10 + 18 * u));
    u32 c = col_alpha(0xFF2020FF, blink);
    if (t->kind == ATK_SLAM) {
        float cx = t->gx;
        rect(cx - 55, 300, 110, 180, col_alpha(0xFF2020FF, blink * 0.5f));
        rect_outline(cx - 55, 300, 110, 180, c, 3);
        text_c(clampf(cx, 70, 570), 360, 0.65f, WHITE, "SHOOT TIP");
    } else {
        rect(-view_margin, 375, SCREEN_W+2*view_margin, 75, col_alpha(0xFF2020FF, blink * 0.45f));
        float dir = t->side < 0 ? 1 : -1;
        for (int k = 0; k < 5; k++) {
            float ax = fmodf(k * 140 + t->t * 200 * (dir > 0 ? 1 : -1) + 1400, 700) - 30;
            thick_line(ax, 395, ax + dir * 26, 412, 6, c);
            thick_line(ax, 429, ax + dir * 26, 412, 6, c);
        }
        text_c(320, 388, 0.62f, WHITE, "SWEEP! SHOOT TIP");
    }
}

static void draw_tentacle(Game *g, int i) {
    Tentacle *t = &K.ten[i];
    if (t->state == T_GONE) return;
    int attacking = t->state == T_WINDUP || t->state == T_STRIKE;
    const int N = 18;
    float px[N + 1], py[N + 1];
    /* follow-through: the body lags behind the tip (drag against the tip's
     * velocity, strongest mid-length) plus a travelling secondary wave */
    float dvx = clampf(-t->vx * 0.06f, -60, 60), dvy = clampf(-t->vy * 0.05f, -50, 50);
    for (int s = 0; s <= N; s++) {
        float u = s / (float)N, mid = 4 * u * (1 - u);
        tentacle_point(t, i, u, &px[s], &py[s]);
        float w = sinf(K.t * 3.2f - u * 5 + i * 1.7f) * 7 * mid;
        px[s] += dvx * mid * mid + w * t->side; py[s] += dvy * mid * mid + w * 0.4f;
    }
    float hw = 34;
    if (t->state == T_STRIKE && t->kind == ATK_SLAM) /* smear: ghost tips along the swing */
        for (int k = 2; k >= 0; k--) {
            thick_line(t->hx[k], t->hy[k], k ? t->hx[k - 1] : t->tx, k ? t->hy[k - 1] : t->ty, 30 - k * 6, col_alpha(0xB040E0FF, 0.5f - k * 0.13f));
            disc(t->hx[k], t->hy[k], 18 - k * 4, col_alpha(0xC8FF50FF, 0.35f - k * 0.1f));
        }
    spr_ribbon(SPR_TENTACLE, px, py, N + 1, hw, kraken_tint(g), 0);
    if (t->state == T_WINDUP) spr_ribbon(SPR_TENTACLE, px, py, N + 1, hw, col_alpha(0xFF2020FF, 0.3f + 0.3f * sinf(K.t * 25)), 1);
    if (t->hurt > 0) spr_ribbon(SPR_TENTACLE, px, py, N + 1, hw, 0xFFFFFFA0, 1);
    /* foam where it leaves the water */
    for (int k = 0; k < 5; k++) disc(t->bx + (k - 2) * 12, t->by - 6 + sinf(K.t * 5 + k) * 3, 8, 0xE8F6FFB0);
    if (tip_visible(t) && !g->boss_dead) {
        float pulse = 0.5f + 0.5f * sinf(K.t * 8 + i);
        u32 tipc = t->state == T_RECOVER ? 0xFFFF60FF : 0xC8FF50FF;
        disc(t->tx, t->ty, TIP_R + 6 + pulse * 4, col_alpha(tipc, 0.3f));
        float sq = t->squash > 0 ? t->squash : 0, wind = t->state == T_WINDUP ? 0.12f * sinf(K.t * 18) : 0;
        spr_xy(SPR_TIP, t->tx, t->ty, (TIP_R + 2) * (1 + 0.45f * sq + wind), (TIP_R + 2) * (1 - 0.35f * sq - wind), K.t * 2 + i,
               t->state == T_RECOVER ? 0xFFFF80FF : WHITE);
        if (t->state == T_WINDUP || (t->state == T_STRIKE && t->kind == ATK_SWEEP)) {
            float tu = t->dur > 0 ? clampf(t->t / t->dur, 0, 1) : 1;
            u32 wc = tu < 0.5f ? 0xFFE848FF : tu < 0.8f ? 0xFF8830FF : 0xFF3030FF;
            ring(t->tx, t->ty, lerpf(TIP_R + 26, TIP_R + 4, tu), wc, 3);
            text_c(t->tx, t->ty - TIP_R - 30, 0.52f, wc, "SHOOT!");
        }
        if (attacking || t->hp < t->hp_max) /* tip HP */
            bar(t->tx - 22, t->ty - TIP_R - 14, 44, 5, t->hp / (float)t->hp_max, 0x80FF60FF, 0x400000FF);
        if (t->state == T_RECOVER) text_c(t->tx, t->ty - 50, 0.6f, 0xFFFF60FF, "WEAK!");
    }
}

static void kraken_draw_front(Game *g) {
    /* translucent front water so the kraken looks submerged */
    guVector v[36];
    u32 c[36];
    v[0] = (guVector){320, 480, 0}; c[0] = 0x0A2A50C0;
    v[1] = (guVector){-view_margin, 480, 0}; c[1] = 0x0A2A50C0;
    for (int k = 0; k <= 32; k++) {
        float x = -view_margin + k*(SCREEN_W+2*view_margin)/32;
        v[2 + k] = (guVector){x, WATER_Y + sinf(K.t * 2 + k * 0.7f) * 5 + sinf(K.t * 1.3f + k * 0.3f) * 4, 0};
        c[2 + k] = 0x2A60B0A0;
    }
    v[35] = (guVector){SCREEN_W+view_margin, 480, 0}; c[35] = 0x0A2A50C0;
    GRRLIB_NGoneFilled(v, c, 36);
    for (int k = 0; k <= 32; k++) disc(v[2+k].x, v[2 + k].y, 5, 0xE8F6FF90);
    if (!g->boss_dead)
        for (int i = 0; i < NUM_TENT; i++)
            if (K.ten[i].state == T_WINDUP) draw_warning(g, &K.ten[i]);
    for (int i = 0; i < NUM_TENT; i++) draw_tentacle(g, i);
}

/* ---------------------------------------------------------------- shooting */

static int kraken_shoot(Game *g, int player, float x, float y, float r, int power) {
    /* Risk-reward beak ink-spit cancel! */
    if (K.ink_timer > 0 && K.ink_timer < 0.5f && K.roar <= 0) {
        float bx = K.x, by = K.y + 78, rr = 26 + r;
        if ((bx - x) * (bx - x) + (by - y) * (by - y) < rr * rr) {
            K.ink_timer = INK_EVERY[K.phase];
            K.squash = -0.6f;
            sound_play_at(SFX_BLOCK, bx);
            game_damage_boss(g, player, 10 + 2 * power, bx, by);
            game_add_score(g, player, 400, bx, by - 26, "GAGGED!");
            game_add_overdrive(g, 12.0f);
            game_hitstop(g, 0.06f);
            game_particles(g, bx, by, 14, 0xA848FFFF, 240, 5, 200);
            return HIT_WEAK;
        }
    }
    /* Pick single closest weak point (tentacle tip or open eye) so wide blasts don't double/triple-dip */
    int best_kind = 0, best_idx = -1; /* 1=tip, 2=eye */
    float best_d2 = 1e12f;
    int hit_shut_eye = 0;
    for (int i = 0; i < NUM_TENT; i++) {
        Tentacle *t = &K.ten[i];
        if (!tip_visible(t) || t->state == T_RETREAT) continue;
        float rr = TIP_R + 8 + r;
        float d2 = (t->tx - x) * (t->tx - x) + (t->ty - y) * (t->ty - y);
        if (d2 < rr * rr && d2 < best_d2) { best_d2 = d2; best_kind = 1; best_idx = i; }
    }
    for (int e = 0; e < 2; e++) {
        Eye *ey = &K.eye[e];
        float ex = K.x + ey->dx, eyy = K.y + ey->dy, rr = EYE_R + 6 + r;
        float d2 = (ex - x) * (ex - x) + (eyy - y) * (eyy - y);
        if (d2 < rr * rr) {
            if (ey->closed > 0) { hit_shut_eye = 1; continue; }
            if (d2 < best_d2) { best_d2 = d2; best_kind = 2; best_idx = e; }
        }
    }
    if (best_kind == 1) {
        Tentacle *t = &K.ten[best_idx];
        int dmg = 2 * power * (t->state == T_RECOVER ? 2 : 1);
        game_damage_boss(g, player, dmg, t->tx, t->ty);
        t->hp -= power;
        t->hurt = 0.1f;
        if (t->hp <= 0) tentacle_blocked(g, best_idx, player);
        return HIT_WEAK;
    }
    if (best_kind == 2) {
        Eye *ey = &K.eye[best_idx];
        float ex = K.x + ey->dx, eyy = K.y + ey->dy;
        game_damage_boss(g, player, 3 * power, ex, eyy);
        ey->hp -= power;
        ey->hurt = 0.12f;
        if (ey->hp <= 0) {
            ey->closed = K.phase >= 3 ? 3.0f : 4.0f;
            sound_play_at(SFX_BLOCK, ex);
            game_damage_boss(g, player, 10, ex, eyy - 20);
            game_add_score(g, player, 350, ex, eyy - 30, NULL);
            game_add_overdrive(g, 12.0f);
            game_popup(g, ex, eyy - 50, 0xFFE040FF, "OUCH!");
            game_particles(g, ex, eyy, 16, 0xFFFFFFFF, 220, 5, 200);
            game_particles_k(g, ex, eyy, 10, 0xFFE040FF, 380, 4, 150, PK_STREAK);
            game_spark(g, ex, eyy, 60);
            game_shake(g, 6);
            game_hitstop(g, 0.1f);
            game_rumble(g, player, 0.2f);
            K.squash = -0.8f;
        }
        return HIT_WEAK;
    }
    if (hit_shut_eye) return HIT_ARMOR;
    /* armor: mantle or tentacle bodies */
    float dx = (x - K.x) / 112, dy = (y - (K.y - 25)) / 125;
    if (dx * dx + dy * dy < 1 && y < WATER_Y) return HIT_ARMOR;
    for (int i = 0; i < NUM_TENT; i++) {
        Tentacle *t = &K.ten[i];
        if (t->state == T_GONE) continue;
        for (int s = 0; s <= 8; s++) {
            float px, py;
            tentacle_point(t, i, s / 8.0f, &px, &py);
            if ((px - x) * (px - x) + (py - y) * (py - y) < 22 * 22) return HIT_ARMOR;
        }
    }
    return HIT_NONE;
}

static int kraken_demo_target(Game *g, int which, float *x, float *y) {
    /* odd players defend against ink first; everybody blocks attacks */
    if (which % 2 == 1) {
        float bz = -1;
        for (int i = 0; i < MAX_PROJ; i++)
            if (g->proj[i].active && g->proj[i].z > bz) { bz = g->proj[i].z; *x = g->proj[i].x; *y = g->proj[i].y; }
        if (bz >= 0) return 1;
    }
    for (int i = 0; i < NUM_TENT; i++) {
        Tentacle *t = &K.ten[(i + which) % NUM_TENT];
        if ((t->state == T_WINDUP || t->state == T_STRIKE || t->state == T_RECOVER) && tip_visible(t)) {
            *x = t->tx; *y = t->ty; return 1;
        }
    }
    for (int e = 0; e < 2; e++) {
        Eye *ey = &K.eye[(e + which) % 2];
        if (ey->closed <= 0) { *x = K.x + ey->dx; *y = K.y + ey->dy; return 1; }
    }
    Tentacle *t = &K.ten[which % NUM_TENT];
    if (tip_visible(t)) { *x = t->tx; *y = t->ty; return 1; }
    return 0;
}

const BossDef BOSS_KRAKEN = {
    .name = "KRAKEN ATTACK",
    .tagline = "Giant sea monster from the deep",
    .implemented = 1,
    .base_hp = 255,
    .hp_per_extra_player = 160,
    .init = kraken_init,
    .update = kraken_update,
    .draw_back = kraken_draw_back,
    .draw_boss = kraken_draw_boss,
    .draw_front = kraken_draw_front,
    .shoot = kraken_shoot,
    .demo_target = kraken_demo_target,
};
