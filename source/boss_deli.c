/* FOREST HILLS: BAGEL INVASION
 *
 * A multi-act New York City deli adventure in Forest Hills, Queens:
 *  0. Opening story cutscene: aliens love NYC bagels and kidnap the deli owners.
 *  1. Street walk down Austin St. to Forest Hills Bagel & Deli: shoot aliens
 *     popping from behind NYC cabs/mailboxes/hydrants while sparing civilians.
 *  2. Break into the deli and defeat the alien squad to rescue the owners.
 *  3. Interactive bagel menu: shoot any bagel you like (Everything, Plain,
 *     Blueberry, or Jalapeno Cheddar).
 *  4. An alien poisons your bagel! It mutates into a GIANT BAGEL BOSS whose
 *     look and projectile attacks depend on the bagel you ordered.
 *  5. Victory bagel feast with the rescued owners — interrupted when a massive
 *     Independence Day-style ALIEN MOTHERSHIP rises over the Forest Hills sky!
 *  6. Epic sky battle: disrupt its charging super-laser, destroy its turrets,
 *     and shoot down swarms of mini alien saucer ships.
 *  7. Final celebration: everyone eats bagels again and you walk out saying
 *     "TILL WE MEET AGAIN, ALIENS!"
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "weapons.h"
#include "sound.h"

#define CX 320.0f
#define HY 224.0f
#define PI 3.14159265f

/* Stage acts */
enum {
    DL_CUT_INTRO = 0,  /* Opening comic cutscene (continues seamlessly from ST_INTRO) */
    DL_STREET_STOP,    /* Fighting aliens & sparing civilians on Austin St. */
    DL_STREET_WALK,    /* Advancing closer to Forest Hills Bagel & Deli */
    DL_BREAK_IN,       /* Smashing through the deli front door */
    DL_DELI_FIGHT,     /* Inside the deli: rescue the kidnapped owners */
    DL_ORDER_MENU,     /* Shoot a bagel on the menu to order it */
    DL_POISON_CUT,     /* Owner hands over the bagel -> alien poisons it -> grows giant */
    DL_BAGEL_BOSS,     /* Boss 1: Giant Poisoned Bagel (attacks match your order!) */
    DL_EAT_BAGEL,      /* Everyone celebrates and eats the bagel (+25 HP) */
    DL_SHIP_ARRIVE,    /* Sky darkens -> Independence Day Alien Mothership arrives */
    DL_MOTHERSHIP,     /* Boss 2: Giant Mothership (big laser + mini alien ships) */
    DL_SHIP_EXPLODE,   /* Mothership breaks apart in the sky */
    DL_FINALE_EAT,     /* Everyone eats bagels again -> "TILL WE MEET AGAIN, ALIENS!" */
};

/* Orderable NYC bagels */
enum {
    BAGEL_EVERYTHING = 0,
    BAGEL_PLAIN,
    BAGEL_BLUEBERRY,
    BAGEL_JALAPENO,
    BAGEL_COUNT
};

static const char *const BAGEL_NAME[BAGEL_COUNT] = {
    "EVERYTHING", "PLAIN", "BLUEBERRY", "JALAPENO"
};
static const char *const BAGEL_SUB[BAGEL_COUNT] = {
    "SEEDS!", "BUTTER & CREAM", "BERRY BOMBS!", "SPICY CHEESE!"
};

/* Custom projectile visuals (Proj.kind) */
enum {
    PROJ_PLASMA = 1,   /* green alien ray bolt */
    PROJ_GOO,          /* purple alien lobbed orb */
    PROJ_SEED,         /* Everything bagel: sesame/poppy/garlic seed */
    PROJ_CREAM,        /* Plain bagel: cream cheese glob */
    PROJ_BUTTER,       /* Plain bagel: spinning butter pat */
    PROJ_BERRY,        /* Blueberry bagel: bouncing purple berry bomb */
    PROJ_JALAPENO,     /* Jalapeno bagel: spicy green pepper ring */
    PROJ_CHEESE,       /* Jalapeno bagel: molten cheddar glob */
    PROJ_SHIP_BOLT,    /* Mothership / mini-ship laser bolt */
};

/* Street / Deli enemy types */
enum {
    AL_GRUNT = 0,      /* lime alien with raygun (1 HP) */
    AL_LOBBER,         /* purple dome-helmet alien (2 HP) */
    AL_BRUTE,          /* armored alien heavy (3 HP, 3-shot fan) */
    AL_CIV,            /* innocent NYC civilian - DO NOT SHOOT! */
};

enum { ES_DUCK = 0, ES_RISE, ES_AIM, ES_FIRE, ES_BACK, ES_KO, ES_FLEE };

#define MAX_ALIENS 6
#define MAX_MINISHIPS 5

typedef struct {
    int active, type, state, hp, hp_max, slot;
    float x, gy, scale;
    float expose, t, dur, aim_dur;
    float hurt, ko_t, seed;
    u32 coat, skin;
} Alien;

typedef struct {
    int active, hp, hp_max;
    float x, y, home_x, home_y, phase, attack, hurt;
} MiniShip;

typedef struct {
    int type, slot;
    float delay;
} SpawnCmd;

/* Giant Bagel sub-states */
enum { BG_FLOAT = 0, BG_WINDUP, BG_LUNGE, BG_STUN };

/* Mothership sub-states */
enum { MS_CRUISE = 0, MS_CHARGE_LASER, MS_FIRE_LASER, MS_STUN };

static struct {
    int act;
    float act_t, time;
    int street_wave;       /* 0 = Austin St., 1 = Deli storefront */
    float walk_z;          /* 0..1 progress down Austin St. */

    /* Street / Deli enemies */
    Alien aliens[MAX_ALIENS];
    SpawnCmd queue[10];
    int queue_n;
    float queue_t;

    /* Bagel order & Giant Bagel boss */
    int bagel_type;
    int bot_bagel_pick;
    int bagel_hp, bagel_hp_max;
    int bstate;
    float bt, bx, by, bscale;
    float b_atk, b_lunge_cd, b_lunge_dmg, b_hurt;
    int b_phase2;

    /* Mothership boss */
    int ship_hp, ship_hp_max;
    int mstate;
    float mt, mx, my, m_hurt;
    float m_atk, m_laser_cd, m_laser_dmg, m_spawn_cd;
    float turret_dead[2];
    int turret_hp[2];
    int m_overdrive;
    float laser_beam_t;
    MiniShip ships[MAX_MINISHIPS];

    int bagel_floor_hp;    /* g->boss_hp floor after street+deli */
    int ship_start_hp;     /* g->boss_hp at Mothership start */
} D;

/* Cover slots for street and deli stops */
static const float STREET_SLOT_X[4] = {104, 244, 396, 536};
static const float STREET_SLOT_Y[4] = {362, 344, 348, 362};
static const float STREET_SLOT_S[4] = {1.02f, 0.90f, 0.92f, 1.00f};

static const float DELI_SLOT_X[4]   = {110, 245, 395, 530};
static const float DELI_SLOT_Y[4]   = {358, 336, 336, 358};
static const float DELI_SLOT_S[4]   = {1.00f, 0.92f, 0.92f, 1.00f};

/* Bagel menu card layout */
static const float CARD_W = 136.0f;
static const float CARD_H = 144.0f;
static const float CARD_Y = 170.0f;
static float card_x(int i) { return 30.0f + i * 148.0f; }

