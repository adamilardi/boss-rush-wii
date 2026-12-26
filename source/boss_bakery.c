/* Runaway pizzas build into a tornado before the jumbo pie appears. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game.h"
#include "sound.h"

#define BATCHES 4
#define TORNADO_BATCH 2
#define MAX_PIZZAS 8
#define STAGE_SECONDS 60.0f
#define SLICE_HEAL 5
#define PIZZA_PROGRESS 5
#define JUMBO_RADIUS 70.0f
#define CX 320.0f

enum { TOPPING = 1 };
static const int BATCH_SIZE[BATCHES] = {3, 4, 6, MAX_PIZZAS};
static const float BATCH_START[BATCHES + 1] = {0, 9, 18, 30, 40};

typedef struct {
    float x, y, home_x, home_y, radius, attack, hurt;
    int hp, hp_max, pepperoni, staggered;
} Pizza;

static struct {
    Pizza pizzas[MAX_PIZZAS];
    float time, refill, slice_t, slice_x, slice_y;
    float jumbo_x, jumbo_y, jumbo_attack, jumbo_hurt, crossfire;
    int batch, slices, jumbo_served, lane, crossfire_side;
} B;

static void draw_pie(float x, float y, float r, float tilt, int pepperoni, float flash) {
    static const float toppings[7][2] = {
        {-0.44f, -0.46f}, {0.05f, -0.62f}, {0.49f, -0.31f},
        {-0.51f, 0.13f}, {0.53f, 0.27f}, {-0.27f, 0.57f}, {0.24f, 0.57f},
    };
    disc(x, y + r * 0.09f, r, 0x653920FF);
    disc(x, y, r, 0xD08A3FFF);
    disc(x - r * 0.04f, y - r * 0.06f, r * 0.94f, 0xF6BB64FF);
    disc(x, y, r * 0.82f, 0xAB452DFF);
    disc(x - r * 0.025f, y - r * 0.035f, r * 0.76f, 0xFFDA73FF);
    float c = cosf(tilt), s = sinf(tilt);
    for (int i = 0; i < 7; i++) {
        float tx = x + r * (toppings[i][0] * c - toppings[i][1] * s);
        float ty = y + r * (toppings[i][0] * s + toppings[i][1] * c);
        disc(tx, ty, r * (pepperoni ? 0.125f : 0.075f), pepperoni ? 0xB3392BFF : 0xD99A43FF);
        if (pepperoni) disc(tx - r * 0.025f, ty - r * 0.03f, r * 0.082f, 0xE46448FF);
    }
    for (int eye = -1; eye <= 1; eye += 2) {
        float ex = x + eye * r * 0.23f;
        ellipse(ex, y - r * 0.11f, r * 0.09f, r * 0.12f, 0x3F2423FF);
        disc(ex - r * 0.017f, y - r * 0.14f, r * 0.027f, WHITE);
    }
    ellipse(x, y + r * 0.13f, r * 0.13f, r * 0.08f, 0x71312BFF);
    if (flash > 0) disc(x, y, r, col_alpha(WHITE, flash * 4));
}

static void draw_slice(float x, float y, float size) {
    guVector wedge[] = {
        {x - size * 0.61f, y - size * 0.44f, 0},
        {x + size * 0.61f, y - size * 0.44f, 0},
        {x + size * 0.07f, y + size * 0.67f, 0},
    };
    u32 cheese[] = {0xFFE389FF, 0xFFE389FF, 0xFCB956FF};
    GRRLIB_NGoneFilled(wedge, cheese, 3);
    thick_line(wedge[0].x, wedge[0].y, wedge[1].x, wedge[1].y, size * 0.22f, 0xB46B30FF);
    disc(x + size * 0.23f, y - size * 0.18f, size * 0.13f, 0xC63B31FF);
    disc(x - size * 0.16f, y + size * 0.03f, size * 0.12f, 0xC63B31FF);
}

void bakery_draw_room(void) {
    float left = -view_margin, width = SCREEN_W + 2 * view_margin;
    grad_rect(left, 0, width, 316, 0xD8A87BFF, 0xFFD7A0FF);
    for (int row = 0; row < 7; row++) {
        float y = 24 + row * 42;
        rect(left, y, width, 2, 0xBF855E80);
        for (float x = left - (row % 2) * 42; x < left + width; x += 84)
            rect(x, y, 2, 42, 0xBF855E80);
    }
    rect(left, 296, width, 9, 0x733E39FF);
    grad_rect(left, 305, width, 175, 0xD49A87FF, 0xA86564FF);
    for (int row = 0; row < 4; row++) {
        float y0 = 305 + 11 * row + 10 * row * row;
        float y1 = fminf(480, 305 + 11 * (row + 1) + 10 * (row + 1) * (row + 1));
        float right = left + width;
        for (int col = -10 + row % 2; col < 10; col += 2) {
            float w0 = 46 + row * 15, w1 = w0 + 15;
            float x0 = clampf(CX + col * w0, left, right);
            float x1 = clampf(CX + (col + 1) * w0, left, right);
            float x2 = clampf(CX + (col + 1) * w1, left, right);
            float x3 = clampf(CX + col * w1, left, right);
            if (x0 == x1 && x2 == x3) continue;
            guVector tile[] = {
                {x0, y0, 0}, {x1, y0, 0}, {x2, y1, 0}, {x3, y1, 0},
            };
            u32 shade[] = {0xFFD1A4FF, 0xFFD1A4FF, 0xEFB392FF, 0xEFB392FF};
            GRRLIB_NGoneFilled(tile, shade, 4);
        }
    }

    /* Brick oven, with an ember bed visible inside the arch. */
    ellipse(CX, 301, 128, 13, 0x6D3F3950);
    disc(CX, 190, 105, 0x7F3D38FF);
    rect(215, 190, 210, 104, 0x7F3D38FF);
    disc(CX, 192, 98, 0xAF5344FF);
    rect(222, 192, 196, 96, 0xAF5344FF);
    for (int i = 0; i < 5; i++) {
        float y = 149 + i * 30;
        float dy = fminf(0, y - 192);
        float span = sqrtf(98 * 98 - dy * dy);
        rect(CX - span, y, span * 2, 2, 0xD68362FF);
    }
    disc(CX, 208, 68, 0xE2A773FF);
    rect(252, 208, 136, 67, 0xE2A773FF);
    disc(CX, 211, 56, 0x492534FF);
    rect(264, 211, 112, 55, 0x492534FF);
    ellipse(CX, 256, 51, 10, 0xB34B38FF);
    ellipse(CX, 255, 35, 5, 0xEF884BFF);
    rect(237, 273, 166, 14, 0xE5AF86FF);
    rect(231, 287, 178, 8, 0x773F3EFF);

    /* Worktop, flour sack, rolling pin and peel, plus a stack of pizza boxes. */
    rect(20, 263, 158, 33, 0x774548FF);
    grad_rect(15, 254, 168, 11, 0xFFCF8EFF, 0xC88A62FF);
    rect(38, 205, 41, 49, 0xBD8E70FF);
    ellipse(58, 204, 20, 7, 0xF7D9AEFF);
    rect(42, 207, 33, 42, 0xE2B798FF);
    text_c(58, 222, 0.31f, WHITE, "FLOUR");
    /* Rolling pin & oven mitt resting on the left counter (clear of 3D weapons & HUD). */
    thick_line(88, 251, 138, 249, 5, 0x895640FF);
    thick_line(96, 250, 130, 249, 10, 0xBB814FFF);
    thick_line(96, 248, 130, 247, 4, 0xEFBE7BFF);
    thick_line(128, 241, 170, 233, 5, 0x825343FF);
    ellipse(115, 245, 17, 8, 0xD49A67FF);
    rect(463, 263, 158, 33, 0x774548FF);
    grad_rect(458, 254, 168, 11, 0xFFCF8EFF, 0xC88A62FF);
    for (int i = 0; i < 3; i++) {
        rect(482 + i * 3, 242 - i * 12, 112, 10, 0x945A4FFF);
        rect(482 + i * 3, 240 - i * 12, 112, 9, 0xFDE0AFFF);
        rect(491 + i * 3, 242 - i * 12, 94, 2, 0xD08765FF);
    }
    /* Oven mitt perched beside the pizza boxes */
    ellipse(475, 247, 10, 8, 0x7C374EFF);
    ellipse(474, 244, 8, 6, 0xBB5467FF);
    ellipse(466, 242, 5, 4, 0xBB5467FF);
}

