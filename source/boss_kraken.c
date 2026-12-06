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
    K.t = 0; K.rise = 0; K.sink = 0; K.phase = 1; K.roar = 0;
    K.attack_timer = 2.5f; K.ink_timer = 4.0f; K.mouth = 0; K.lightning = 0;
    K.x = 320; K.y = 215;
    for (int e = 0; e < 2; e++) {
        K.eye[e] = (Eye){e ? 50 : -50, 28, 14, 14, 0, 0};
    }
    for (int i = 0; i < NUM_TENT; i++) {
        Tentacle *t = &K.ten[i];
        t->bx = BASE_X[i]; t->by = WATER_Y + 18; t->side = BASE_X[i] < 320 ? -1 : 1;
        t->tx = t->bx; t->ty = t->by + 40;
        t->hp = t->hp_max = TIP_HP[1];
        t->hurt = 0;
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
    t->gx = gx; /* stash strike target in gx; goal pos computed in update */
    t->gy = 55;
    t->fx = t->tx; t->fy = t->ty;
}

static void tentacle_blocked(Game *g, int i, int player) {
    Tentacle *t = &K.ten[i];
    int attacking = (t->state == T_WINDUP || t->state == T_STRIKE);
    game_damage_boss(g, player, attacking ? 15 : 10, t->tx, t->ty);
    game_popup(g, t->tx, t->ty - 30, 0x60FF60FF, attacking ? "BLOCKED!" : "SNAP!");
    game_particles(g, t->tx, t->ty, 30, 0xC8FF50FF, 280, 6, 250);
    tent_goal(t, T_RETREAT, 0.7f, t->bx, t->by + 60);
}

static void update_tentacle(Game *g, int i, float dt) {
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
            if (t->kind == ATK_SLAM) { t->dur = 0.22f; t->gx = gx; t->gy = 440; }
            else { t->dur = 1.0f; t->gx = gx; t->gy = 410; }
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
            game_damage_team(g, dmg, clampf(t->tx, 60, 580), t->ty);
            game_particles(g, clampf(t->tx, 20, 620), t->ty + 10, 30, 0xBFE8FFFF, 320, 6, 500);
            game_shake(g, t->kind == ATK_SLAM ? 16 : 12);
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
    case T_GONE:
        if (u >= 1) {
            t->hp = t->hp_max = TIP_HP[K.phase];
            t->tx = t->bx; t->ty = t->by + 60;
            tent_goal(t, T_RISE, 0.9f, ix, iy);
        }
        break;
    }
}

static void kraken_update(Game *g, float dt) {
    K.t += dt;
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
    float rise_off = (1 - ease(K.rise)) * 280 + K.sink * 300;
    K.y = 215 + rise_off + sinf(K.t * 1.3f) * 6;
    for (int i = 0; i < NUM_TENT; i++) update_tentacle(g, i, dt);

    if (g->state != ST_FIGHT || g->boss_dead) return;

    int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
    if (phase != K.phase) {
        K.phase = phase;
        K.roar = 1.6f;
        game_shake(g, 14);
        game_banner(g, phase == 2 ? "THE KRAKEN IS ENRAGED!" : "LAST STAND!", 2.2f);
        K.lightning = 0.4f;
        for (int e = 0; e < 2; e++) K.eye[e].hp_max = 14 + phase * 3;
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
        int n = INK_VOLLEY[K.phase] + (num_players(g) >= 3 ? 1 : 0);
        for (int k = 0; k < n; k++) {
            float tx = n == 1 ? frand(120, 520) : 90 + (460.0f / (n - 1)) * k + frand(-30, 30);
            game_spawn_proj(g, K.x + frand(-10, 10), K.y + 78, tx, frand(300, 430), INK_SPEED[K.phase] * frand(0.9f, 1.1f),
                            90, 34, K.phase >= 3 ? 2 : 1, DMG_INK, 0x4A1A6AFF);
        }
        K.ink_timer = INK_EVERY[K.phase] * speed_up * frand(0.85f, 1.15f);
    }
}

/* ------------------------------------------------------------------ draw */