static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }
static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int hit_circle(float x, float y, float cx, float cy, float r) {
    float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

static void clear_proj(Game *g) {
    for (int i = 0; i < MAX_PROJ; i++) g->proj[i].active = 0;
}

static void set_act(Game *g, int next) {
    D.act = next;
    D.act_t = 0;
    if (next == DL_BREAK_IN || next == DL_ORDER_MENU || next == DL_POISON_CUT ||
        next == DL_EAT_BAGEL || next == DL_SHIP_ARRIVE || next == DL_SHIP_EXPLODE ||
        next == DL_FINALE_EAT) {
        clear_proj(g);
    }
    if (next == DL_DELI_FIGHT || next == DL_BAGEL_BOSS || next == DL_MOTHERSHIP) {
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (g->pl[i].joined) weapons_refill(&g->pl[i]);
    }
}

/* Deal boss-bar damage clamped so earlier acts never prematurely end the level. */
static void deal_bar_damage(Game *g, int player, int dmg, int floor_hp, float x, float y) {
    if (dmg <= 0 || g->boss_dead) return;
    int avail = g->boss_hp - floor_hp;
    if (avail <= 0) return;
    if (dmg > avail) dmg = avail;
    game_damage_boss(g, player, dmg, x, y);
}

/* --------------------------------------------------------------------------
 * Procedural drawing helpers: Forest Hills NYC, Deli, Bagels, Aliens, UFOs
 * -------------------------------------------------------------------------- */

static void draw_bagel_art(float x, float y, float r, int type, int poisoned, float tilt, float flash) {
    u32 shadow = poisoned ? 0x205224B0 : 0x5A321890;
    u32 crust  = 0xC87E34FF;
    u32 top    = 0xEFA852FF;
    if (type == BAGEL_EVERYTHING) { crust = 0xB36E2EFF; top = 0xDE9848FF; }
    else if (type == BAGEL_BLUEBERRY) { crust = 0x8E5E68FF; top = 0xC68C88FF; }
    else if (type == BAGEL_JALAPENO) { crust = 0xD27A1EFF; top = 0xF8B838FF; }

    /* Drop shadow and main ring body */
    disc(x, y + r * 0.10f, r * 1.03f, shadow);
    if (poisoned) {
        float pulse = 0.55f + 0.45f * sinf(D.time * 9.0f);
        glow(x, y, r * 1.38f, col_alpha(0x52FF4AFF, 0.35f + 0.25f * pulse));
        disc(x, y, r * 1.08f, col_alpha(0x4CFF3CFF, 0.45f));
    }
    disc(x, y, r, crust);
    disc(x - r * 0.04f, y - r * 0.06f, r * 0.92f, top);
    /* Glossy baked highlight ring */
    ring(x - r * 0.04f, y - r * 0.06f, r * 0.68f, col_alpha(0xFFE5A8FF, 0.48f), (int)fmaxf(2, r * 0.09f));

    /* Bagel-specific toppings! */
    float c = cosf(tilt), s = sinf(tilt);
    if (type == BAGEL_EVERYTHING) {
        static const float pts[16][3] = {
            {-0.68f,-0.22f,0}, {-0.54f,-0.52f,1}, {-0.18f,-0.68f,2}, {0.22f,-0.66f,0},
            {0.56f,-0.46f,1},  {0.70f,-0.12f,2},  {0.64f,0.28f,0},   {0.44f,0.58f,1},
            {0.08f,0.70f,2},   {-0.32f,0.64f,0},  {-0.62f,0.40f,1},  {-0.72f,0.08f,2},
            {-0.42f,-0.38f,2}, {0.42f,-0.32f,0},  {0.40f,0.40f,2},   {-0.42f,0.34f,1},
        };
        for (int i = 0; i < 16; i++) {
            float px = x + r * (pts[i][0] * c - pts[i][1] * s);
            float py = y + r * (pts[i][0] * s + pts[i][1] * c);
            int k = (int)pts[i][2];
            u32 col = k == 0 ? 0xFFF3D0FF : (k == 1 ? 0x262228FF : 0xB88B48FF);
            ellipse(px, py, r * 0.08f, r * 0.048f, col);
        }
    } else if (type == BAGEL_PLAIN) {
        /* Creamy white schmear & golden butter pats */
        for (int i = 0; i < 8; i++) {
            float a = tilt + i * (2 * PI / 8.0f);
            float px = x + cosf(a) * r * 0.62f;
            float py = y + sinf(a) * r * 0.62f;
            disc(px, py, r * 0.14f, 0xFFFDF0E8);
        }
        for (int i = 0; i < 4; i++) {
            float a = tilt + 0.4f + i * (PI * 0.5f);
            float px = x + cosf(a) * r * 0.64f;
            float py = y + sinf(a) * r * 0.64f;
            rect(px - r * 0.11f, py - r * 0.08f, r * 0.22f, r * 0.16f, 0xFFE658FF);
            rect_outline(px - r * 0.11f, py - r * 0.08f, r * 0.22f, r * 0.16f, 0xDDA828FF, 1);
        }
    } else if (type == BAGEL_BLUEBERRY) {
        static const float berries[10][2] = {
            {-0.62f,-0.25f}, {-0.38f,-0.58f}, {0.10f,-0.66f}, {0.55f,-0.40f}, {0.68f,0.06f},
            {0.48f,0.50f},   {0.02f,0.68f},   {-0.46f,0.52f}, {-0.68f,0.12f}, {0.36f,-0.48f},
        };
        for (int i = 0; i < 10; i++) {
            float px = x + r * (berries[i][0] * c - berries[i][1] * s);
            float py = y + r * (berries[i][0] * s + berries[i][1] * c);
            disc(px, py, r * 0.11f, 0x45308EFF);
            disc(px - r * 0.03f, py - r * 0.03f, r * 0.045f, 0x8F80E8FF);
        }
    } else if (type == BAGEL_JALAPENO) {
        /* Melted cheddar spots + bright green jalapeno rings */
        for (int i = 0; i < 6; i++) {
            float a = tilt + i * (2 * PI / 6.0f);
            float px = x + cosf(a) * r * 0.64f;
            float py = y + sinf(a) * r * 0.64f;
            disc(px, py, r * 0.15f, 0xFF9C1EFF);
            disc(px, py, r * 0.115f, 0x2FA838FF);
            disc(px, py, r * 0.055f, 0xD8F278FF);
        }
    }

    /* Poisoned green alien ooze drips + angry boss face */
    if (poisoned) {
        for (int i = 0; i < 6; i++) {
            float a = -2.4f + i * 0.55f;
            float dx = x + cosf(a) * r * 0.88f;
            float dy = y + sinf(a) * r * 0.88f;
            float drip = 6 + 6 * sinf(D.time * 4.5f + i * 1.4f);
            ellipse(dx, dy + drip * 0.5f, r * 0.08f, r * 0.10f + drip * 0.4f, 0x4CE838E8);
        }
    }

    /* Bagel center hole */
    disc(x, y, r * 0.34f, poisoned ? 0x1A5218FF : 0x6A3A1CFF);
    if (poisoned) {
        float p = 0.65f + 0.35f * sinf(D.time * 12.0f);
        disc(x, y, r * 0.27f, col_lerp(0x48E830FF, 0xC8FF60FF, p));
        disc(x, y, r * 0.13f, WHITE);
    } else {
        disc(x, y, r * 0.26f, 0x2B1914FF);
    }

    /* Angry eyes when mutated into the boss */
    if (poisoned) {
        for (int side = -1; side <= 1; side += 2) {
            float ex = x + side * r * 0.42f;
            float ey = y - r * 0.34f;
            ellipse(ex, ey, r * 0.14f, r * 0.15f, 0x182618FF);
            disc(ex, ey, r * 0.095f, 0x98FF38FF);
            disc(ex + side * r * 0.02f, ey, r * 0.045f, 0x101810FF);
            thick_line(ex - side * r * 0.16f, ey - r * 0.14f,
                       ex + side * r * 0.14f, ey - r * 0.22f, fmaxf(3, r * 0.06f), 0x1A3818FF);
        }
    }

    if (flash > 0) disc(x, y, r, col_alpha(WHITE, clampf(flash * 4.5f, 0, 0.85f)));
}

static void draw_alien_char(float x, float gy, float s, int type, float expose, float hurt, float t) {
    float h = 76.0f * s;
    float y = gy - h * (0.28f + 0.72f * expose);
    u32 body = type == AL_GRUNT ? 0x52D850FF : (type == AL_LOBBER ? 0x9658E0FF : 0x5068A8FF);
    u32 suit = type == AL_GRUNT ? 0x2C5438FF : (type == AL_LOBBER ? 0x4E2880FF : 0x383858FF);
    if (hurt > 0) { body = WHITE; suit = 0xE0F8FFFF; }

    /* Torso */
    ellipse(x, y + 40 * s, (type == AL_BRUTE ? 24 : 17) * s, 24 * s, suit);
    rect(x - 10 * s, y + 26 * s, 20 * s, 10 * s, 0x70FF90FF); /* alien belt/chest glow */

    /* Arms + raygun */
    float bob = sinf(t * 7.0f) * 3.0f * s;
    thick_line(x - 15 * s, y + 32 * s, x - 24 * s, y + 44 * s + bob, 6 * s, body);
    thick_line(x + 15 * s, y + 32 * s, x + 26 * s, y + 28 * s - bob, 6 * s, body);
    rect(x + 22 * s, y + 20 * s - bob, 16 * s, 8 * s, 0x90A8B8FF);
    disc(x + 39 * s, y + 24 * s - bob, 4.5f * s, 0x60FF60FF);

    /* Big classic alien head + antennae */
    float hy = y + 8 * s;
    if (type == AL_LOBBER) {
        disc(x, hy, 22 * s, 0xA0E8FF50);
        ring(x, hy, 22 * s, 0xC8F4FFFF, 2);
    }
    ellipse(x, hy, (type == AL_BRUTE ? 18 : 16) * s, 19 * s, body);
    /* Antennae */
    thick_line(x - 7 * s, hy - 16 * s, x - 14 * s, hy - 28 * s, 2.5f * s, body);
    thick_line(x + 7 * s, hy - 16 * s, x + 14 * s, hy - 28 * s, 2.5f * s, body);
    disc(x - 14 * s, hy - 29 * s, 3.5f * s, 0xB8FF40FF);
    disc(x + 14 * s, hy - 29 * s, 3.5f * s, 0xB8FF40FF);
    /* Big almond eyes */
    ellipse(x - 6 * s, hy + 1 * s, 5.2f * s, 7.0f * s, 0x101818FF);
    ellipse(x + 6 * s, hy + 1 * s, 5.2f * s, 7.0f * s, 0x101818FF);
    disc(x - 7 * s, hy - 1 * s, 1.8f * s, 0xB0FFB0FF);
    disc(x + 5 * s, hy - 1 * s, 1.8f * s, 0xB0FFB0FF);
}

static void draw_civilian(float x, float gy, float s, u32 coat, u32 skin, float expose, float t, const char *label) {
    float h = 76.0f * s;
    float y = gy - h * (0.28f + 0.72f * expose);
    float wave = sinf(t * 10.0f) * 8.0f * s;
    /* Jacket / body */
    ellipse(x, y + 40 * s, 16 * s, 22 * s, coat);
    /* Waving arms up! */
    thick_line(x - 14 * s, y + 32 * s, x - 24 * s, y + 8 * s + wave, 5.5f * s, coat);
    thick_line(x + 14 * s, y + 32 * s, x + 24 * s, y + 8 * s - wave, 5.5f * s, coat);
    disc(x - 24 * s, y + 6 * s + wave, 4 * s, skin);
    disc(x + 24 * s, y + 6 * s - wave, 4 * s, skin);
    /* Head + hair + friendly face */
    disc(x, y + 10 * s, 13 * s, skin);
    ellipse(x, y + 2 * s, 13 * s, 6 * s, 0x4A3020FF);
    disc(x - 4 * s, y + 10 * s, 2 * s, BLACK);
    disc(x + 4 * s, y + 10 * s, 2 * s, BLACK);
    ellipse(x, y + 16 * s, 4 * s, 2.5f * s, 0xA04040FF);
    /* Clear friendly tag so players don't accidentally shoot them */
    if (label && expose > 0.45f) {
        ring(x, y + 24 * s, 30 * s, 0x58FF78AA, 2);
        text_c(x, y - 24 * s, 0.46f, 0x80FF98FF, "%s", label);
    }
}

static void draw_deli_owner(float x, float y, float s, int happy, float t) {
    float bob = happy ? fabsf(sinf(t * 7.0f)) * 7.0f * s : sinf(t * 9.0f) * 2.5f * s;
    y -= bob;
    /* White apron over shirt */
    rect(x - 16 * s, y + 14 * s, 32 * s, 36 * s, 0x2F5E9EFF);
    rect(x - 12 * s, y + 20 * s, 24 * s, 30 * s, 0xF8F6EEFF);
    /* Arms */
    if (happy) {
        thick_line(x - 15 * s, y + 22 * s, x - 26 * s, y + 2 * s, 5 * s, 0xF2C69EFF);
        thick_line(x + 15 * s, y + 22 * s, x + 26 * s, y + 2 * s, 5 * s, 0xF2C69EFF);
    } else {
        thick_line(x - 15 * s, y + 24 * s, x - 24 * s, y + 10 * s + sinf(t * 12) * 5 * s, 5 * s, 0xF2C69EFF);
        thick_line(x + 15 * s, y + 24 * s, x + 24 * s, y + 10 * s - sinf(t * 12) * 5 * s, 5 * s, 0xF2C69EFF);
    }
    /* Head + classic deli paper hat + mustache */
    disc(x, y + 2 * s, 13 * s, 0xF2C69EFF);
    rect(x - 13 * s, y - 16 * s, 26 * s, 11 * s, WHITE);
    rect(x - 13 * s, y - 8 * s, 26 * s, 3 * s, 0xD83838FF);
    disc(x - 4 * s, y + 1 * s, 2 * s, BLACK);
    disc(x + 4 * s, y + 1 * s, 2 * s, BLACK);
    ellipse(x, y + 7 * s, 7 * s, 2.5f * s, 0x523624FF);
}

static void draw_mini_ufo(float x, float y, float s, float hurt, float t) {
    u32 hull = hurt > 0 ? WHITE : 0x627082FF;
    u32 rim  = hurt > 0 ? 0xE0FFFFFF : 0x394452FF;
    glow(x, y + 6 * s, 24 * s, 0x40FF7058);
    ellipse(x, y + 3 * s, 26 * s, 8.5f * s, rim);
    ellipse(x, y, 25 * s, 7.5f * s, hull);
    ellipse(x, y - 5 * s, 12 * s, 8.5f * s, 0x7CF2E8CC);
    disc(x, y - 5 * s, 4 * s, 0x48D848FF); /* tiny alien pilot inside dome */
    for (int i = -2; i <= 2; i++) {
        u32 lc = ((int)(t * 10) + i) % 2 == 0 ? 0x68FF60FF : 0x38D8FFFF;
        disc(x + i * 9 * s, y + 1 * s, 2.2f * s, lc);
    }
}

/* --------------------------------------------------------------------------
 * Scene Backdrops
 * -------------------------------------------------------------------------- */

static void draw_deli_storefront(float cx, float base_y, float scale) {
    float w = 230.0f * scale, h = 158.0f * scale;
    float x0 = cx - w * 0.5f, y0 = base_y - h;
    /* Brick Queens building */
    rect(x0, y0, w, h, 0x9C4E3CFF);
    for (int r = 0; r < 5; r++)
        rect(x0, y0 + r * 28 * scale, w, 2 * scale, 0x7A3A2CFF);
    /* Upper apartment windows */
    for (int i = 0; i < 3; i++) {
        float wx = x0 + (24 + i * 72) * scale, wy = y0 + 14 * scale;
        rect(wx, wy, 40 * scale, 34 * scale, 0xFFE298FF);
        rect_outline(wx, wy, 40 * scale, 34 * scale, 0x4A2A20FF, 2);
    }
    /* Iconic "FOREST HILLS BAGEL & DELI" signboard */
    rect(x0 - 4 * scale, y0 + 56 * scale, w + 8 * scale, 28 * scale, 0x183E28FF);
    rect_outline(x0 - 4 * scale, y0 + 56 * scale, w + 8 * scale, 28 * scale, 0xF8D050FF, 2);
    if (scale >= 0.45f) {
        text_c(cx, y0 + 61 * scale, 0.36f * scale, 0xFFE668FF, "FOREST HILLS BAGEL & DELI");
    }
    /* Striped red & cream NYC awning */
    float ay = y0 + 84 * scale, ah = 18 * scale;
    int stripes = 8;
    for (int i = 0; i < stripes; i++) {
        rect(x0 + i * (w / stripes), ay, w / stripes + 1, ah,
             i % 2 == 0 ? 0xD8342EFF : 0xFFF3D8FF);
    }
    /* Storefront glass windows & central door */
    float wy = y0 + 102 * scale, wh = 56 * scale;
    rect(x0 + 10 * scale, wy, 68 * scale, wh - 6 * scale, 0xFFEBB4E0);
    rect(x0 + w - 78 * scale, wy, 68 * scale, wh - 6 * scale, 0xFFEBB4E0);
    rect_outline(x0 + 10 * scale, wy, 68 * scale, wh - 6 * scale, 0x382824FF, 2);
    rect_outline(x0 + w - 78 * scale, wy, 68 * scale, wh - 6 * scale, 0x382824FF, 2);
    /* Little golden bagel emblem in window */
    disc(x0 + 44 * scale, wy + 24 * scale, 12 * scale, 0xE89E44FF);
    disc(x0 + 44 * scale, wy + 24 * scale, 4 * scale, 0xFFEBB4FF);
    /* Door */
    rect(cx - 22 * scale, wy, 44 * scale, wh, 0x523428FF);
    rect(cx - 16 * scale, wy + 6 * scale, 32 * scale, 28 * scale, 0xBCE2F8D0);
}

static void draw_forest_hills_street(float walk_z, int night_sky, float t) {
    float left = -view_margin, width = SCREEN_W + 2 * view_margin;
    /* Sky */
    if (night_sky) {
        grad_rect(left, 0, width, HY + 12, 0x0C1428FF, 0x1D3B32FF);
        /* Eerie green alien clouds */
        for (int i = 0; i < 6; i++) {
            float cx = fmodf(i * 150.0f + t * 14.0f, width + 180.0f) - 90.0f + left;
            ellipse(cx, 66 + (i % 3) * 26, 95, 22, 0x244C3880);
        }
    } else {
        grad_rect(left, 0, width, HY + 12, 0x4E96E8FF, 0xB8E2FFFF);
        disc(530, 74, 30, 0xFFF4A8FF);
        glow(530, 74, 65, 0xFFE68060);
        for (int i = 0; i < 4; i++) {
            float cx = fmodf(i * 190.0f + t * 8.0f, width + 160.0f) - 80.0f + left;
            ellipse(cx, 68 + (i % 2) * 22, 62, 16, 0xFFFFFFB8);
        }
    }

    /* Distant Forest Hills Tudor roofs & Queens skyline */
    for (int i = 0; i < 9; i++) {
        float bx = left + i * 96 - 12;
        float bh = 44 + (i * 29) % 52;
        u32 bc = night_sky ? 0x1E2638FF : 0x6C7B96FF;
        rect(bx, HY - bh, 82, bh + 4, bc);
        /* Forest Hills Gardens peaked gable silhouette on alternating buildings */
        if (i % 2 == 0) {
            guVector roof[3] = {{bx - 4, HY - bh, 0}, {bx + 41, HY - bh - 24, 0}, {bx + 86, HY - bh, 0}};
            u32 rc[3] = {bc, bc, bc};
            GRRLIB_NGoneFilled(roof, rc, 3);
        }
    }

    /* Sidewalk & Austin St. asphalt road in perspective */
    grad_rect(left, HY, width, 480 - HY, night_sky ? 0x2E3440FF : 0x5E6470FF,
              night_sky ? 0x1C2028FF : 0x3D424CFF);
    /* Left & right brick Queens storefronts framing the street */
    for (int side = -1; side <= 1; side += 2) {
        float sx = side < 0 ? left : CX + 135;
        float sw = side < 0 ? (CX - 135 - left) : (left + width - (CX + 135));
        rect(sx, 96, sw, HY + 36 - 96, side < 0 ? 0x8A4838FF : 0x7A4236FF);
        for (int w = 0; w < 3; w++) {
            float wy = 114 + w * 40;
            rect(sx + 20, wy, 36, 24, night_sky ? 0xFFD968FF : 0xBCE0F8FF);
            rect(sx + 74, wy, 36, 24, night_sky ? 0xFFD968FF : 0xBCE0F8FF);
        }
    }

    /* Scrolling sidewalk edges & dashed yellow street center line */
    guVector curbL[4] = {{CX - 135, HY, 0}, {CX - 95, HY, 0}, {left, 480, 0}, {left - 60, 480, 0}};
    guVector curbR[4] = {{CX + 95, HY, 0}, {CX + 135, HY, 0}, {left + width + 60, 480, 0}, {left + width, 480, 0}};
    u32 curbC[4] = {0xA4A096FF, 0xA4A096FF, 0x868278FF, 0x868278FF};
    GRRLIB_NGoneFilled(curbL, curbC, 4);
    GRRLIB_NGoneFilled(curbR, curbC, 4);

    float scroll = fmodf(walk_z * 6.0f, 1.0f);
    for (int i = 0; i < 5; i++) {
        float u0 = (i + scroll) / 5.0f;
        float u1 = u0 + 0.08f;
        float y0 = HY + u0 * u0 * (480 - HY);
        float y1 = HY + u1 * u1 * (480 - HY);
        if (y1 > 480) y1 = 480;
        thick_line(CX, y0, CX, y1, 3 + u0 * 6, 0xF8D040FF);
    }

    /* Green NYC Subway entrance sign (Forest Hills - 71 Av: E F M R) */
    rect(48, 228, 8, 62, 0x206844FF);
    disc(52, 224, 9, 0x88FF9CFF);
    rect(16, 242, 74, 22, 0x14201CFF);
    text_c(53, 246, 0.34f, WHITE, "71 AV E F");

    /* Forest Hills Bagel & Deli ahead — grows as you walk closer! */
    float deli_scale = lerpf(0.62f, 1.32f, walk_z);
    draw_deli_storefront(CX, HY + 36 + walk_z * 26, deli_scale);
}

/* Title preview backdrop for Bagel Invasion */
void deli_draw_preview(float t) {
    draw_forest_hills_street(0.45f, 1, t);
    /* Hovering alien saucer beaming the deli */
    float ux = CX + sinf(t * 1.4f) * 26.0f;
    float pulse = 0.75f + 0.25f * sinf(t * 5.0f);
    guVector beam[4] = {{ux - 28, 108, 0}, {ux + 28, 108, 0}, {CX + 96, 260, 0}, {CX - 96, 260, 0}};
    u32 bc[4] = {col_alpha(0x52FF6860, pulse), col_alpha(0x52FF6860, pulse), 0x52FF6814, 0x52FF6814};
    GRRLIB_NGoneFilled(beam, bc, 4);
    draw_mini_ufo(ux, 98 + sinf(t * 2.5f) * 4.0f, 2.2f, 0, t);
    draw_bagel_art(CX, 308 + sinf(t * 2.0f) * 5.0f, 46, BAGEL_EVERYTHING, 1, 0.2f * sinf(t * 1.6f), 0);
}

static void draw_deli_interior(float t) {
    float left = -view_margin, width = SCREEN_W + 2 * view_margin;
    /* Warm cream NYC deli tile wall */
    grad_rect(left, 0, width, 306, 0xF2E2C4FF, 0xE0C8A0FF);
    for (int r = 0; r < 8; r++) {
        rect(left, 20 + r * 36, width, 1.5f, 0xC8B08A80);
        for (float x = left; x < left + width; x += 64)
            rect(x, 20 + r * 36, 1.5f, 36, 0xC8B08A60);
    }
    /* Classic NYC Deli Menu Board */
    rect(152, 92, 336, 86, 0x162C20FF);
    rect_outline(152, 92, 336, 86, 0xD8A848FF, 4);
    text_c(CX, 98, 0.48f, 0xFFE468FF, "FOREST HILLS BAGEL & DELI");
    text(170, 122, 0.36f, WHITE, "EVERYTHING ..$2  PLAIN ....$2");
    text(170, 140, 0.36f, WHITE, "BLUEBERRY ...$2  JALAPENO .$3");
    text_c(CX, 158, 0.34f, 0x90FF98FF, "FRESH HOT NYC BAGELS DAILY!");

    /* Window on left showing Forest Hills street */
    rect(14, 86, 114, 104, 0x86C8F8FF);
    rect_outline(14, 86, 114, 104, 0x623A28FF, 4);
    rect(34, 118, 72, 24, 0x181828D0);
    text_c(70, 123, 0.42f, 0xFF4858FF, "OPEN");

    /* Coffee pots & hanging salamis on right */
    rect(510, 96, 114, 94, 0x5A3A28FF);
    for (int i = 0; i < 3; i++) {
        rect(524 + i * 32, 146, 22, 32, 0x3A2418FF);
        rect(524 + i * 32, 140, 22, 8, 0xD86820FF);
    }
    for (int i = 0; i < 3; i++) {
        ellipse(534 + i * 30, 114, 9, 18, 0xA84238FF);
        thick_line(534 + i * 30, 96, 534 + i * 30, 100, 2, 0xE8D8B8FF);
    }

    /* Checkered NYC Deli Floor */
    grad_rect(left, 306, width, 174, 0xD6CEBEFF, 0x9E9688FF);
    for (int row = 0; row < 4; row++) {
        float y0 = 306 + row * 44;
        for (int col = -3; col < 14; col++) {
            if ((row + col) % 2 == 0)
                rect(left + col * 64, y0, 64, 44, 0x2A2A32D0);
        }
    }

    /* Glass Bagel Display Counter */
    rect(left, 250, width, 68, 0x7A4830FF);
    rect(left, 244, width, 10, 0xE8D4B0FF);
    /* Glass case packed with golden bagels */
    rect(120, 206, 400, 44, 0xC8F0FF68);
    rect_outline(120, 206, 400, 44, 0xD8DCE0FF, 3);
    for (int i = 0; i < 8; i++) {
        float bx = 148 + i * 48, by = 234 - (i % 2) * 8;
        disc(bx, by, 13, 0xDF963EFF);
        disc(bx, by, 4, 0x7A4830FF);
    }
    (void)t;
}

static void draw_mothership_sky(float t, int overdrive) {
    float left = -view_margin, width = SCREEN_W + 2 * view_margin;
    /* Brooding Independence Day storm sky */
    u32 top = overdrive ? 0x100820FF : 0x070E1EFF;
    u32 bot = overdrive ? 0x26482CFF : 0x1B3B38FF;
    grad_rect(left, 0, width, 360, top, bot);

    /* Swirling storm cloud rings behind the Mothership */
    for (int i = 0; i < 8; i++) {
        float a = t * 0.4f + i * 0.8f;
        float cx = CX + cosf(a) * (160 + (i % 3) * 70);
        float cy = 110 + sinf(a * 0.7f) * 35 + (i % 2) * 28;
        ellipse(cx, cy, 120, 26, overdrive ? 0x30683460 : 0x1F464060);
    }

    /* Occasional alien green lightning flash in overdrive */
    if (overdrive && sinf(t * 17.0f) > 0.94f) {
        float lx = 110 + fmodf(t * 213.0f, 420.0f);
        thick_line(lx, 40, lx + 18, 170, 4, 0xB8FFB8FF);
        thick_line(lx + 18, 170, lx - 10, 320, 3, 0x70FF88FF);
    }

    /* Forest Hills rooftop skyline along the bottom */
    grad_rect(left, 355, width, 125, 0x151A28FF, 0x0B0E18FF);
    for (int i = 0; i < 11; i++) {
        float bx = left + i * 80 - 10;
        float bh = 50 + (i * 37) % 62;
        rect(bx, 412 - bh, 72, bh + 70, 0x1A2030FF);
        /* Warm apartment windows */
        for (int w = 0; w < 3; w++) {
            for (int r = 0; r < 2; r++) {
                if ((i + w + r) % 3 != 0)
                    rect(bx + 10 + w * 20, 412 - bh + 12 + r * 20, 10, 12, 0xFFE288C8);
            }
        }
    }
    /* Glowing deli sign down on Austin Street */
    rect(210, 376, 220, 24, 0x163826FF);
    rect_outline(210, 376, 220, 24, 0xFFD448FF, 2);
    text_c(CX, 381, 0.38f, 0xFFE870FF, "FOREST HILLS BAGEL & DELI");
}

static void draw_street_cover(int wave) {
    if (wave == 0) {
        /* Yellow NYC Taxi cab on left */
        rect(48, 344, 126, 46, 0xF4C420FF);
        rect(72, 322, 74, 24, 0xF4C420FF);
        rect(80, 327, 26, 15, 0x98D4F8FF);
        rect(112, 327, 26, 15, 0x98D4F8FF);
        rect(96, 314, 26, 8, 0xFFF288FF); /* taxi roof light */
        disc(74, 390, 14, 0x222428FF);
        disc(148, 390, 14, 0x222428FF);
        /* Blue USPS Mailbox */
        rect(214, 324, 58, 42, 0x2856A8FF);
        ellipse(243, 324, 29, 12, 0x356AC4FF);
        /* Red Fire Hydrant + newspaper box */
        rect(370, 328, 52, 42, 0x2C7850FF);
        rect(376, 336, 40, 16, 0xE8E6D8FF);
        rect(510, 346, 52, 46, 0xD2382EFF);
        ellipse(536, 346, 26, 10, 0xEC4C3EFF);
    } else {
        /* Deli sidewalk cafe tables, sandwich board & crates */
        for (int i = 0; i < 4; i++) {
            float sx = STREET_SLOT_X[i], sy = STREET_SLOT_Y[i];
            if (i % 2 == 0) {
                rect(sx - 44, sy - 34, 88, 44, 0x8A5632FF);
                rect_outline(sx - 44, sy - 34, 88, 44, 0x52301AFF, 3);
                text_c(sx, sy - 20, 0.34f, 0xFFE690FF, "BAGELS");
            } else {
                rect(sx - 38, sy - 36, 76, 42, 0x1E3C2AFF);
                rect_outline(sx - 38, sy - 36, 76, 42, 0xF4D058FF, 2);
                text_c(sx, sy - 24, 0.32f, WHITE, "HOT FRESH");
            }
        }
    }
}

static void draw_caption_box(const Game *g, const char *title, const char *line, float alpha) {
    float pad = g->safe_area ? 12.0f : 0.0f;
    /* Keep clear of the bottom HUD (418 - pad) and the ST_INTRO tagline (342). */
    float y = (g->state == ST_INTRO) ? 264.0f : (336.0f - pad);
    rect(44, y, 552, 72, col_alpha(0x0B1424E0, alpha));
    rect_outline(44, y, 552, 72, col_alpha(0xFFE048FF, alpha), 3);
    text_c(CX, y + 9, 0.58f, col_alpha(0xFFE048FF, alpha), "%s", title);
    text_c(CX, y + 40, 0.50f, col_alpha(WHITE, alpha), "%s", line);
}

/* --------------------------------------------------------------------------
 * Enemy wave management (Street + Deli Rescue)
 * -------------------------------------------------------------------------- */

static void queue_alien(int type, int slot, float delay) {
    if (D.queue_n >= 10) return;
    D.queue[D.queue_n++] = (SpawnCmd){type, slot, delay};
}

static void setup_wave(Game *g, int is_deli, int wave) {
    memset(D.aliens, 0, sizeof D.aliens);
    D.queue_n = 0;
    D.queue_t = 0;
    int np = nplayers(g);
    if (!is_deli && wave == 0) {
        /* Austin St. block: aliens + normal NYC people */
        queue_alien(AL_GRUNT, 0, 0.1f);
        queue_alien(AL_GRUNT, 2, 0.5f);
        queue_alien(AL_CIV,   1, 1.0f);
        queue_alien(AL_LOBBER, 3, 1.5f);
        queue_alien(AL_GRUNT, 1, 3.8f);
        if (np >= 3) queue_alien(AL_GRUNT, 3, 4.6f);
    } else if (!is_deli && wave == 1) {
        /* Outside the Forest Hills Deli */
        queue_alien(AL_GRUNT, 0, 0.1f);
        queue_alien(AL_BRUTE, 2, 0.5f);
        queue_alien(AL_CIV,   3, 1.0f);
        queue_alien(AL_LOBBER, 1, 1.8f);
        queue_alien(AL_GRUNT, 3, 4.2f);
        if (np >= 3) queue_alien(AL_LOBBER, 0, 4.8f);
    } else {
        /* Inside the Deli: rescue the kidnapped bagel owners! */
        queue_alien(AL_LOBBER, 0, 0.1f);
        queue_alien(AL_BRUTE,  2, 0.4f);
        queue_alien(AL_CIV,    1, 0.9f); /* Deli owner peeking up! */
        queue_alien(AL_GRUNT,  3, 1.3f);
        queue_alien(AL_GRUNT,  1, 3.8f);
        if (np >= 3) queue_alien(AL_BRUTE, 3, 4.5f);
    }
}

static void spawn_alien(Game *g, int is_deli, int type, int slot) {
    static const u32 COATS[4] = {0xD85040FF, 0x3E78D8FF, 0xE8A838FF, 0x7A50B8FF};
    static const u32 SKINS[4] = {0xF2C8A0FF, 0xD8A474FF, 0xB47A4EFF, 0x8A5838FF};
    for (int i = 0; i < MAX_ALIENS; i++) {
        Alien *a = &D.aliens[i];
        if (a->active) continue;
        memset(a, 0, sizeof *a);
        a->active = 1;
        a->type = type;
        a->slot = slot;
        a->x = is_deli ? DELI_SLOT_X[slot] : STREET_SLOT_X[slot];
        a->gy = is_deli ? DELI_SLOT_Y[slot] : STREET_SLOT_Y[slot];
        a->scale = (is_deli ? DELI_SLOT_S[slot] : STREET_SLOT_S[slot]) * (type == AL_BRUTE ? 1.18f : 1.0f);
        a->hp = a->hp_max = (type == AL_GRUNT) ? 1 : (type == AL_LOBBER ? 2 : (type == AL_BRUTE ? 3 : 0));
        a->state = (type == AL_CIV) ? ES_RISE : ES_DUCK;
        a->dur = (type == AL_CIV) ? 0.45f : frand(0.35f, 0.85f);
        float base_aim = (type == AL_GRUNT) ? 1.05f : (type == AL_LOBBER ? 0.85f : 1.25f);
        a->aim_dur = base_aim / (1.0f + 0.08f * (nplayers(g) - 1));
        a->seed = frand(0, 100);
        a->coat = COATS[(int)a->seed % 4];
        a->skin = SKINS[(int)(a->seed * 1.7f) % 4];
        return;
    }
}

static void alien_fire(Game *g, Alien *a) {
    float tx = frand(120, 520), ty = frand(220, 390);
    int who = game_nearest_player(g, a->x, a->gy - 40, &tx, &ty);
    float sx = a->x + 22 * a->scale, sy = a->gy - 48 * a->scale;
    int dmg_scale = g->num_players == 1 ? 1 : 0;
    if (a->type == AL_GRUNT) {
        Proj *p = game_spawn_proj(g, sx, sy, tx, ty, 0.56f, 24, 22, 1, 4 - dmg_scale, 0x58FF58FF);
        if (p) { p->target_pl = who; p->kind = PROJ_PLASMA; p->splat = 0x48E848C0; }
    } else if (a->type == AL_LOBBER) {
        Proj *p = game_spawn_proj(g, sx, sy - 10, tx, ty, 0.48f, 130, 26, 2, 6 - dmg_scale, 0xA858FFFF);
        if (p) { p->target_pl = who; p->kind = PROJ_GOO; p->splat = 0x8048D8C0; }
    } else if (a->type == AL_BRUTE) {
        for (int k = -1; k <= 1; k++) {
            Proj *p = game_spawn_proj(g, sx, sy, clampf(tx + k * 70, 50, 590), ty,
                                      0.50f, 32, 22, 1, 5 - dmg_scale, 0x58FF58FF);
            if (p) { p->target_pl = k ? -1 : who; p->kind = PROJ_PLASMA; p->splat = 0x48E848C0; }
        }
    }
}

static int update_aliens(Game *g, float dt, int is_deli) {
    D.queue_t += dt;
    /* Process queued spawns when their cover slot is free */
    for (int i = 0; i < D.queue_n; i++) {
        if (D.queue[i].delay < 0 || D.queue_t < D.queue[i].delay) continue;
        int busy = 0;
        for (int j = 0; j < MAX_ALIENS; j++)
            if (D.aliens[j].active && D.aliens[j].slot == D.queue[i].slot) busy = 1;
        if (!busy) {
            spawn_alien(g, is_deli, D.queue[i].type, D.queue[i].slot);
            D.queue[i].delay = -1;
        }
    }

    int hostile_left = 0;
    for (int i = 0; i < D.queue_n; i++)
        if (D.queue[i].delay >= 0 && D.queue[i].type != AL_CIV) hostile_left++;

    for (int i = 0; i < MAX_ALIENS; i++) {
        Alien *a = &D.aliens[i];
        if (!a->active) continue;
        if (a->hurt > 0) a->hurt -= dt;
        a->t += dt;
        if (a->type != AL_CIV && a->state != ES_KO) hostile_left++;

        if (a->state == ES_KO) {
            a->ko_t += dt;
            a->expose = clampf(1.0f - a->ko_t * 3.0f, 0, 1);
            if (a->ko_t > 0.45f) a->active = 0;
            continue;
        }
        if (a->type == AL_CIV) {
            if (a->state == ES_RISE) {
                a->expose = ease(a->t / a->dur);
                if (a->t >= a->dur) { a->state = ES_AIM; a->t = 0; a->dur = 3.2f; }
            } else if (a->state == ES_AIM) {
                a->expose = 1;
                if (a->t >= a->dur) { a->state = ES_BACK; a->t = 0; a->dur = 0.45f; }
            } else {
                a->expose = 1.0f - ease(a->t / a->dur);
                if (a->t >= a->dur) a->active = 0;
            }
            continue;
        }
        switch (a->state) {
        case ES_DUCK:
            a->expose = 0;
            if (a->t >= a->dur) { a->state = ES_RISE; a->t = 0; a->dur = 0.35f; }
            break;
        case ES_RISE:
            a->expose = ease(a->t / a->dur);
            if (a->t >= a->dur) {
                a->state = ES_AIM; a->t = 0; a->dur = a->aim_dur;
                game_warn(g);
            }
            break;
        case ES_AIM:
            a->expose = 1;
            if (a->t >= a->dur) {
                alien_fire(g, a);
                a->state = ES_BACK; a->t = 0; a->dur = 0.35f;
            }
            break;
        case ES_BACK:
            a->expose = 1.0f - ease(a->t / a->dur);
            if (a->t >= a->dur) { a->state = ES_DUCK; a->t = 0; a->dur = frand(0.6f, 1.15f); }
            break;
        }
    }
    return hostile_left;
}

/* --------------------------------------------------------------------------
 * Giant Poisoned Bagel Boss (Act 4)
 * -------------------------------------------------------------------------- */

static void start_bagel_boss(Game *g) {
    D.bagel_hp_max = (int)(g->boss_hp_max * 0.38f);
    if (D.bagel_hp_max < 150) D.bagel_hp_max = 150;
    D.bagel_hp = D.bagel_hp_max;
    D.bstate = BG_FLOAT;
    D.bt = 0;
    D.bx = CX;
    D.by = 216;
    D.bscale = 1.0f;
    D.b_atk = 1.4f;
    D.b_lunge_cd = 7.5f;
    D.b_lunge_dmg = 0;
    D.b_phase2 = 0;
    set_act(g, DL_BAGEL_BOSS);
    char msg[48];
    snprintf(msg, sizeof msg, "GIANT %s BAGEL!", BAGEL_NAME[D.bagel_type]);
    game_banner(g, msg, 2.2f);
    sound_play(SFX_ROAR);
    game_shake(g, 10);
}

static void bagel_fire_order_attack(Game *g) {
    float px = CX, py = 320;
    int who = game_nearest_player(g, D.bx, D.by, &px, &py);
    int fast = D.b_phase2;
    int dmg_adj = g->num_players == 1 ? -1 : 0;

    if (D.bagel_type == BAGEL_EVERYTHING) {
        /* Rapid fan of sesame/poppy/garlic seeds! */
        int count = fast ? 6 : 4;
        for (int i = 0; i < count; i++) {
            float off = (i - (count - 1) * 0.5f) * 62.0f;
            Proj *p = game_spawn_proj(g, D.bx + off * 0.2f, D.by,
                                      clampf(px + off, 48, 592), clampf(py + frand(-25, 25), 180, 410),
                                      0.72f + (fast ? 0.10f : 0), 34, 19, 1, 5 + dmg_adj, 0xF5E0A8FF);
            if (p) { p->target_pl = i == count / 2 ? who : -1; p->kind = PROJ_SEED; p->splat = 0xC8A060B0; }
        }
        game_popup(g, D.bx, D.by - 88, 0xFFE698FF, "SEED BARRAGE!");
    } else if (D.bagel_type == BAGEL_PLAIN) {
        /* Globs of thick cream cheese + spinning golden butter pats! */
        int count = fast ? 4 : 3;
        for (int i = 0; i < count; i++) {
            float off = (i - (count - 1) * 0.5f) * 86.0f;
            int butter = (i % 2 == 1);
            Proj *p = game_spawn_proj(g, D.bx + off * 0.2f, D.by,
                                      clampf(px + off, 56, 584), clampf(py, 190, 400),
                                      0.62f + (fast ? 0.08f : 0), 72, butter ? 24 : 28,
                                      butter ? 1 : 2, (butter ? 6 : 7) + dmg_adj,
                                      butter ? 0xFFE858FF : 0xFFFDF0FF);
            if (p) {
                p->target_pl = i == count / 2 ? who : -1;
                p->kind = butter ? PROJ_BUTTER : PROJ_CREAM;
                p->splat = butter ? 0xFFE050C0 : 0xF8F4E8C0;
            }
        }
        game_popup(g, D.bx, D.by - 88, 0xFFFDF0FF, "BUTTER & CREAM!");
    } else if (D.bagel_type == BAGEL_BLUEBERRY) {
        /* High-arcing purple blueberry bombs! */
        int count = fast ? 5 : 4;
        for (int i = 0; i < count; i++) {
            float off = (i - (count - 1) * 0.5f) * 76.0f;
            Proj *p = game_spawn_proj(g, D.bx, D.by - 20,
                                      clampf(px + off, 50, 590), clampf(py + frand(-20, 20), 190, 405),
                                      0.60f + (fast ? 0.08f : 0), 140, 24, 1, 6 + dmg_adj, 0x6248D8FF);
            if (p) { p->target_pl = i == count / 2 ? who : -1; p->kind = PROJ_BERRY; p->splat = 0x6A38C8C8; }
        }
        game_popup(g, D.bx, D.by - 88, 0xB898FFFF, "BERRY BOMBS!");
    } else {
        /* Jalapeno Cheddar: fast spicy pepper rings + molten cheese! */
        int count = fast ? 5 : 4;
        for (int i = 0; i < count; i++) {
            float off = (i - (count - 1) * 0.5f) * 74.0f;
            int cheese = (i == count / 2);
            Proj *p = game_spawn_proj(g, D.bx + off * 0.18f, D.by,
                                      clampf(px + off, 50, 590), clampf(py, 185, 405),
                                      cheese ? 0.60f : 0.74f, cheese ? 82 : 22,
                                      cheese ? 27 : 21, cheese ? 2 : 1, (cheese ? 7 : 5) + dmg_adj,
                                      cheese ? 0xFF9C20FF : 0x36C840FF);
            if (p) {
                p->target_pl = cheese ? who : -1;
                p->kind = cheese ? PROJ_CHEESE : PROJ_JALAPENO;
                p->splat = cheese ? 0xFFA028C0 : 0x40C848B8;
            }
        }
        game_popup(g, D.bx, D.by - 88, 0x88FF60FF, "SPICY BLAST!");
    }
}

static void update_bagel_boss(Game *g, float dt) {
    D.bt += dt;
    if (D.b_hurt > 0) D.b_hurt -= dt;

    if (!D.b_phase2 && D.bagel_hp <= D.bagel_hp_max / 2) {
        D.b_phase2 = 1;
        game_banner(g, "EXTRA TOASTY! PHASE 2!", 1.8f);
        sound_play(SFX_ROAR);
    }

    if (D.bstate == BG_FLOAT) {
        float spd = D.b_phase2 ? 1.95f : 1.45f;
        D.bx = CX + sinf(D.time * spd) * 145.0f;
        D.by = 212.0f + cosf(D.time * spd * 1.5f) * 38.0f;
        D.bscale = lerpf(D.bscale, 1.0f, fminf(dt * 6, 1));
        D.b_atk -= dt;
        D.b_lunge_cd -= dt;
        if (D.b_lunge_cd <= 0) {
            D.bstate = BG_WINDUP;
            D.bt = 0;
            D.b_lunge_dmg = 0;
            game_warn(g);
            game_popup(g, D.bx, D.by - 92, 0xFF6048FF, "BAGEL ROLL!");
        } else if (D.b_atk <= 0) {
            bagel_fire_order_attack(g);
            D.b_atk = (D.b_phase2 ? 1.55f : 2.05f) + (g->num_players == 1 ? 0.65f : 0);
        }
    } else if (D.bstate == BG_WINDUP) {
        D.bx = lerpf(D.bx, CX, fminf(dt * 4, 1));
        D.by = lerpf(D.by, 224, fminf(dt * 4, 1));
        D.bscale = 1.0f + 0.55f * ease(D.bt / 2.2f);
        if (D.bt >= 2.2f) {
            D.bstate = BG_LUNGE;
            D.bt = 0;
            sound_play(SFX_SLAM);
            game_damage_team(g, g->num_players == 1 ? 10 : 14, CX, 240);
            game_shake(g, 12);
        }
    } else if (D.bstate == BG_LUNGE) {
        D.bscale = lerpf(1.55f, 1.0f, ease(D.bt / 0.55f));
        if (D.bt >= 0.55f) {
            D.bstate = BG_FLOAT;
            D.bt = 0;
            D.b_lunge_cd = D.b_phase2 ? 6.0f : 7.8f;
            D.b_atk = 1.3f;
        }
    } else if (D.bstate == BG_STUN) {
        D.bscale = lerpf(D.bscale, 1.0f, fminf(dt * 5, 1));
        D.bx += sinf(D.time * 26.0f) * 1.5f;
        if (D.bt >= 2.0f) {
            D.bstate = BG_FLOAT;
            D.bt = 0;
            D.b_lunge_cd = D.b_phase2 ? 6.5f : 8.2f;
            D.b_atk = 1.2f;
        }
    }
}

/* --------------------------------------------------------------------------
 * Independence Day Alien Mothership Boss (Act 6)
 * -------------------------------------------------------------------------- */

static void start_mothership(Game *g) {
    D.ship_start_hp = g->boss_hp;
    D.ship_hp_max = g->boss_hp;
    D.ship_hp = g->boss_hp;
    D.mstate = MS_CRUISE;
    D.mt = 0;
    D.mx = CX;
    D.my = 148;
    D.m_atk = 1.2f;
    D.m_laser_cd = 5.2f;
    D.m_spawn_cd = 0.8f;
    D.m_overdrive = 0;
    D.laser_beam_t = 0;
    D.turret_hp[0] = D.turret_hp[1] = 12 + 4 * (nplayers(g) - 1);
    D.turret_dead[0] = D.turret_dead[1] = 0;
    memset(D.ships, 0, sizeof D.ships);
    set_act(g, DL_MOTHERSHIP);
    game_banner(g, "ALIEN MOTHERSHIP!", 2.2f);
    sound_play(SFX_ROAR);
}

static void launch_mini_ships(Game *g, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_MINISHIPS && spawned < count; i++) {
        MiniShip *s = &D.ships[i];
        if (s->active) continue;
        s->active = 1;
        s->hp = s->hp_max = (g->num_players >= 3) ? 3 : 2;
        s->x = D.mx + (spawned % 2 == 0 ? -90 : 90);
        s->y = D.my + 26;
        s->home_x = 110 + i * 105;
        s->home_y = 248 + (i % 2) * 56;
        s->phase = frand(0, 6.28f);
        s->attack = frand(1.4f, 2.2f) + (g->num_players == 1 ? 0.8f : 0);
        s->hurt = 0;
        spawned++;
    }
    if (spawned > 0) {
        game_popup(g, D.mx, D.my + 42, 0x70FF88FF, "MINI SHIPS!");
        sound_play(SFX_BREACH);
    }
}