void bakery_draw_preview(float t) {
    bakery_draw_room();
    float ember = 0.5f + 0.5f * sinf(t * 5.2f);
    glow(CX, 248, 54 + 12 * ember, col_alpha(0xFF8838FF, 0.35f + 0.2f * ember));
    draw_pie(CX + sinf(t * 1.4f) * 34.0f, 304.0f + cosf(t * 2.3f) * 8.0f, 44.0f, sinf(t * 2.0f) * 0.25f, 1, 0);
}

static void bakery_init(Game *g) {
    memset(&B, 0, sizeof B);
    B.batch = -1;
    game_banner(g, "PIZZA PANIC - 60 SECONDS!", 3.0f);
}

static void collect_slice(Game *g, int player, float x, float y) {
    int cap = game_team_hp_max(g);
    int max_heal = g->difficulty == DIFF_ARCADE ? 2 : g->difficulty == DIFF_FAMILY ? 6 : 4;
    int healed = cap - g->team_hp;
    if (healed > max_heal) healed = max_heal;
    if (healed < 0) healed = 0;
    g->team_hp += healed;
    if (healed > 0) { g->heal_amount = healed; g->heal_flash = 0.9f; }
    B.slices++;
    B.slice_t = 0.75f;
    B.slice_x = x;
    B.slice_y = y;
    game_add_score(g, player, 100, x, y, NULL);
    game_add_overdrive(g, 3.0f);
    char msg[16];
    if (healed > 0) snprintf(msg, sizeof msg, "SLICE +%d HP", healed);
    else snprintf(msg, sizeof msg, "+1 SLICE");
    game_popup(g, x, y - 22, 0xA9FF8DFF, msg);
    game_particles(g, x, y, 14, 0xFFD16CFF, 175, 5, 190);
    sound_play_at(SFX_POP, x);
}