static u32 body_color(Game *g) {
    static const u32 base[4] = {0, 0x8E3A8CFF, 0xA8335EFF, 0xB82432FF};
    u32 c = base[K.phase];
    if (g->boss_hit_flash > 0) c = col_lerp(c, WHITE, 0.45f);
    if (K.roar > 0) c = col_lerp(c, 0xFF2020FF, 0.3f + 0.3f * sinf(K.t * 30));
    return c;
}

static void kraken_draw_back(Game *g) {
    u32 skytop = K.phase >= 2 ? 0x2A0F2AFF : 0x141B45FF;
    u32 skybot = K.phase >= 3 ? 0xD0402AFF : 0xE0705AFF;
    grad_rect(0, 0, SCREEN_W, 172, skytop, skybot);
    disc(470, 160, 48, 0xFFC27AFF);
    disc(470, 160, 62, 0xFFC27A40);
    /* storm clouds */
    for (int i = 0; i < 6; i++) {
        float cx = fmodf(i * 140 + K.t * (8 + i * 2), 820) - 90;
        ellipse(cx, 40 + (i % 3) * 22, 90, 22, 0x1A1530C0);
        ellipse(cx + 40, 30 + (i % 3) * 22, 60, 18, 0x221C3CC0);
    }
    grad_rect(0, 170, SCREEN_W, SCREEN_H - 170, 0x2A6A95FF, 0x0A2036FF);
    rect(0, 168, SCREEN_W, 3, 0xFFD6A080);
    /* sun glitter + wave dashes, rows get bigger toward the viewer */
    for (int row = 0; row < 14; row++) {
        float y = 178 + row * row * 1.5f + row * 6;
        float sp = 50 + row * 10, len = 10 + row * 3;
        float off = fmodf(K.t * (12 + row * 4) + row * 37, sp);
        for (float x = -sp + off; x < SCREEN_W + sp; x += sp)
            rect(x, y, len, 2 + row / 5, row < 4 && x > 400 && x < 540 ? 0xFFD7A0A0 : 0x9CD2F050);
    }
    if (K.lightning > 0) rect(0, 0, SCREEN_W, SCREEN_H, col_alpha(0xFFFFFFFF, K.lightning * 1.6f));
}

static void draw_eye(Game *g, int e) {
    Eye *ey = &K.eye[e];
    float ex = K.x + ey->dx, ey_ = K.y + ey->dy;
    u32 body = body_color(g);
    if (ey->closed > 0) {
        disc(ex, ey_, EYE_R, col_lerp(body, BLACK, 0.25f));
        thick_line(ex - EYE_R, ey_, ex + EYE_R, ey_, 4, BLACK);
        for (int k = -1; k <= 1; k++) thick_line(ex + k * 10, ey_, ex + k * 13, ey_ + 9, 3, BLACK);
        return;
    }
    float pulse = 0.5f + 0.5f * sinf(K.t * 6 + e);
    ring(ex, ey_, EYE_R + 9 + pulse * 3, col_alpha(0xFFE040FF, 0.35f + pulse * 0.4f), 3);
    disc(ex, ey_, EYE_R + 4, BLACK);
    disc(ex, ey_, EYE_R, ey->hurt > 0 ? 0xFF8080FF : (K.phase >= 2 ? 0xFFE9C0FF : 0xFFFFF0FF));
    float px = ex, py = ey_ + 40;
    game_nearest_player(g, ex, ey_, &px, &py);
    float dx = px - ex, dy = py - ey_, d = sqrtf(dx * dx + dy * dy) + 0.01f;
    float pr = K.phase >= 3 ? 8 : 11;
    disc(ex + dx / d * 10, ey_ + dy / d * 10, pr, 0x101010FF);
    disc(ex + dx / d * 10 - 3, ey_ + dy / d * 10 - 4, 3, WHITE);
    if (K.phase >= 2) { /* angry brow */
        float s = e ? -1 : 1;
        thick_line(ex - 30 * s, ey_ - 38, ex + 22 * s, ey_ - 24, 8, col_lerp(body, BLACK, 0.5f));
    }
    /* eye HP pips */
    for (int k = 0; k < ey->hp_max; k += 2)
        rect(ex - 21 + k * 3, ey_ + EYE_R + 8, 5, 4, k < ey->hp ? 0xFFE040FF : 0x00000080);
}