static int check_mothership_defeat(Game *g) {
    if (D.act != DL_MOTHERSHIP || g->boss_hp > 1) return 0;
    for (int i = 0; i < MAX_MINISHIPS; i++) D.ships[i].active = 0;
    sound_play(SFX_SLAM);
    game_hitstop(g, 0.12f);
    game_shake(g, 14);
    game_banner(g, "MOTHERSHIP DESTROYED!", 2.0f);
    set_act(g, DL_SHIP_EXPLODE);
    return 1;
}

static void update_mothership(Game *g, float dt) {
    if (check_mothership_defeat(g)) return;
    D.mt += dt;
    if (D.m_hurt > 0) D.m_hurt -= dt;
    if (D.laser_beam_t > 0) D.laser_beam_t -= dt;

    if (!D.m_overdrive && boss_hp_frac(g) <= 0.25f) {
        D.m_overdrive = 1;
        game_banner(g, "MOTHERSHIP OVERDRIVE!", 2.0f);
        sound_play(SFX_ROAR);
        game_shake(g, 9);
    }

    /* Repair destroyed wing turrets over time */
    for (int i = 0; i < 2; i++) {
        if (D.turret_dead[i] > 0) {
            D.turret_dead[i] -= dt;
            if (D.turret_dead[i] <= 0) {
                D.turret_hp[i] = 12 + 4 * (nplayers(g) - 1);
                game_popup(g, D.mx + (i == 0 ? -136 : 136), D.my + 18, 0xFF9840FF, "TURRET ONLINE");
            }
        }
    }

    /* Update orbiting mini alien ships */
    int alive_mini = 0;
    for (int i = 0; i < MAX_MINISHIPS; i++) {
        MiniShip *s = &D.ships[i];
        if (!s->active) continue;
        alive_mini++;
        if (s->hurt > 0) s->hurt -= dt;
        float tx = s->home_x + sinf(D.time * 2.5f + s->phase) * 72.0f;
        float ty = s->home_y + cosf(D.time * 3.2f + s->phase) * 26.0f;
        s->x = lerpf(s->x, tx, fminf(dt * 4.0f, 1));
        s->y = lerpf(s->y, ty, fminf(dt * 4.0f, 1));
        float prev = s->attack;
        s->attack -= dt;
        if (prev > 0.65f && s->attack <= 0.65f) game_warn(g);
        if (s->attack <= 0) {
            float px = frand(100, 540), py = frand(260, 400);
            int who = game_nearest_player(g, s->x, s->y, &px, &py);
            Proj *p = game_spawn_proj(g, s->x, s->y + 8, px, py,
                                      0.68f + (D.m_overdrive ? 0.10f : 0),
                                      16, 20, 1, g->num_players == 1 ? 3 : 5, 0x60FF68FF);
            if (p) { p->target_pl = who; p->kind = PROJ_SHIP_BOLT; p->splat = 0x50FF70B0; }
            s->attack = frand(1.8f, 2.7f) + (g->num_players == 1 ? 0.9f : 0);
        }
    }

    /* Launch mini UFO waves */
    D.m_spawn_cd -= dt;
    int max_mini = D.m_overdrive ? 5 : 4;
    if (D.m_spawn_cd <= 0 && alive_mini < max_mini && D.mstate != MS_STUN) {
        launch_mini_ships(g, D.m_overdrive ? 3 : 2);
        D.m_spawn_cd = D.m_overdrive ? 3.2f : 4.4f;
    }

    /* Main Mothership AI: Cruise -> Independence Day Super-Laser Charge -> Fire! */
    if (D.mstate == MS_CRUISE) {
        D.mx = CX + sinf(D.time * (D.m_overdrive ? 1.25f : 0.85f)) * 78.0f;
        D.my = 146.0f + sinf(D.time * 1.9f) * 10.0f;
        D.m_atk -= dt;
        D.m_laser_cd -= dt;

        if (D.m_atk <= 0) {
            float px = CX, py = 340;
            int who = game_nearest_player(g, D.mx, D.my, &px, &py);
            for (int i = 0; i < 2; i++) {
                if (D.turret_dead[i] > 0) continue;
                float sx = D.mx + (i == 0 ? -136 : 136), sy = D.my + 26;
                int shots = D.m_overdrive ? 2 : 1;
                for (int k = 0; k < shots; k++) {
                    float spread = (i == 0 ? -55 : 55) + (k ? (i == 0 ? -40 : 40) : 0);
                    Proj *p = game_spawn_proj(g, sx, sy,
                                              clampf(px + spread, 50, 590), py,
                                              0.68f + (D.m_overdrive ? 0.08f : 0),
                                              20, 22, 1, g->num_players == 1 ? 4 : 6, 0x48FF88FF);
                    if (p) { p->target_pl = k ? -1 : who; p->kind = PROJ_SHIP_BOLT; p->splat = 0x48FF88B0; }
                }
            }
            D.m_atk = (D.m_overdrive ? 1.45f : 1.95f) + (g->num_players == 1 ? 0.65f : 0);
        }

        if (D.m_laser_cd <= 0) {
            D.mstate = MS_CHARGE_LASER;
            D.mt = 0;
            D.m_laser_dmg = 0;
            game_warn(g);
            game_banner(g, "STOP THE SUPER LASER!", 1.8f);
        }
    } else if (D.mstate == MS_CHARGE_LASER) {
        D.mx = lerpf(D.mx, CX, fminf(dt * 3.0f, 1));
        D.my = 146.0f + sinf(D.time * 24.0f) * 2.0f;
        float charge_time = D.m_overdrive ? 2.6f : 3.0f;
        if (D.mt >= charge_time) {
            D.mstate = MS_FIRE_LASER;
            D.mt = 0;
            D.laser_beam_t = 0.85f;
            sound_play(SFX_MEGA);
            game_damage_team(g, g->num_players == 1 ? 12 : 18, CX, 320);
            game_shake(g, 16);
        }
    } else if (D.mstate == MS_FIRE_LASER) {
        if (D.mt >= 0.9f) {
            D.mstate = MS_CRUISE;
            D.mt = 0;
            D.m_laser_cd = D.m_overdrive ? 4.8f : 6.2f;
            D.m_atk = 1.3f;
        }
    } else if (D.mstate == MS_STUN) {
        D.mx += sinf(D.time * 30.0f) * 2.0f;
        if (D.mt >= 2.2f) {
            D.mstate = MS_CRUISE;
            D.mt = 0;
            D.m_laser_cd = D.m_overdrive ? 5.2f : 6.5f;
            D.m_atk = 1.3f;
        }
    }
}