static void spawn_pizza(Game *g, int slot, int count) {
    Pizza *p = &B.pizzas[slot];
    int tornado = B.batch >= TORNADO_BATCH;
    p->home_x = CX + (slot - (count - 1) * 0.5f) * 128;
    p->home_y = slot % 2 == 0 ? 220 : 293;
    p->x = CX + (p->home_x - CX) * 0.1f;
    p->y = 245;
    p->pepperoni = (slot + B.batch) % 2;
    p->radius = (p->pepperoni ? 34 : 29) - (tornado ? 3 : 0);
    p->hp = p->hp_max = 2 + p->pepperoni + (g->num_players - 1) / 2 + (g->num_players >= 3);
    p->staggered = 0;
    p->attack = 1.45f + slot * (tornado ? 0.37f : 0.32f);
    p->hurt = 0;
}

static void start_next_batch(Game *g) {
    B.batch++;
    B.refill = 1.2f;
    if (B.batch == BATCHES) {
        B.jumbo_x = CX;
        B.jumbo_y = 225;
        B.jumbo_attack = 1.7f;
        sound_play(SFX_ROAR);
        game_shake(g, 8);
        game_banner(g, "JUMBO PEPPERONI!", 1.3f);
        return;
    }
    if (B.batch == TORNADO_BATCH) {
        B.crossfire = 1.2f;
        sound_play(SFX_ROAR);
        game_shake(g, 6);
        game_banner(g, "PIZZA TORNADO!", 1.1f);
    }
    if (B.batch == BATCHES - 1) game_banner(g, "THE TORNADO IS GROWING!", 1.0f);
    int count = BATCH_SIZE[B.batch];
    for (int i = 0; i < count; i++)
        if (B.pizzas[i].hp <= 0) spawn_pizza(g, i, count);
}