static void kraken_draw_boss(Game *g) {
    u32 body = body_color(g), dark = col_lerp(body, BLACK, 0.35f), light = col_lerp(body, WHITE, 0.25f);
    float x = K.x, y = K.y;
    ellipse(x, y + 95, 150, 70, dark);            /* shoulders under water */
    ellipse(x, y - 25, 112, 125, body);           /* mantle */
    ellipse(x - 30, y - 80, 40, 50, light);       /* highlight */
    disc(x + 50, y - 90, 14, dark);
    disc(x - 60, y - 30, 10, dark);
    disc(x + 70, y - 30, 8, dark);
    disc(x + 20, y - 130, 9, dark);
    draw_eye(g, 0);
    draw_eye(g, 1);
    /* beak */
    float open = K.mouth > 0 ? 14 * sinf(clampf(K.mouth / 0.6f, 0, 1) * M_PI) : 2;
    guVector up[3] = {{x - 18, y + 68, 0}, {x + 18, y + 68, 0}, {x, y + 82 - open * 0.3f, 0}};
    guVector lo[3] = {{x - 14, y + 74 + open, 0}, {x + 14, y + 74 + open, 0}, {x, y + 96 + open, 0}};
    u32 bc[3] = {0xF0B030FF, 0xF0B030FF, 0xA06010FF};
    if (open > 4) disc(x, y + 76 + open / 2, 10 + open / 2, 0x200010FF);
    GRRLIB_NGoneFilled(up, bc, 3);
    GRRLIB_NGoneFilled(lo, bc, 3);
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
    float u = t->dur > 0 ? t->t / t->dur : 1;
    float blink = 0.35f + 0.35f * (sinf(K.t * (10 + u * 20)) > 0);
    u32 c = col_alpha(0xFF2020FF, blink);
    if (t->kind == ATK_SLAM) {
        float cx = t->gx;
        rect(cx - 55, 300, 110, 180, col_alpha(0xFF2020FF, blink * 0.5f));
        rect_outline(cx - 55, 300, 110, 180, c, 3);
        text_c(cx, 360, 1.6f, col_alpha(0xFFFF40FF, 0.5f + blink), "!");
    } else {
        rect(0, 375, SCREEN_W, 75, col_alpha(0xFF2020FF, blink * 0.45f));
        float dir = t->side < 0 ? 1 : -1;
        for (int k = 0; k < 5; k++) {
            float ax = fmodf(k * 140 + K.t * 200 * (dir > 0 ? 1 : -1) + 1400, 700) - 30;
            thick_line(ax, 395, ax + dir * 26, 412, 6, c);
            thick_line(ax, 429, ax + dir * 26, 412, 6, c);
        }
    }
}

static void draw_tentacle(Game *g, int i) {
    Tentacle *t = &K.ten[i];
    if (t->state == T_GONE) return;
    u32 body = body_color(g);
    int attacking = t->state == T_WINDUP || t->state == T_STRIKE;
    if (t->state == T_WINDUP) body = col_lerp(body, 0xFF3030FF, 0.5f + 0.5f * sinf(K.t * 25));
    if (t->hurt > 0) body = col_lerp(body, WHITE, 0.6f);
    u32 dark = col_lerp(body, BLACK, 0.3f);
    const int N = 16;
    for (int s = 0; s <= N; s++) {
        float u = s / (float)N, px, py;
        tentacle_point(t, i, u, &px, &py);
        float r = lerpf(26, 10, u);
        disc(px + 2, py + 3, r, dark);
        disc(px, py, r, body);
        if (s % 2 == 0 && s < N) disc(px - t->side * r * 0.45f, py + r * 0.3f, r * 0.32f, 0xF7B6D8FF);
    }
    /* foam where it leaves the water */
    for (int k = 0; k < 5; k++) disc(t->bx + (k - 2) * 12, t->by - 6 + sinf(K.t * 5 + k) * 3, 8, 0xE8F6FFB0);
    if (tip_visible(t) && !g->boss_dead) {
        float pulse = 0.5f + 0.5f * sinf(K.t * 8 + i);
        u32 tipc = t->state == T_RECOVER ? 0xFFFF60FF : 0xC8FF50FF;
        disc(t->tx, t->ty, TIP_R + 6 + pulse * 4, col_alpha(tipc, 0.3f));
        disc(t->tx, t->ty, TIP_R, tipc);
        disc(t->tx - 5, t->ty - 5, 5, 0xFFFFFFC0);
        if (attacking || t->hp < t->hp_max) /* tip HP */
            bar(t->tx - 22, t->ty - TIP_R - 14, 44, 5, t->hp / (float)t->hp_max, 0x80FF60FF, 0x400000FF);
        if (t->state == T_RECOVER) text_c(t->tx, t->ty - 50, 0.6f, 0xFFFF60FF, "WEAK!");
    }
}