/* --------------------------------------------------------------------------
 * BossDef callbacks: init, update, draw_back, draw_boss, draw_front, shoot
 * -------------------------------------------------------------------------- */

static void deli_init(Game *g) {
    memset(&D, 0, sizeof D);
    D.act = DL_CUT_INTRO;
    D.bagel_type = BAGEL_EVERYTHING;
    D.bot_bagel_pick = rand() % BAGEL_COUNT;
    D.bagel_floor_hp = (int)(g->boss_hp_max * 0.84f);
    D.ship_start_hp = (int)(g->boss_hp_max * 0.48f);
    game_banner(g, "FOREST HILLS: BAGEL INVASION", 2.8f);
}

static void deli_update(Game *g, float dt) {
    D.time += dt;
    if (g->state == ST_INTRO) return;
    if (g->state != ST_FIGHT || g->boss_dead) return;
    D.act_t += dt;

    switch (D.act) {
    case DL_CUT_INTRO:
        /* Two brisk story beats after ST_INTRO (total ~4.6s) */
        if (D.act_t >= 4.6f) {
            D.street_wave = 0;
            D.walk_z = 0.0f;
            setup_wave(g, 0, 0);
            set_act(g, DL_STREET_STOP);
            game_banner(g, "FIGHT TO THE DELI!", 1.8f);
        }
        break;

    case DL_STREET_STOP:
        if (update_aliens(g, dt, 0) == 0 && D.act_t > 1.2f) {
            if (D.street_wave == 0) {
                set_act(g, DL_STREET_WALK);
                game_banner(g, "GO! TO THE BAGEL DELI!", 1.5f);
                sound_play(SFX_JOIN);
            } else {
                set_act(g, DL_BREAK_IN);
                game_banner(g, "BREAK INTO THE DELI!", 1.5f);
                sound_play(SFX_SLAM);
                game_shake(g, 10);
                game_particles(g, CX, 250, 28, 0xC8F0FFFF, 280, 6, 280);
            }
        }
        break;

    case DL_STREET_WALK:
        D.walk_z = clampf(D.act_t / 2.2f, 0, 1);
        if (D.act_t >= 2.2f) {
            D.street_wave = 1;
            setup_wave(g, 0, 1);
            set_act(g, DL_STREET_STOP);
            game_banner(g, "ALIENS AT THE DELI!", 1.5f);
        }
        break;

    case DL_BREAK_IN:
        if (D.act_t >= 0.9f) {
            setup_wave(g, 1, 0);
            set_act(g, DL_DELI_FIGHT);
            game_banner(g, "RESCUE THE BAGEL OWNERS!", 1.8f);
        }
        break;

    case DL_DELI_FIGHT:
        if (update_aliens(g, dt, 1) == 0 && D.act_t > 1.2f) {
            set_act(g, DL_ORDER_MENU);
            sound_play(SFX_START);
            game_banner(g, "OWNERS SAVED! ORDER A BAGEL!", 2.0f);
        }
        break;

    case DL_ORDER_MENU:
        /* Auto-select after 10 seconds if nobody shoots a menu card */
        if (D.act_t >= 10.0f) {
            D.bagel_type = D.bot_bagel_pick;
            set_act(g, DL_POISON_CUT);
            sound_play(SFX_JOIN);
        }
        break;

    case DL_POISON_CUT:
        if (D.act_t >= 1.4f && D.act_t - dt < 1.4f) {
            sound_play(SFX_WARN);
            game_shake(g, 6);
            game_particles(g, CX, 248, 22, 0x52FF48FF, 220, 6, 120);
        }
        if (D.act_t >= 2.6f && D.act_t - dt < 2.6f) {
            sound_play(SFX_ROAR);
            game_shake(g, 10);
        }
        if (D.act_t >= 3.8f) start_bagel_boss(g);
        break;

    case DL_BAGEL_BOSS:
        update_bagel_boss(g, dt);
        break;

    case DL_EAT_BAGEL:
        if (D.act_t >= 2.4f) {
            set_act(g, DL_SHIP_ARRIVE);
            sound_play(SFX_ROAR);
            game_shake(g, 9);
            game_banner(g, "WATCH OUT! IN THE SKY!", 2.2f);
        }
        break;

    case DL_SHIP_ARRIVE:
        if (D.act_t >= 2.1f) start_mothership(g);
        break;

    case DL_MOTHERSHIP:
        update_mothership(g, dt);
        break;

    case DL_SHIP_EXPLODE:
        if (rand() % 3 == 0) {
            game_particles(g, D.mx + frand(-170, 170), D.my + frand(-40, 40),
                           16, rand() % 2 ? 0xFFA830FF : 0x80FF78FF, 260, 7, 140);
            game_shake(g, 6);
        }
        if (D.act_t >= 2.1f) {
            set_act(g, DL_FINALE_EAT);
            sound_play(SFX_START);
            game_banner(g, "BAGELS FOR EVERYONE!", 2.0f);
        }
        break;

    case DL_FINALE_EAT:
        if (D.act_t >= 1.6f && D.act_t - dt < 1.6f) {
            game_banner(g, "TILL WE MEET AGAIN, ALIENS!", 2.4f);
            sound_play(SFX_JOIN);
        }
        if (D.act_t >= 3.2f) {
            /* Deal the final 1 HP to enter ST_DEFEAT -> ST_WIN! */
            game_damage_boss(g, -1, g->boss_hp, CX, 240);
        }
        break;
    }
}