static void toss_topping(Game *g, float x, float y, float offset, int jumbo) {
    float tx = frand(130, 510), ty = frand(246, 390);
    int who = game_nearest_player(g, x, y, &tx, &ty);
    tx = clampf(tx + offset, 46, 594);
    ty = clampf(ty, 160, 410);
    int hard = g->num_players >= 3;
    int damage = jumbo ? 7 : 5;
    if (g->num_players == 1) damage = jumbo ? 4 : 3;
    Proj *p = game_spawn_proj(g, x, y, tx, ty, (jumbo ? 0.88f : 0.75f) + (hard ? 0.12f : 0),
                              36, jumbo ? 25 : 20, hard && jumbo ? 2 : 1, damage, 0xD44738FF);
    if (p) {
        p->target_pl = offset == 0 ? who : -1;
        p->kind = TOPPING;
        p->splat = 0xD9844BB0;
    }
}

static void tornado_point(float time, float height, float angle, float *x, float *y) {
    float radius = lerpf(57, 245, height);
    *x = CX + sinf(time * 1.4f + height) * 27 + cosf(angle) * radius;
    *y = lerpf(383, 130, height) + sinf(angle) * lerpf(12, 30, height);
}

static void bakery_update(Game *g, float dt) {
    B.time += dt;
    B.slice_t -= dt;
    if (g->state != ST_FIGHT || g->boss_dead) return;
    if (g->fight_time + 0.002f >= STAGE_SECONDS) {
        if (B.jumbo_served) game_damage_boss(g, -1, g->boss_hp, B.jumbo_x, B.jumbo_y);
        else {
            g->stage_failed = 1;
            game_banner(g, "TIME'S UP!", 2.3f);
        }
        return;
    }
    if (B.batch < BATCHES && g->fight_time >= BATCH_START[B.batch + 1]) start_next_batch(g);
    if (B.batch == BATCHES && !B.jumbo_served) {
        int last_stand = boss_hp_frac(g) <= 0.25f;
        B.jumbo_x = CX + sinf(B.time * 1.8f) * 153;
        B.jumbo_y = 242 + cosf(B.time * 2.8f) * 37;
        B.jumbo_hurt -= dt;
        float before = B.jumbo_attack;
        B.jumbo_attack -= dt;
        if (before > 0.7f && B.jumbo_attack <= 0.7f) game_warn(g);
        if (B.jumbo_attack <= 0) {
            int spread = last_stand && g->num_players > 1 ? 2 : 1;
            for (int i = -spread; i <= spread; i++) toss_topping(g, B.jumbo_x, B.jumbo_y, i * 84, 1);
            B.jumbo_attack = last_stand ? 1.48f : 2.05f;
            if (g->num_players == 1) B.jumbo_attack += 0.55f;
            if (g->num_players >= 3) B.jumbo_attack += 0.2f;
        }
    }
    int hard = g->num_players >= 3;
    int count = B.batch < BATCHES ? BATCH_SIZE[B.batch] : MAX_PIZZAS;
    if (hard && B.batch >= TORNADO_BATCH) {
        float before = B.crossfire;
        B.crossfire -= dt;
        if (before > 0.7f && B.crossfire <= 0.7f) game_warn(g);
        if (B.crossfire <= 0) {
            float side = B.crossfire_side ? 1 : -1;
            toss_topping(g, CX + side * 255, 195, side * 115, 0);
            toss_topping(g, CX - side * 255, 240, -side * 115, 0);
            B.crossfire = B.batch == BATCHES ? 5.45f : 4.2f;
            B.crossfire_side = !B.crossfire_side;
        }
    }
    int alive = 0;
    for (int i = 0; i < MAX_PIZZAS; i++) {
        Pizza *p = &B.pizzas[i];
        if (p->hp <= 0) continue;
        alive++;
        float speed = 2.25f + B.batch * 0.56f;
        float t = B.time * speed + i * 2;
        float x = p->home_x + sinf(t) * 33;
        float y = p->home_y + cosf(t * 0.87f) * 24;
        if (B.batch >= TORNADO_BATCH) {
            float height = i / (float)(count - 1);
            tornado_point(B.time, height, t, &x, &y);
        }
        p->x = lerpf(p->x, x, fminf(dt * 5, 1));
        p->y = lerpf(p->y, y, fminf(dt * 5, 1));
        p->hurt -= dt;
        float before = p->attack;
        p->attack -= dt;
        if (before > 0.6f && p->attack <= 0.6f) game_warn(g);
        if (p->attack <= 0) {
            toss_topping(g, p->x, p->y, 0, 0);
            p->staggered = 0;
            p->attack = B.batch >= TORNADO_BATCH ? frand(2.4f, 3.3f) : frand(1.85f, 2.55f);
            if (g->num_players == 1) p->attack += 1.4f;
            if (hard) p->attack += 0.35f;
        }
    }
    int reserve = B.batch == BATCHES ? (B.jumbo_served ? 3 : 1) : (B.batch >= TORNADO_BATCH ? 3 : 2);
    B.refill -= dt;
    if (alive < reserve && B.refill <= 0) {
        for (int i = 0; i < count; i++) {
            int slot = (i + B.lane) % count;
            if (B.pizzas[slot].hp > 0) continue;
            spawn_pizza(g, slot, count);
            B.lane = slot + 1;
            break;
        }
        B.refill = g->num_players == 1 ? 1.2f : 0.8f;
    }
}