static void kraken_draw_front(Game *g) {
    /* translucent front water so the kraken looks submerged */
    guVector v[36];
    u32 c[36];
    v[0] = (guVector){320, 480, 0}; c[0] = 0x0A2238E8;
    v[1] = (guVector){0, 480, 0}; c[1] = 0x0A2238E8;
    for (int k = 0; k <= 32; k++) {
        float x = k * 20.0f;
        v[2 + k] = (guVector){x, WATER_Y + sinf(K.t * 2 + k * 0.7f) * 5 + sinf(K.t * 1.3f + k * 0.3f) * 4, 0};
        c[2 + k] = 0x2E78A8D0;
    }
    v[35] = (guVector){640, 480, 0}; c[35] = 0x0A2238E8;
    GRRLIB_NGoneFilled(v, c, 36);
    for (int k = 0; k <= 32; k++) disc(k * 20.0f, v[2 + k].y, 5, 0xE8F6FF90);
    if (!g->boss_dead)
        for (int i = 0; i < NUM_TENT; i++)
            if (K.ten[i].state == T_WINDUP) draw_warning(g, &K.ten[i]);
    for (int i = 0; i < NUM_TENT; i++) draw_tentacle(g, i);
}

/* ---------------------------------------------------------------- shooting */

static int kraken_shoot(Game *g, int player, float x, float y, float r, int power) {
    int result = HIT_NONE;
    for (int i = 0; i < NUM_TENT; i++) { /* tentacle tips first (they're in front) */
        Tentacle *t = &K.ten[i];
        if (!tip_visible(t) || t->state == T_RETREAT) continue;
        float rr = TIP_R + 8 + r;
        if ((t->tx - x) * (t->tx - x) + (t->ty - y) * (t->ty - y) < rr * rr) {
            int dmg = 2 * power * (t->state == T_RECOVER ? 2 : 1);
            game_damage_boss(g, player, dmg, t->tx, t->ty);
            t->hp -= power;
            t->hurt = 0.1f;
            if (t->hp <= 0) tentacle_blocked(g, i, player);
            result = HIT_WEAK;
            if (r < 20) return result;
        }
    }
    for (int e = 0; e < 2; e++) {
        Eye *ey = &K.eye[e];
        float ex = K.x + ey->dx, eyy = K.y + ey->dy, rr = EYE_R + 6 + r;
        if ((ex - x) * (ex - x) + (eyy - y) * (eyy - y) < rr * rr) {
            if (ey->closed > 0) { result = result ? result : HIT_ARMOR; continue; }
            game_damage_boss(g, player, 3 * power, ex, eyy);
            ey->hp -= power;
            ey->hurt = 0.12f;
            if (ey->hp <= 0) {
                ey->closed = K.phase >= 3 ? 3.0f : 4.0f;
                game_damage_boss(g, player, 10, ex, eyy - 20);
                game_popup(g, ex, eyy - 50, 0xFFE040FF, "OUCH!");
                game_particles(g, ex, eyy, 24, 0xFFFFFFFF, 220, 5, 200);
                game_shake(g, 6);
            }
            result = HIT_WEAK;
            if (r < 20) return result;
        }
    }
    if (result) return result;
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
    .base_hp = 360,
    .hp_per_extra_player = 160,
    .init = kraken_init,
    .update = kraken_update,
    .draw_back = kraken_draw_back,
    .draw_boss = kraken_draw_boss,
    .draw_front = kraken_draw_front,
    .shoot = kraken_shoot,
    .demo_target = kraken_demo_target,
};