static void deli_draw_back(Game *g) {
    if (g->state == ST_DEFEAT || g->state == ST_WIN || D.act == DL_FINALE_EAT) {
        draw_forest_hills_street(0.75f, 0, D.time);
        return;
    }
    switch (D.act) {
    case DL_CUT_INTRO:
        if (g->state == ST_INTRO) {
            draw_forest_hills_street(0.35f, 1, D.time);
        } else if (D.act_t < 2.4f) {
            draw_deli_interior(D.time);
        } else {
            draw_forest_hills_street(0.0f, 0, D.time);
        }
        break;
    case DL_STREET_STOP:
    case DL_STREET_WALK:
    case DL_BREAK_IN:
        draw_forest_hills_street(D.walk_z, 0, D.time);
        break;
    case DL_DELI_FIGHT:
    case DL_ORDER_MENU:
    case DL_POISON_CUT:
    case DL_BAGEL_BOSS:
    case DL_EAT_BAGEL:
        draw_deli_interior(D.time);
        break;
    case DL_SHIP_ARRIVE:
    case DL_MOTHERSHIP:
    case DL_SHIP_EXPLODE:
        draw_mothership_sky(D.time, D.m_overdrive);
        break;
    }
}

static void draw_mothership_body(Game *g) {
    float x = D.mx, y = D.my;
    if (D.act == DL_SHIP_ARRIVE) {
        float u = ease(D.act_t / 2.0f);
        x = CX;
        y = lerpf(-95.0f, 148.0f, u);
    } else if (D.act == DL_SHIP_EXPLODE) {
        y += D.act_t * 18.0f;
        x += sinf(D.time * 36.0f) * 6.0f;
    }

    /* Enormous Independence Day saucer hull */
    u32 hull_dark = D.m_hurt > 0 ? 0xD8F8FFFF : 0x263244FF;
    u32 hull_mid  = D.m_hurt > 0 ? WHITE : 0x3D4E66FF;
    u32 hull_hi   = D.m_hurt > 0 ? WHITE : 0x627A9AFF;

    glow(x, y + 18, 170, col_alpha(0x48FF88FF, D.mstate == MS_CHARGE_LASER ? 0.55f : 0.22f));
    ellipse(x, y + 14, 214, 50, hull_dark);
    ellipse(x, y, 210, 44, hull_mid);
    ellipse(x, y - 16, 134, 28, hull_hi);
    ellipse(x, y - 26, 68, 16, 0x8AF0D890);

    /* Armored hull ribs & alien lights around the rim */
    for (int i = -6; i <= 6; i++) {
        float lx = x + i * 30.0f;
        float ly = y + 4.0f + fabsf((float)i) * 1.4f;
        u32 lc = ((int)(D.time * 8.0f) + i) % 3 == 0 ? 0x68FF60FF : 0x48D8FFFF;
        disc(lx, ly, 4.5f, lc);
    }

    /* Left & Right Destructible Plasma Turrets */
    for (int i = 0; i < 2; i++) {
        float tx = x + (i == 0 ? -136 : 136), ty = y + 26;
        if (D.turret_dead[i] > 0) {
            disc(tx, ty, 16, 0x1E2228FF);
            text_c(tx, ty - 7, 0.35f, 0x808890FF, "OFF");
        } else {
            disc(tx, ty, 19, 0x48586EFF);
            disc(tx, ty + 4, 11, 0x58FF78FF);
            if (D.mstate == MS_CRUISE && D.m_atk <= 0.6f) {
                float tu = clampf(1.0f - D.m_atk / 0.6f, 0, 1);
                ring(tx, ty, lerpf(34, 18, tu), tu > 0.7f ? 0xFF3830FF : 0xFFE848FF, 3);
            } else {
                ring(tx, ty, 22, 0xFFA038E0, 2);
            }
            int max_thp = 12 + 4 * (nplayers(g) - 1);
            if (D.turret_hp[i] < max_thp)
                bar(tx - 18, ty + 24, 36, 5, D.turret_hp[i] / (float)max_thp, 0xFFA038FF, 0x201818FF);
        }
    }

    /* Central Independence Day Super-Laser Core Aperture */
    float core_r = (D.mstate == MS_CHARGE_LASER || D.mstate == MS_FIRE_LASER) ? 34.0f : 24.0f;
    disc(x, y + 26, core_r + 6, 0x142228FF);
    if (D.mstate == MS_CHARGE_LASER) {
        float charge_time = D.m_overdrive ? 2.6f : 3.0f;
        float u = clampf(D.mt / charge_time, 0, 1);
        /* Converging Independence Day energy spokes! */
        for (int k = 0; k < 6; k++) {
            float a = D.time * 3.0f + k * (PI / 3.0f);
            thick_line(x + cosf(a) * (120 * (1 - u) + 26), y + 26 + sinf(a) * (46 * (1 - u) + 12),
                       x, y + 26, 3 + 4 * u, 0x78FFAAFF);
        }
        glow(x, y + 26, 54 + 42 * u, 0x60FF98A0);
        disc(x, y + 26, core_r, col_lerp(0x48FF80FF, WHITE, u));
        ring(x, y + 26, core_r + 8, 0xFF4038FF, 4);
        /* Closing Virtua Cop danger ring synced to super-laser charge */
        ring(x, y + 26, lerpf(core_r + 48, core_r + 4, u), u > 0.75f ? 0xFF3030FF : 0xFFE848FF, 3);
        /* Vertical targeting shimmer down to Forest Hills */
        rect(x - 6, y + 48, 12, 430 - (y + 48), col_alpha(0x60FF90FF, 0.20f + 0.35f * u));
        /* STOP THE LASER meter */
        float need = 56.0f + 26.0f * (nplayers(g) - 1);
        bar(x - 64, y + 72, 128, 12, D.m_laser_dmg / need, 0x60FFE0FF, 0x481018FF);
        text_c(x, y + 88, 0.48f, 0xFFE858FF, "STOP THE LASER!");
    } else if (D.mstate == MS_FIRE_LASER || D.laser_beam_t > 0) {
        float u = clampf(D.laser_beam_t / 0.85f, 0, 1);
        rect(x - 74 * u, y + 32, 148 * u, 460 - y, col_alpha(0x48FF78FF, 0.72f * u));
        rect(x - 38 * u, y + 32, 76 * u, 460 - y, col_alpha(0xB8FFD8FF, 0.90f * u));
        rect(x - 16 * u, y + 32, 32 * u, 460 - y, col_alpha(WHITE, u));
        disc(x, y + 26, core_r, WHITE);
    } else {
        disc(x, y + 26, core_r, D.mstate == MS_STUN ? 0xFFA040FF : 0x50F898FF);
        disc(x, y + 26, core_r * 0.45f, WHITE);
        ring(x, y + 26, core_r + 5, 0xFFE848D0, 3);
    }

    /* Mini alien ships */
    for (int i = 0; i < MAX_MINISHIPS; i++) {
        MiniShip *s = &D.ships[i];
        if (!s->active) continue;
        draw_mini_ufo(s->x, s->y, 1.0f, s->hurt, D.time);
        if (s->attack <= 0.65f) {
            float prog = clampf(1.0f - s->attack / 0.65f, 0, 1);
            arc_ring(s->x, s->y, 28, prog, 0xFF4038FF, 3);
            text_c(s->x, s->y - 38, 0.54f, 0xFFE868FF, "!");
        }
    }
}