static void bakery_draw_back(Game *g) {
    bakery_draw_room();
    if (B.batch < TORNADO_BATCH || g->state != ST_FIGHT) return;
    for (int i = 0; i < 6; i++) {
        float start = i * 1.047f + B.time * (2.25f + B.batch * 0.56f);
        float x, y;
        tornado_point(B.time, 0, start, &x, &y);
        for (int j = 1; j <= 24; j++) {
            float height = j / 24.0f, angle = start + height * 10.5f;
            float nx, ny;
            tornado_point(B.time, height, angle, &nx, &ny);
            if (sinf(angle) < 0.45f)
                thick_line(x, y, nx, ny, 3 + height * 6, col_alpha(0xFFF6D9FF, 0.30f + 0.26f * height));
            x = nx;
            y = ny;
        }
    }
}

static void draw_windup(float x, float y, float radius, float attack, float windup) {
    if (attack > windup) return;
    float progress = clampf(1 - attack / windup, 0, 1);
    arc_ring(x, y, radius + 7, progress, 0xFF4941FF, 3);
    text_c(x, y - radius - 28, 0.64f, 0xFFF4B4FF, "!");
}

static void bakery_draw_boss(Game *g) {
    if (B.batch == BATCHES && !B.jumbo_served && !g->boss_dead) {
        ellipse(B.jumbo_x, 344, 64, 12, 0x592F465F);
        draw_pie(B.jumbo_x, B.jumbo_y, JUMBO_RADIUS, sinf(B.time * 2.6f) * 0.43f, 1, B.jumbo_hurt);
        ring(B.jumbo_x, B.jumbo_y, JUMBO_RADIUS * 0.37f, 0xFFF0A4EC, 3);
        draw_windup(B.jumbo_x, B.jumbo_y, JUMBO_RADIUS, B.jumbo_attack, 0.7f);
    }
    for (int i = 0; i < MAX_PIZZAS; i++) {
        Pizza *p = &B.pizzas[i];
        if (p->hp <= 0) continue;
        ellipse(p->x, p->home_y + 45, p->radius * 0.77f, 6, 0x592F465F);
        draw_pie(p->x, p->y, p->radius, sinf(B.time * 4 + i) * 0.55f, p->pepperoni, p->hurt);
        if (p->hp < p->hp_max) bar(p->x - 17, p->y + p->radius + 7, 34, 4,
                                   p->hp / (float)p->hp_max, 0xFFA551FF, 0x632F3FFF);
        draw_windup(p->x, p->y, p->radius, p->attack, 0.6f);
    }
    if (g->state == ST_FIGHT && g->num_players >= 3 && B.batch >= TORNADO_BATCH) {
        float side = B.crossfire_side ? 1 : -1;
        draw_pie(CX + side * 255, 195, 16, B.time * 5, 1, 0);
        draw_pie(CX - side * 255, 240, 16, -B.time * 5, 1, 0);
        draw_windup(CX + side * 255, 195, 19, B.crossfire, 0.7f);
        draw_windup(CX - side * 255, 240, 19, B.crossfire, 0.7f);
    }
}

static void bakery_draw_front(Game *g) {
    float pad = g->safe_area ? 12.0f : 0.0f;
    rect(19 + pad, 73 + pad, 130, 29, 0x492534ED);
    draw_slice(34 + pad, 87 + pad, 13);
    text(49 + pad, 78 + pad, 0.52f, 0xFFF0CDFF, "SLICES %d", B.slices);
    int seconds = (int)ceilf(fmaxf(0, STAGE_SECONDS - g->fight_time - 0.002f));
    rect(516 - pad, 73 + pad, 105, 29, 0x492534ED);
    if (seconds <= 10 && g->state == ST_FIGHT) {
        u32 tc = !g->calm_mode && sinf(B.time * 14) > 0 ? 0xFFE848FF : 0xFF4838FF;
        rect_outline(516 - pad, 73 + pad, 105, 29, tc, 2);
    }
    text_c(568 - pad, 78 + pad, 0.58f, seconds <= 10 ? 0xFF806FFF : WHITE, "%d:%02d", seconds / 60, seconds % 60);
    if (B.batch >= 0 && B.batch < BATCHES)
        text_c(CX, 76 + pad, 0.54f, WHITE, B.batch < TORNADO_BATCH ? "BATCH %d/%d" : "TORNADO - BATCH %d/%d",
               B.batch + 1, BATCHES);
    if (B.jumbo_served && g->state == ST_FIGHT)
        text_c(CX, 76 + pad, 0.57f, 0xFFE860FF, "BONUS RUSH   %d PTS", g->score);
    if (B.slice_t > 0)
        draw_slice(B.slice_x, B.slice_y - 14 - (0.75f - B.slice_t) * 54, 18);
}

static int shot_touches(float x, float y, float cx, float cy, float reach) {
    float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= reach * reach;
}