static void deli_draw_boss(Game *g) {
    /* Victory / Final Celebration scene */
    if (g->state == ST_DEFEAT || g->state == ST_WIN || D.act == DL_FINALE_EAT) {
        draw_deli_owner(210, 296, 1.15f, 1, D.time);
        draw_deli_owner(430, 296, 1.15f, 1, D.time + 0.5f);
        draw_civilian(118, 366, 0.95f, 0x3E78D8FF, 0xF2C8A0FF, 1.0f, D.time, NULL);
        draw_civilian(522, 366, 0.95f, 0xE8A838FF, 0xB47A4EFF, 1.0f, D.time + 0.4f, NULL);
        /* Everyone holding/sharing the giant delicious bagel! */
        draw_bagel_art(CX, 308, 46, D.bagel_type, 0, sinf(D.time * 2.0f) * 0.15f, 0);
        return;
    }

    switch (D.act) {
    case DL_CUT_INTRO:
        if (g->state == ST_INTRO) {
            /* Beat 1: Alien saucer hovering over Forest Hills Deli! */
            float ux = CX + sinf(D.time * 2.2f) * 60.0f;
            guVector beam[4] = {{ux - 22, 118, 0}, {ux + 22, 118, 0}, {CX + 60, 250, 0}, {CX - 60, 250, 0}};
            u32 bc[4] = {0x52FF6868, 0x52FF6868, 0x52FF6814, 0x52FF6814};
            GRRLIB_NGoneFilled(beam, bc, 4);
            draw_mini_ufo(ux, 108, 1.8f, 0, D.time);
            /* Thought bubble: aliens love bagels! */
            ellipse(ux + 110, 96, 48, 28, 0xFFFFFFE8);
            draw_bagel_art(ux + 110, 96, 18, BAGEL_EVERYTHING, 0, 0, 0);
        } else if (D.act_t < 2.4f) {
            /* Beat 2: Aliens kidnapping the deli owners inside the shop */
            draw_deli_owner(260, 206, 1.0f, 0, D.time);
            draw_deli_owner(380, 206, 1.0f, 0, D.time + 0.4f);
            draw_alien_char(190, 324, 1.0f, AL_GRUNT, 1.0f, 0, D.time);
            draw_alien_char(450, 324, 1.0f, AL_LOBBER, 1.0f, 0, D.time + 1.0f);
            text_c(CX, 174, 0.56f, 0xFF6858FF, "HELP! SAVE OUR DELI!");
        } else {
            /* Beat 3: Aliens vs civilians on Austin St. */
            draw_alien_char(175, 336, 0.95f, AL_GRUNT, 1.0f, 0, D.time);
            draw_alien_char(465, 336, 0.95f, AL_BRUTE, 1.0f, 0, D.time + 0.7f);
            draw_civilian(CX, 344, 0.92f, 0x3E78D8FF, 0xF2C8A0FF, 1.0f, D.time, "DON'T SHOOT!");
        }
        break;

    case DL_STREET_STOP:
    case DL_DELI_FIGHT:
        if (D.act == DL_DELI_FIGHT) {
            /* Kidnapped deli owners ducking behind the back counter */
            draw_deli_owner(294, 208, 0.85f, 0, D.time);
            draw_deli_owner(352, 208, 0.85f, 0, D.time + 0.5f);
        }
        for (int i = 0; i < MAX_ALIENS; i++) {
            Alien *a = &D.aliens[i];
            if (!a->active || a->expose < 0.08f) continue;
            if (a->type == AL_CIV) {
                draw_civilian(a->x, a->gy, a->scale, a->coat, a->skin, a->expose, D.time + a->seed,
                              D.act == DL_DELI_FIGHT ? "OWNER!" : "CIVILIAN!");
            } else {
                draw_alien_char(a->x, a->gy, a->scale, a->type, a->expose, a->hurt, D.time + a->seed);
                if (a->state == ES_AIM) {
                    float prog = clampf(a->t / a->dur, 0, 1);
                    float ty = a->gy - 66 * a->scale;
                    arc_ring(a->x, ty, 24 * a->scale, prog, 0xFF4038FF, 3);
                    text_c(a->x, ty - 34 * a->scale, 0.58f, 0xFFE868FF, "!");
                }
                if (a->hp < a->hp_max && a->hp > 0)
                    bar(a->x - 18, a->gy - 92 * a->scale, 36, 5, a->hp / (float)a->hp_max, 0x60FF60FF, 0x301018FF);
            }
        }
        if (D.act == DL_STREET_STOP) draw_street_cover(D.street_wave);
        break;

    case DL_ORDER_MENU: {
        draw_deli_owner(CX, 146, 1.05f, 1, D.time);
        /* 4 Interactive Bagel Menu Cards */
        for (int i = 0; i < BAGEL_COUNT; i++) {
            float x0 = card_x(i);
            int hovered = 0;
            for (int p = 0; p < MAX_PLAYERS; p++) {
                if (g->pl[p].joined &&
                    g->pl[p].x >= x0 && g->pl[p].x <= x0 + CARD_W &&
                    g->pl[p].y >= CARD_Y && g->pl[p].y <= CARD_Y + CARD_H) hovered = 1;
            }
            float lift = hovered ? -6.0f : 0.0f;
            rect(x0, CARD_Y + lift, CARD_W, CARD_H, hovered ? 0x264832E8 : 0x14261CE0);
            rect_outline(x0, CARD_Y + lift, CARD_W, CARD_H, hovered ? 0xFFE848FF : 0xA8C898FF, hovered ? 4 : 2);
            draw_bagel_art(x0 + CARD_W * 0.5f, CARD_Y + 56 + lift, 34, i, 0, D.time * 0.6f + i, 0);
            text_c(x0 + CARD_W * 0.5f, CARD_Y + 100 + lift, 0.46f, 0xFFE868FF, "%s", BAGEL_NAME[i]);
            text_c(x0 + CARD_W * 0.5f, CARD_Y + 123 + lift, 0.42f, WHITE, "%s", BAGEL_SUB[i]);
        }
        break;
    }

    case DL_POISON_CUT: {
        draw_deli_owner(180, 214, 1.05f, D.act_t < 1.4f, D.time);
        /* Plate on counter */
        ellipse(CX, 274, 62, 16, WHITE);
        int poisoned = D.act_t >= 1.4f;
        float grow = D.act_t < 2.6f ? 1.0f : lerpf(1.0f, 2.75f, ease((D.act_t - 2.6f) / 1.2f));
        float by = lerpf(256.0f, 216.0f, (grow - 1.0f) / 1.75f);
        draw_bagel_art(CX, by, 30.0f * grow, D.bagel_type, poisoned, sinf(D.time * 4) * 0.2f, 0);
        if (D.act_t >= 1.1f && D.act_t < 2.6f) {
            /* Sneaky alien zapping green poison ray onto your bagel! */
            draw_alien_char(500, 178, 0.85f, AL_LOBBER, 1.0f, 0, D.time);
            if (D.act_t >= 1.4f) {
                thick_line(478, 134, CX, 252, 8, 0x52FF48D0);
                thick_line(478, 134, CX, 252, 3, WHITE);
            }
        }
        break;
    }

    case DL_BAGEL_BOSS: {
        float r = 74.0f * D.bscale;
        ellipse(D.bx, 356, r * 0.85f, 14, 0x1E362070);
        draw_bagel_art(D.bx, D.by, r, D.bagel_type, 1, sinf(D.time * 2.4f) * 0.35f, D.b_hurt);
        /* Glowing weak-point ring in the bagel hole + pre-attack volley telegraph */
        ring(D.bx, D.by, r * 0.36f, 0xFFE848EC, 3);
        if (D.bstate == BG_FLOAT && D.b_atk <= 0.55f) {
            float au = clampf(1.0f - D.b_atk / 0.55f, 0, 1);
            ring(D.bx, D.by, r + 14 * (1 - au), au > 0.7f ? 0xFF4030FF : 0xFFE848FF, 3);
        }
        if (D.bstate == BG_WINDUP) {
            float prog = clampf(D.bt / 2.2f, 0, 1);
            arc_ring(D.bx, D.by, r + 10, prog, 0xFF3830FF, 4);
            float need = 55.0f + 22.0f * (nplayers(g) - 1);
            bar(D.bx - 60, D.by + r + 14, 120, 12, D.b_lunge_dmg / need, 0xFFE040FF, 0x481018FF);
            text_c(D.bx, D.by + r + 30, 0.50f, 0xFFE858FF, "STOP IT!");
        } else if (D.bstate == BG_STUN) {
            text_c(D.bx, D.by - r - 28, 0.60f, 0x70FF88FF, "STUNNED!");
        }
        break;
    }

    case DL_EAT_BAGEL:
        draw_deli_owner(186, 224, 1.1f, 1, D.time);
        draw_deli_owner(454, 224, 1.1f, 1, D.time + 0.4f);
        draw_bagel_art(CX, 274, 52, D.bagel_type, 0, sinf(D.time * 2.5f) * 0.14f, 0);
        break;

    case DL_SHIP_ARRIVE:
    case DL_MOTHERSHIP:
    case DL_SHIP_EXPLODE:
        draw_mothership_body(g);
        break;
    }
}

static void draw_top_pill(const Game *g, const char *msg, u32 color) {
    float pad = g->safe_area ? 12.0f : 0.0f;
    float y = 60.0f + pad;
    float w = text_width(msg, 0.46f) + 28.0f;
    rect(CX - w * 0.5f, y, w, 24, 0x0B1424C8);
    rect_outline(CX - w * 0.5f, y, w, 24, col_alpha(color, 0.75f), 2);
    text_c(CX, y + 4, 0.46f, color, "%s", msg);
}

static void draw_skip_btn(const Game *g) {
    if (g->state != ST_FIGHT) return;
    float pad = g->safe_area ? 12.0f : 0.0f;
    float sx = 522.0f - pad, sy = 62.0f + pad;
    int hov = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined && g->pl[i].ir_valid &&
            g->pl[i].x >= sx - 6 && g->pl[i].x <= sx + 104 &&
            g->pl[i].y >= sy - 4 && g->pl[i].y <= sy + 30) hov = 1;
    rect(sx, sy, 98, 26, hov ? 0x264B80E0 : 0x000000A8);
    rect_outline(sx, sy, 98, 26, hov ? WHITE : 0xFFE040FF, 2);
    text_c(sx + 49, sy + 5, 0.42f, hov ? WHITE : 0xFFE040FF, "SKIP >>");
}

static void deli_draw_front(Game *g) {
    /* Story captions & phase banners */
    if (D.act == DL_CUT_INTRO) {
        if (g->state == ST_INTRO) {
            draw_caption_box(g, "FOREST HILLS, QUEENS - NYC",
                             "ALIENS LOVE NYC BAGELS & INVADED THE DELI!", 1.0f);
        } else if (D.act_t < 2.4f) {
            draw_caption_box(g, "DELI UNDER ATTACK!",
                             "THEY KIDNAPPED THE BAGEL OWNERS!", 1.0f);
        } else {
            draw_caption_box(g, "RESCUE MISSION!",
                             "FIGHT TO THE DELI - SPARE THE CIVILIANS!", 1.0f);
        }
        draw_skip_btn(g);
        return;
    }

    if (D.act == DL_ORDER_MENU) {
        int left_s = (int)ceilf(fmaxf(0, 10.0f - D.act_t));
        char hdr[40];
        snprintf(hdr, sizeof hdr, "PICK YOUR BAGEL! (%d)", left_s);
        draw_top_pill(g, hdr, 0xFFE860FF);
        draw_caption_box(g, "SHOOT A BAGEL TO ORDER!",
                         "YOUR ORDER DECIDES THE BOSS ATTACKS!", 1.0f);
        return;
    }

    if (D.act == DL_POISON_CUT) {
        if (D.act_t < 1.4f) {
            char line[48];
            snprintf(line, sizeof line, "HERE'S YOUR FRESH %s BAGEL!", BAGEL_NAME[D.bagel_type]);
            draw_caption_box(g, "DELI OWNER:", line, 1.0f);
        } else {
            draw_caption_box(g, "DELI OWNER:", "OH NO! THE ALIENS POISONED THE BAGEL!", 1.0f);
        }
        draw_skip_btn(g);
        return;
    }

    if (D.act == DL_EAT_BAGEL) {
        char hdr[40];
        if (g->heal_amount > 0) snprintf(hdr, sizeof hdr, "BAGEL SAVED! (+%d TEAM HP)", g->heal_amount);
        else strcpy(hdr, "BAGEL SAVED! (FULL HP!)");
        draw_caption_box(g, hdr, "YUM! EVERYONE EATS THE DELICIOUS BAGEL!", 1.0f);
        draw_skip_btn(g);
        return;
    }

    if (D.act == DL_SHIP_ARRIVE) {
        draw_caption_box(g, "WAIT A SECOND... LOOK UP!",
                         "THE ALIEN MOTHERSHIP IS IN THE SKY!", 1.0f);
        draw_skip_btn(g);
        return;
    }

    if (D.act == DL_FINALE_EAT || g->state == ST_DEFEAT) {
        if (D.act == DL_FINALE_EAT && D.act_t < 1.6f) {
            draw_caption_box(g, "FOREST HILLS IS SAVED!",
                             "EVERYONE EATS BAGELS AGAIN!", 1.0f);
        } else {
            draw_caption_box(g, "WALKING OUT OF THE DELI...",
                             "\"TILL WE MEET AGAIN, ALIENS!\"", 1.0f);
        }
        return;
    }

    /* Compact stage objective pill during combat */
    if (g->state == ST_FIGHT && !g->boss_dead) {
        char label[48] = "";
        if (D.act == DL_STREET_STOP) strcpy(label, D.street_wave == 0 ? "AUSTIN ST. - WATCH FOR CIVILIANS" : "FOREST HILLS DELI FRONT");
        else if (D.act == DL_STREET_WALK) strcpy(label, "WALKING TO THE DELI...");
        else if (D.act == DL_DELI_FIGHT) strcpy(label, "INSIDE THE DELI - RESCUE OWNERS!");
        else if (D.act == DL_BAGEL_BOSS) snprintf(label, sizeof label, "GIANT %s BAGEL BOSS", BAGEL_NAME[D.bagel_type]);
        else if (D.act == DL_MOTHERSHIP) strcpy(label, D.m_overdrive ? "MOTHERSHIP OVERDRIVE!" : "DEFEND FOREST HILLS SKY!");
        if (label[0]) draw_top_pill(g, label, 0xFFF2B8FF);
    }
}

/* --------------------------------------------------------------------------
 * Shooting & Hit Detection
 * -------------------------------------------------------------------------- */

static int deli_interact(Game *g, int player, float x, float y, int pressed) {
    int menu = D.act == DL_ORDER_MENU || D.act == DL_CUT_INTRO ||
               D.act == DL_POISON_CUT || D.act == DL_EAT_BAGEL || D.act == DL_SHIP_ARRIVE;
    if (!menu || !pressed) return menu;
    /* Optional skip button during cutscenes */
    float pad = g->safe_area ? 12.0f : 0.0f;
    float sx = 522.0f - pad, sy = 62.0f + pad;
    if (x >= sx - 6 && x <= sx + 104 && y >= sy - 4 && y <= sy + 30) {
        if (D.act == DL_CUT_INTRO && D.act_t < 4.6f) {
            D.act_t = 4.6f; sound_play(SFX_MENU); return 1;
        }
        if (D.act == DL_POISON_CUT && D.act_t < 3.8f) {
            D.act_t = 3.8f; sound_play(SFX_MENU); return 1;
        }
        if (D.act == DL_EAT_BAGEL && D.act_t < 2.4f) {
            D.act_t = 2.4f; sound_play(SFX_MENU); return 1;
        }
        if (D.act == DL_SHIP_ARRIVE && D.act_t < 2.1f) {
            D.act_t = 2.1f; sound_play(SFX_MENU); return 1;
        }
    }

    /* Shoot-to-Order Bagel Menu (0.45s grace period + exact crosshair hit test prevents grenade mis-orders) */
    if (D.act == DL_ORDER_MENU) {
        if (D.act_t < 0.45f) return 1;
        for (int i = 0; i < BAGEL_COUNT; i++) {
            float x0 = card_x(i);
            if (x >= x0 && x <= x0 + CARD_W && y >= CARD_Y && y <= CARD_Y + CARD_H) {
                D.bagel_type = i;
                sound_play(SFX_JOIN);
                game_popup(g, x0 + CARD_W * 0.5f, CARD_Y + 40, 0xFFE848FF, "ORDERED!");
                game_particles(g, x0 + CARD_W * 0.5f, CARD_Y + 70, 20, 0xFFE868FF, 220, 6, 160);
                set_act(g, DL_POISON_CUT);
                return 1;
            }
        }
        return 1;
    }

    return 1;
}