static int bakery_shoot(Game *g, int player, float x, float y, float r, int power) {
    int hit = HIT_NONE;
    for (int i = MAX_PIZZAS - 1; i >= 0; i--) {
        Pizza *p = &B.pizzas[i];
        if (p->hp <= 0 || !shot_touches(x, y, p->x, p->y, p->radius + r)) continue;
        p->hurt = 0.12f;
        p->hp -= power;
        if (p->attack < 0.6f && !p->staggered) { p->attack += 0.35f; p->staggered = 1; } /* reactive windup stagger! */
        if (p->hp <= 0) {
            if (B.batch < BATCHES) {
                int progress = g->boss_hp - (int)(g->boss_hp_max * 0.58f);
                game_damage_boss(g, player, progress < PIZZA_PROGRESS ? progress : PIZZA_PROGRESS, p->x, p->y);
            }
            collect_slice(g, player, p->x, p->y);
        }
        hit = HIT_SIDE_TARGET;
        if (r < 20) return hit;
    }
    if (B.batch == BATCHES && !B.jumbo_served && shot_touches(x, y, B.jumbo_x, B.jumbo_y, JUMBO_RADIUS + r)) {
        int center = shot_touches(x, y, B.jumbo_x, B.jumbo_y, JUMBO_RADIUS * 0.37f + r);
        int damage = (center ? 9 : 4) * power;
        if (r < MEGA_RADIUS) {
            if (damage > 42 - g->trigger_damage) damage = 42 - g->trigger_damage;
            if (damage <= 0) return hit;
            g->trigger_damage += damage;
        } /* prevent 2-shotting Jumbo with heavy splash */
        if (r >= MEGA_RADIUS) {
            damage += MEGA_BONUS_DMG;
            game_popup(g, B.jumbo_x, B.jumbo_y - 44, 0x7FE8FFFF, "MEGA!");
            game_shake(g, 8);
        } else if (center) {
            game_particles_k(g, x, y, 6, 0xFFE860FF, 220, 4, 80, PK_STAR);
            if (power >= 2) {
                sound_play_at(SFX_HEADSHOT, x);
                game_popup(g, x, y - 28, 0xFFE860FF, "BULLSEYE!");
            }
        }
        B.jumbo_hurt = 0.12f;
        if (damage >= g->boss_hp) {
            damage = g->boss_hp - 1;
            B.jumbo_served = 1;
            sound_play_at(SFX_BLOCK, B.jumbo_x);
            game_add_score(g, player, 800, B.jumbo_x, B.jumbo_y - 30, NULL);
            game_add_overdrive(g, 20.0f);
            game_hitstop(g, 0.1f);
            game_particles(g, B.jumbo_x, B.jumbo_y, 34, 0xFFE868FF, 320, 7, 180);
            collect_slice(g, player, B.jumbo_x, B.jumbo_y);
            game_banner(g, "JUMBO DOWN! BONUS SLICE RUSH!", 1.4f);
        }
        game_damage_boss(g, player, damage, B.jumbo_x, B.jumbo_y);
        hit = center ? HIT_FLOOR_WEAK : HIT_SIDE_TARGET;
    }
    return hit;
}

static int bakery_demo_target(Game *g, int which, float *x, float *y) {
    if (g->boss_dead) return 0;
    if (which % 2 != 0) {
        float closest = 0.25f;
        for (int i = 0; i < MAX_PROJ; i++) {
            Proj *p = &g->proj[i];
            if (!p->active || p->z <= closest) continue;
            closest = p->z;
            *x = p->x;
            *y = p->y;
        }
        if (closest > 0.25f) return 1;
    }
    if (B.batch == BATCHES && !B.jumbo_served && (g->team_hp > 30 || which % 2 == 0)) {
        *x = B.jumbo_x;
        *y = B.jumbo_y;
        return 1;
    }
    for (int i = 0; i < MAX_PIZZAS; i++) {
        Pizza *p = &B.pizzas[(i + which) % MAX_PIZZAS];
        if (p->hp <= 0) continue;
        *x = p->x;
        *y = p->y;
        return 1;
    }
    return 0;
}

static void bakery_draw_proj(Game *g, const Proj *p) {
    (void)g;
    float r = p->cur_r;
    ring(p->x, p->y, r + 2, 0xFFF4B4E0, 2); /* crisp contrast rim against the red tornado */
    disc(p->x, p->y, r, 0xA13029FF);
    disc(p->x - r * 0.09f, p->y - r * 0.10f, r * 0.82f, 0xEB6245FF);
    for (int i = 0; i < 3; i++) {
        float a = p->spin * 4 + i * 2.09f;
        disc(p->x + cosf(a) * r * 0.48f, p->y + sinf(a) * r * 0.43f, r * 0.14f, 0xFFBB75FF);
    }
}

const BossDef BOSS_BAKERY = {
    .name = "PIZZA PANIC",
    .tagline = "BEAT JUMBO AND SURVIVE 60 SECONDS",
    .implemented = 1,
    .base_hp = 245,
    .hp_per_extra_player = 70,
    .init = bakery_init,
    .update = bakery_update,
    .draw_back = bakery_draw_back,
    .draw_boss = bakery_draw_boss,
    .draw_front = bakery_draw_front,
    .shoot = bakery_shoot,
    .demo_target = bakery_demo_target,
    .draw_proj = bakery_draw_proj,
};