static int deli_shoot(Game *g, int player, float x, float y, float r, int power) {
    if (deli_interact(g, player, x, y, 0)) return HIT_NONE;
    /* Street & Deli Alien Waves (plus civilian penalty) */
    if (D.act == DL_STREET_STOP || D.act == DL_DELI_FIGHT) {
        int hit = HIT_NONE;
        for (int i = 0; i < MAX_ALIENS; i++) {
            Alien *a = &D.aliens[i];
            if (!a->active || a->state == ES_KO || a->expose < 0.25f) continue;
            float cx = a->x, cy = a->gy - 42 * a->scale * a->expose;
            float rad = 32 * a->scale + r;
            if (!hit_circle(x, y, cx, cy, rad)) continue;

            if (a->type == AL_CIV) {
                /* Don't shoot innocent NYC neighbors or the deli owners! */
                if (a->state != ES_BACK && r < 25) { /* avoid unfair splash or repeat hits while ducking */
                    if (player >= 0 && player < MAX_PLAYERS) { g->pl[player].streak = 0; g->pl[player].streak_t = 0; }
                    sound_play_at(SFX_ERROR, a->x);
                    game_damage_team(g, 5, a->x, cy);
                    game_popup(g, a->x, cy - 24, 0xFF5050FF, "CIVILIAN!");
                    a->state = ES_BACK; a->t = 0; a->dur = 0.25f;
                }
                continue;
            }

            a->hurt = 0.12f;
            if (a->state == ES_AIM) a->t = fmaxf(0, a->t - 0.45f); /* alien aim-flinch! */
            int headshot = hit_circle(x, y, a->x, a->gy - 66 * a->scale * a->expose, 18 * a->scale + r * 0.5f);
            a->hp -= headshot ? (power + 1) : power;
            if (a->hp <= 0) {
                a->state = ES_KO;
                a->ko_t = 0;
                sound_play_at(headshot ? SFX_HEADSHOT : SFX_POP, cx);
                if (headshot && player >= 0 && player < MAX_PLAYERS) g->pl[player].headshots++;
                int bar_dmg = (a->type == AL_BRUTE ? 10 : (a->type == AL_LOBBER ? 7 : 5)) + (headshot ? 3 : 0);
                deal_bar_damage(g, player, bar_dmg, D.bagel_floor_hp, cx, cy);
                game_add_score(g, player, headshot ? 300 : 120, cx, cy - 26, NULL);
                game_add_overdrive(g, headshot ? 8.0f : 3.5f);
                game_popup(g, cx, cy - 26, headshot ? 0xFFE040FF : 0x60FF70FF, headshot ? "HEADSHOT!" : "ZAPPED!");
                game_particles(g, cx, cy, 14, 0x68FF68FF, 220, 5, 220);
                if (headshot) game_hitstop(g, 0.04f);
            }
            hit = HIT_SIDE_TARGET;
            if (r < 20) return hit;
        }
        return hit;
    }

    /* Giant Poisoned Bagel Boss */
    if (D.act == DL_BAGEL_BOSS) {
        float br = 74.0f * D.bscale;
        if (!hit_circle(x, y, D.bx, D.by, br + r)) return HIT_NONE;
        int center = hit_circle(x, y, D.bx, D.by, br * 0.40f + r);
        int dmg = (center ? 9 : 5) * power;
        if (D.bstate == BG_STUN) dmg = (int)(dmg * 1.4f);
        if (r >= MEGA_RADIUS) {
            dmg += MEGA_BONUS_DMG;
            game_popup(g, x, y - 34, 0x7FE8FFFF, "MEGA!");
        }
        D.b_hurt = 0.11f;
        D.bagel_hp -= dmg;

        /* Interrupt Bagel Roll lunge! */
        if (D.bstate == BG_WINDUP) {
            D.b_lunge_dmg += dmg;
            float need = 55.0f + 22.0f * (nplayers(g) - 1);
            if (D.b_lunge_dmg >= need) {
                D.bstate = BG_STUN;
                D.bt = 0;
                D.bagel_hp -= 24;
                sound_play_at(SFX_BLOCK, D.bx);
                game_add_score(g, player, 500, D.bx, D.by - 50, NULL);
                game_add_overdrive(g, 14.0f);
                game_hitstop(g, 0.08f);
                game_popup(g, D.bx, D.by - 88, 0x70FF88FF, "BLOCKED!");
                game_particles(g, D.bx, D.by, 24, 0xFFE860FF, 280, 6, 180);
            }
        }

        /* Mirror bagel damage cleanly onto g->boss_hp down to D.ship_start_hp */
        int target_hp = D.ship_start_hp + (int)((D.bagel_hp > 0 ? D.bagel_hp : 0) / (float)D.bagel_hp_max *
                                                (D.bagel_floor_hp - D.ship_start_hp));
        int delta = g->boss_hp - target_hp;
        if (delta < 1) delta = 1;
        deal_bar_damage(g, player, delta, D.ship_start_hp, x, y);

        if (D.bagel_hp <= 0) {
            /* Giant Bagel purified! Heal team (scaled by difficulty) and start celebration! */
            int max_heal = g->difficulty == DIFF_ARCADE ? 15 : g->difficulty == DIFF_FAMILY ? 35 : 25;
            int heal = game_team_hp_max(g) - g->team_hp;
            if (heal < 0) heal = 0;
            if (heal > max_heal) heal = max_heal;
            g->team_hp += heal;
            g->heal_amount = heal;
            g->heal_flash = heal > 0 ? 2.0f : 0;
            sound_play(SFX_START);
            game_hitstop(g, 0.10f);
            game_particles(g, D.bx, D.by, 40, 0xFFE868FF, 320, 7, 160);
            game_banner(g, "BAGEL PURIFIED! DIG IN!", 2.2f);
            set_act(g, DL_EAT_BAGEL);
        }
        return center ? HIT_FLOOR_WEAK : HIT_SIDE_TARGET;
    }

    /* Independence Day Alien Mothership Boss */
    if (D.act == DL_MOTHERSHIP) {
        int hit = HIT_NONE;
        /* 1. Check Mini Alien Ships first */
        for (int i = 0; i < MAX_MINISHIPS; i++) {
            MiniShip *s = &D.ships[i];
            if (!s->active || !hit_circle(x, y, s->x, s->y, 28 + r)) continue;
            s->hurt = 0.12f;
            s->hp -= power;
            if (s->hp <= 0) {
                s->active = 0;
                sound_play_at(SFX_POP, s->x);
                game_add_score(g, player, 250, s->x, s->y - 20, NULL);
                game_add_overdrive(g, 6.0f);
                game_popup(g, s->x, s->y - 22, 0x70FF88FF, "UFO DOWN!");
                game_particles(g, s->x, s->y, 18, 0xFFA838FF, 260, 6, 160);
                deal_bar_damage(g, player, 10, 1, s->x, s->y);
            }
            hit = HIT_SIDE_TARGET;
            if (r < 20) { check_mothership_defeat(g); return hit; }
        }

        /* 2. Check closest Mothership hull weak point (Core vs Wing Turrets) so splash doesn't double-dip */
        float cx = D.mx, cy = D.my + 26;
        float core_r = (D.mstate == MS_CHARGE_LASER) ? 42.0f : 32.0f;
        int best_hull = -1; /* 0=core, 1=turret0, 2=turret1 */
        float best_d2 = 1e12f;
        if (hit_circle(x, y, cx, cy, core_r + r)) {
            float d2 = (cx - x) * (cx - x) + (cy - y) * (cy - y);
            if (D.mstate == MS_CHARGE_LASER) d2 *= 0.25f;
            best_d2 = d2; best_hull = 0;
        }
        for (int i = 0; i < 2; i++) {
            if (D.turret_dead[i] > 0) continue;
            float tx = D.mx + (i == 0 ? -136 : 136), ty = D.my + 26;
            if (hit_circle(x, y, tx, ty, 24 + r)) {
                float d2 = (tx - x) * (tx - x) + (ty - y) * (ty - y);
                if (d2 < best_d2) { best_d2 = d2; best_hull = 1 + i; }
            }
        }
        if (best_hull == 0) {
            int dmg = (D.mstate == MS_CHARGE_LASER ? 10 : (D.mstate == MS_STUN ? 12 : 7)) * power;
            if (r >= MEGA_RADIUS) {
                dmg += MEGA_BONUS_DMG;
                game_popup(g, cx, cy - 34, 0x7FE8FFFF, "MEGA!");
            }
            D.m_hurt = 0.11f;
            if (D.mstate == MS_CHARGE_LASER) {
                D.m_laser_dmg += dmg;
                float need = 56.0f + 26.0f * (nplayers(g) - 1);
                if (D.m_laser_dmg >= need) {
                    D.mstate = MS_STUN;
                    D.mt = 0;
                    dmg += 28;
                    sound_play_at(SFX_BLOCK, cx);
                    game_add_score(g, player, 700, cx, cy - 30, NULL);
                    game_add_overdrive(g, 18.0f);
                    game_hitstop(g, 0.10f);
                    game_shake(g, 12);
                    game_popup(g, cx, cy - 42, 0x70FFE8FF, "LASER STOPPED!");
                    game_particles(g, cx, cy, 32, 0x60FFE0FF, 320, 7, 140);
                }
            }
            deal_bar_damage(g, player, dmg, 1, cx, cy);
            hit = HIT_FLOOR_WEAK;
        } else if (best_hull >= 1) {
            int i = best_hull - 1;
            float tx = D.mx + (i == 0 ? -136 : 136), ty = D.my + 26;
            int dmg = 5 * power;
            D.turret_hp[i] -= power;
            D.m_hurt = 0.08f;
            if (D.turret_hp[i] <= 0) {
                D.turret_dead[i] = 8.0f;
                dmg += 20;
                sound_play_at(SFX_BLOCK, tx);
                game_add_score(g, player, 350, tx, ty - 20, NULL);
                game_add_overdrive(g, 10.0f);
                game_popup(g, tx, ty - 24, 0xFFA838FF, "TURRET DOWN!");
                game_particles(g, tx, ty, 24, 0xFF9830FF, 280, 6, 180);
            }
            deal_bar_damage(g, player, dmg, 1, tx, ty);
            hit = HIT_SIDE_TARGET;
        } else if (hit == HIT_NONE && fabsf(x - D.mx) < 190 + r && fabsf(y - D.my) < 42 + r) {
            hit = HIT_ARMOR;
        }

        /* Did the Mothership reach 1 HP? Trigger explosion -> final bagel party! */
        check_mothership_defeat(g);
        return hit;
    }

    return HIT_NONE;
}

/* --------------------------------------------------------------------------
 * Autoplay / Balance Simulator Targeting
 * -------------------------------------------------------------------------- */

static int deli_demo_target(Game *g, int which, float *x, float *y) {
    if (g->boss_dead) return 0;

    /* Order a bagel when the deli menu opens! */
    if (D.act == DL_ORDER_MENU) {
        int pick = D.bot_bagel_pick % BAGEL_COUNT;
        *x = card_x(pick) + CARD_W * 0.5f;
        *y = CARD_Y + CARD_H * 0.5f;
        return 1;
    }

    /* Pop dangerous incoming projectiles first */
    float closest = 0.35f;
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active || p->z <= closest) continue;
        closest = p->z;
        *x = p->x;
        *y = p->y;
    }
    if (closest > 0.35f && (which % 2 == 1 || closest > 0.58f)) return 1;

    /* Street / Deli aliens (NEVER aim at civilians!) */
    if (D.act == DL_STREET_STOP || D.act == DL_DELI_FIGHT) {
        for (int i = 0; i < MAX_ALIENS; i++) {
            Alien *a = &D.aliens[(i + which) % MAX_ALIENS];
            if (!a->active || a->type == AL_CIV || a->state == ES_KO || a->expose < 0.35f) continue;
            *x = a->x;
            *y = a->gy - 58 * a->scale * a->expose;
            return 1;
        }
        return 0;
    }

    /* Giant Bagel Boss */
    if (D.act == DL_BAGEL_BOSS) {
        *x = D.bx;
        *y = D.by;
        return 1;
    }

    /* Alien Mothership Boss */
    if (D.act == DL_MOTHERSHIP) {
        /* Always focus-fire the charging Independence Day Super-Laser! */
        if (D.mstate == MS_CHARGE_LASER) {
            *x = D.mx;
            *y = D.my + 26;
            return 1;
        }
        /* Player 2 helps clear mini alien ships */
        if (which % 2 == 1) {
            for (int i = 0; i < MAX_MINISHIPS; i++) {
                if (!D.ships[i].active) continue;
                *x = D.ships[i].x;
                *y = D.ships[i].y;
                return 1;
            }
        }
        /* Take down turrets or blast the central core */
        if (which % 2 == 0 && D.turret_dead[0] <= 0 && D.mstate == MS_CRUISE) {
            *x = D.mx - 136;
            *y = D.my + 26;
            return 1;
        }
        *x = D.mx;
        *y = D.my + 26;
        return 1;
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Custom Projectile Rendering (Bagel toppings + Alien lasers!)
 * -------------------------------------------------------------------------- */

static void deli_draw_proj(Game *g, const Proj *p) {
    (void)g;
    float r = p->cur_r;
    switch (p->kind) {
    case PROJ_PLASMA:
    case PROJ_SHIP_BOLT:
        glow(p->x, p->y, r * 1.6f, 0x50FF7080);
        disc(p->x, p->y, r, 0x28C840FF);
        disc(p->x, p->y, r * 0.58f, 0xC8FF90FF);
        break;
    case PROJ_GOO:
        disc(p->x, p->y, r, 0x7A38C8FF);
        disc(p->x - r * 0.2f, p->y - r * 0.2f, r * 0.55f, 0xD498FFFF);
        break;
    case PROJ_SEED:
        /* Spinning sesame / poppy / garlic seed cluster */
        ellipse(p->x, p->y, r * 1.1f, r * 0.65f, 0xE8C882FF);
        ellipse(p->x + cosf(p->spin) * r * 0.3f, p->y + sinf(p->spin) * r * 0.3f,
                r * 0.45f, r * 0.30f, 0x242028FF);
        break;
    case PROJ_CREAM:
        /* Gloppy white NYC cream cheese schmear */
        disc(p->x, p->y, r, 0xEAE4D0FF);
        disc(p->x - r * 0.15f, p->y - r * 0.15f, r * 0.78f, WHITE);
        disc(p->x + r * 0.35f, p->y + r * 0.2f, r * 0.42f, 0xFFFDF4FF);
        break;
    case PROJ_BUTTER:
        /* Spinning golden butter pat */
        rect(p->x - r * 0.85f, p->y - r * 0.65f, r * 1.7f, r * 1.3f, 0xFFE450FF);
        rect_outline(p->x - r * 0.85f, p->y - r * 0.65f, r * 1.7f, r * 1.3f, 0xD49C20FF, 2);
        break;
    case PROJ_BERRY:
        /* Plump purple blueberry bomb */
        disc(p->x, p->y, r, 0x3C2888FF);
        disc(p->x - r * 0.22f, p->y - r * 0.22f, r * 0.45f, 0x8A78F0FF);
        break;
    case PROJ_JALAPENO:
        /* Spicy green jalapeno ring */
        disc(p->x, p->y, r, 0x249830FF);
        disc(p->x, p->y, r * 0.62f, 0xB8F068FF);
        disc(p->x, p->y, r * 0.28f, 0x249830FF);
        break;
    case PROJ_CHEESE:
        /* Molten cheddar blast */
        disc(p->x, p->y, r, 0xE86C14FF);
        disc(p->x - r * 0.15f, p->y - r * 0.15f, r * 0.70f, 0xFFBC38FF);
        break;
    default:
        disc(p->x, p->y, r, p->color);
        break;
    }
}

const BossDef BOSS_DELI = {
    .name = "BAGEL INVASION",
    .tagline = "Forest Hills deli, giant bagel & UFO",
    .implemented = 1,
    .base_hp = 640,
    .hp_per_extra_player = 260,
    .init = deli_init,
    .update = deli_update,
    .draw_back = deli_draw_back,
    .draw_boss = deli_draw_boss,
    .draw_front = deli_draw_front,
    .shoot = deli_shoot,
    .interact = deli_interact,
    .demo_target = deli_demo_target,
    .draw_proj = deli_draw_proj,
};
