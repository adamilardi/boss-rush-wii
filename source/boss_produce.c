/* HUNTS POINT GROUCH - Oscar the Grouch at the Hunts Point Terminal Produce
 * Market in the Bronx, New York City!
 *
 * Setting: Early-morning peak hours at the iconic 1967 Hunts Point concrete
 * loading docks — warm sodium-vapor floodlights, numbered wholesale bays
 * (Bay 101-104), striped yellow/black dock bumpers, towering stacks of wooden
 * produce crates, a refrigerated 18-wheeler, a freight railcar on the Bronx
 * spur, and a zipping yellow Hunts Point forklift carrying bonus fresh crates!
 *
 * Boss: Oscar the Grouch pops out of his giant dented galvanized steel NYC
 * trash can, tossing juicy red tomatoes AND all sorts of NYC market produce:
 * corn on the cob, broccoli, carrots, eggplants, cabbages, pineapples, and
 * heavy striped watermelons!
 *
 * Weak points:
 *  - Oscar's fuzzy green face/head (big damage whenever popped above the rim)
 *  - His clanging steel lid (blasting it pops it spinning off for a stun!)
 *  - Mini-Can Grouches popping out of side bay trash cans (2 hits to bonk down)
 *  - Mega Watermelon Catapult wind-up: fill the STOP IT! meter to squash it!
 *  - Passing Hunts Point Forklift: shoot the golden FRESH CRATE for +10 Team HP!
 *
 * Phases: 1 (>60%), 2 ROTTEN MOOD! (<=60%), 3 SUPER GROUCHY! (<=25%).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "sound.h"

#define CX 320.0f
#define DOCK_Y 338.0f
#define MAX_MINICANS 2

/* Custom produce projectile kinds (Proj.kind) */
enum {
    PK_TOMATO = 1,
    PK_CORN,
    PK_BROCCOLI,
    PK_CARROT,
    PK_MELON,
    PK_EGGPLANT,
    PK_PINEAPPLE,
    PK_CABBAGE,
};

/* Oscar's state machine */
enum {
    OS_PEEK = 0,     /* scooting across dock, peeking out & grumbling */
    OS_DUCK_LID,     /* hiding briefly under steel lid (armor) before popping up */
    OS_THROW,        /* popped high out of can, firing tomatoes / mixed produce */
    OS_MEGA_WINDUP,  /* hoisting a colossal Bronx watermelon - STOP IT! */
    OS_STUN,         /* lid popped off / melon squashed - big bonus damage! */
    OS_DEAD,         /* sinks happily back into can, lid slams shut */
};

typedef struct {
    int active, hp, hp_max;
    float x, y, expose, t, dur, attack, hurt;
    int side; /* 0 = left bay, 1 = right bay */
} MiniCan;

typedef struct {
    int active, crate_alive;
    float x, dir, speed, hurt;
} Forklift;

static struct {
    float t;
    int phase, state;
    float st, dur, roar;
    float x, y, dir, speed;
    float pop;          /* 0 = tucked in can, 1 = popped high out */
    float lid_lift;     /* 0 = shut on can, 1 = lifted overhead, >1 = popped flying */
    float lid_pop_t;    /* >0 while lid is knocked off & spinning */
    int lid_hp, lid_hp_max;
    float hurt, mouth;
    float atk_cd, throw_sub_t;
    int throws_left, throw_mode; /* 0 = tomato barrage, 1 = mixed produce salad */
    int mega_dmg, mega_need, mega_done, last_mega_pl;
    int last_was_mega;
    MiniCan mini[MAX_MINICANS];
    float mini_cd;
    Forklift lift;
    float lift_cd;
    float dead_t;
} O;

/* Per-phase tuning (index 0 unused) */
static const float ATK_EVERY[4]   = {0, 2.2f, 1.75f, 1.35f};
static const float PROJ_SPEED[4]  = {0, 0.48f, 0.56f, 0.64f};
static const float MEGA_TIME[4]   = {0, 2.7f, 2.4f, 2.1f};
static const float MINI_EVERY[4]  = {0, 6.0f, 4.4f, 3.4f};

#define DMG_TOMATO    4
#define DMG_PRODUCE   5
#define DMG_MELON     10
#define DMG_MEGA_SLAM 16
#define HEAD_DMG      4
#define LID_HP_BASE   12
#define MEGA_NEED_BASE 46
#define MEGA_NEED_PER  20

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }
static int near2(float ax, float ay, float bx, float by, float rr) {
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr;
}

static void set_state(int st, float dur) {
    O.state = st;
    O.st = 0;
    O.dur = dur;
}

/* --------------------------------------------------------------------------
 * Hunts Point Terminal Produce Market (Bronx, NY) Backdrop
 * -------------------------------------------------------------------------- */

static void draw_crate_stack(float x, float y, float sc, u32 produce_col, int rows) {
    for (int r = 0; r < rows; r++) {
        float cw = 44 * sc, ch = 22 * sc;
        float cy = y - (r + 1) * ch;
        float cx = x + (r % 2) * 3 * sc;
        rect(cx - cw * 0.5f, cy, cw, ch, 0xB88248FF);
        rect(cx - cw * 0.5f, cy + ch * 0.42f, cw, ch * 0.14f, 0x7A5028FF);
        rect_outline(cx - cw * 0.5f, cy, cw, ch, 0x6A4420FF, 2);
        /* Peek of fresh produce spilling over the top crate */
        if (r == rows - 1) {
            for (int k = -2; k <= 2; k++)
                disc(cx + k * 7.5f * sc, cy - 2 * sc, 5.5f * sc, produce_col);
        }
    }
}

static void draw_hunts_point_bg(float t, int phase) {
    float left = -view_margin, width = SCREEN_W + 2 * view_margin;

    /* Early-morning Bronx waterfront dawn sky (warms up in later phases!) */
    u32 sky_top = phase >= 3 ? 0x261438FF : (phase == 2 ? 0x181C3EFF : 0x101830FF);
    u32 sky_bot = phase >= 3 ? 0xD85E38FF : (phase == 2 ? 0x7C4858FF : 0x425274FF);
    grad_rect(left, 0, width, 130, sky_top, sky_bot);

    /* Distant Bronx skyline + Whitestone/Throgs Neck silhouette over East River */
    for (int i = -1; i < 12; i++) {
        float bx = left + i * 74.0f;
        float bh = 22.0f + (float)((i * 37 + 19) % 34);
        rect(bx, 118 - bh, 58, bh + 12, phase >= 3 ? 0x2C1E34FF : 0x1D253AFF);
        for (int w = 0; w < 3; w++)
            if ((i + w) % 2 == 0)
                rect(bx + 8 + w * 16, 118 - bh + 7, 7, 8, 0xFFD978A0);
    }

    /* Iconic 1967 Hunts Point cantilevered steel-and-concrete warehouse canopy */
    rect(left, 96, width, 24, 0x4D5662FF);
    rect(left, 116, width, 6, 0x2E353FFF);
    /* Corrugated warehouse fascia */
    grad_rect(left, 122, width, 214, 0x7A818AFF, 0x5C636CFF);
    for (float sx = left; sx < left + width; sx += 18)
        rect(sx, 122, 2, 214, 0x4E545C70);

    /* Bold Hunts Point Terminal Produce Market overhead sign */
    rect(112, 82, 416, 36, 0x164E2BFF);
    rect_outline(112, 82, 416, 36, 0xF5D042FF, 3);
    text_c(CX, 86, 0.44f, 0xFFE860FF, "HUNTS POINT PRODUCE MARKET");
    text_c(CX, 104, 0.31f, 0xD8F8D8FF, "BRONX, NEW YORK  *  ROW A WHOLESALE");

    /* 4 Industrial numbered loading bays (Bay 101 - Bay 104) */
    static const float BAY_X[4] = {88, 242, 398, 552};
    for (int b = 0; b < 4; b++) {
        float bx = BAY_X[b];
        /* Roll-up bay door frame */
        rect(bx - 52, 152, 104, 152, 0x232830FF);
        rect_outline(bx - 52, 152, 104, 152, 0x3C444EFF, 3);
        /* Partially rolled corrugated door slats */
        float door_h = (b == 1 || b == 2) ? 38.0f : 56.0f;
        rect(bx - 48, 156, 96, door_h, 0x8E96A0FF);
        for (float sy = 164; sy < 156 + door_h; sy += 9)
            rect(bx - 48, sy, 96, 2, 0x626A74FF);
        /* Warm interior market glow inside open bays */
        grad_rect(bx - 48, 156 + door_h, 96, 148 - door_h, 0x5A4834FF, 0x2A2420FF);
        /* Stenciled bay number placard */
        rect(bx - 28, 130, 56, 18, 0xF0C838FF);
        text_c(bx, 133, 0.34f, 0x181C20FF, "BAY %d", 101 + b);
        /* Yellow & black hazard dock bumpers flanking each bay */
        for (int side = -1; side <= 1; side += 2) {
            float px = bx + side * 52 - 5;
            rect(px, 246, 10, 58, 0xF2C228FF);
            for (int st = 0; st < 5; st++)
                rect(px, 250 + st * 11, 10, 5, 0x1E2024FF);
        }
    }

    /* Parked refrigerated 18-wheeler trailer peeking into Bay 101 on far left */
    rect(left - 6, 178, 86 + view_margin, 124, 0xE6ECEFFF);
    rect(left - 6, 200, 86 + view_margin, 18, 0x288446FF);
    rect(left - 6, 218, 86 + view_margin, 6, 0xF0C838FF);
    if (view_margin > 10)
        text(left + 12, 203, 0.34f, WHITE, "BRONX FRESH");
    /* Freight railcar silhouette on the Hunts Point spur (far right) */
    rect(584, 186, 80 + view_margin, 116, 0x8A3E32FF);
    rect(584, 214, 80 + view_margin, 10, 0xD8A850FF);

    /* High-intensity warm sodium-vapor loading dock floodlights */
    for (int l = 0; l < 4; l++) {
        float lx = 88 + l * 155;
        float flick = 0.88f + 0.12f * sinf(t * 7.0f + l * 2.1f);
        rect(lx - 14, 120, 28, 8, 0x2C323AFF);
        disc(lx, 129, 7, 0xFFF2B0FF);
        glow(lx, 134, 48, col_alpha(0xFFD870FF, 0.36f * flick));
        /* Soft downward light cone */
        guVector cone[4] = {{lx - 12, 130, 0}, {lx + 12, 130, 0}, {lx + 62, 336, 0}, {lx - 62, 336, 0}};
        u32 cc[4] = {col_alpha(0xFFE490FF, 0.16f * flick), col_alpha(0xFFE490FF, 0.16f * flick),
                     0xFFE49000, 0xFFE49000};
        GRRLIB_NGoneFilled(cone, cc, 4);
    }

    /* Narrow concrete loading platform + weathered dock edge */
    grad_rect(left, 304, width, 34, 0x9A9E98FF, 0x7A7E78FF);
    rect(left, 334, width, 8, 0xE8BC2CFF); /* yellow safety curb stripe */
    for (float hx = left; hx < left + width; hx += 34)
        rect(hx, 334, 14, 8, 0x26282CFF);
    /* Asphalt loading yard foreground */
    grad_rect(left, 342, width, 140, 0x4C5058FF, 0x2D3138FF);
    for (float ax = left + 20; ax < left + width; ax += 110)
        thick_line(ax, 356, ax + 55, 356, 3, 0xE8C84860);

    /* Overflowing Hunts Point produce crates stacked along the loading dock */
    draw_crate_stack(46, 334, 1.0f, 0xE83228FF, 3);   /* red tomatoes */
    draw_crate_stack(146, 326, 0.85f, 0x389A38FF, 2); /* broccoli/greens */
    draw_crate_stack(494, 326, 0.85f, 0xF5B828FF, 2); /* golden corn/citrus */
    draw_crate_stack(594, 334, 1.0f, 0x7838B0FF, 3);  /* eggplants */
}

/* --------------------------------------------------------------------------
 * Produce Projectile Rendering (Tomatoes + 7 more NYC Market Veggies/Fruits!)
 * -------------------------------------------------------------------------- */

static void draw_produce_item(int kind, float x, float y, float r, float spin) {
    float c = cosf(spin), s = sinf(spin);
    ellipse(x + r * 0.18f, y + r * 0.42f, r * 0.85f, r * 0.42f, 0x00000048);

    switch (kind) {
    case PK_TOMATO: /* Plump glossy red tomato + green leafy calyx */
        disc(x, y, r, 0xC8201AFF);
        disc(x - r * 0.08f, y - r * 0.08f, r * 0.86f, 0xF03428FF);
        disc(x - r * 0.34f, y - r * 0.34f, r * 0.24f, 0xFF9888C8);
        /* 5-point green star stem rotating with spin */
        for (int k = 0; k < 5; k++) {
            float a = spin + k * 1.2566f;
            thick_line(x, y - r * 0.72f, x + cosf(a) * r * 0.44f, y - r * 0.72f + sinf(a) * r * 0.24f,
                       fmaxf(2.0f, r * 0.16f), 0x2E9834FF);
        }
        break;

    case PK_CORN: /* Golden ear of corn with green husk leaves */
        thick_line(x - c * r * 0.85f, y - s * r * 0.85f, x + c * r * 0.85f, y + s * r * 0.85f,
                   r * 0.88f, 0xF8D22EFF);
        thick_line(x - c * r * 0.72f, y - s * r * 0.72f, x + c * r * 0.72f, y + s * r * 0.72f,
                   r * 0.48f, 0xFFE868FF);
        /* Green husk wings at base */
        thick_line(x - c * r * 0.95f, y - s * r * 0.95f, x - c * r * 0.15f - s * r * 0.45f,
                   y - s * r * 0.15f + c * r * 0.45f, r * 0.36f, 0x3EA63CFF);
        thick_line(x - c * r * 0.95f, y - s * r * 0.95f, x - c * r * 0.15f + s * r * 0.45f,
                   y - s * r * 0.15f - c * r * 0.45f, r * 0.36f, 0x2E8A2EFF);
        break;

    case PK_BROCCOLI: /* Stalk + fluffy dark/bright green florets */
        thick_line(x, y + r * 0.15f, x - s * r * 0.65f, y + c * r * 0.85f, r * 0.45f, 0x72C052FF);
        disc(x - r * 0.45f, y - r * 0.22f, r * 0.52f, 0x1E6E28FF);
        disc(x + r * 0.45f, y - r * 0.22f, r * 0.52f, 0x1E6E28FF);
        disc(x, y - r * 0.46f, r * 0.58f, 0x2B8E36FF);
        disc(x - r * 0.18f, y - r * 0.52f, r * 0.32f, 0x48B848FF);
        break;

    case PK_CARROT: /* Fast spinning tapered orange carrot + green fronds */
        thick_line(x - c * r * 0.85f, y - s * r * 0.85f, x + c * r * 0.95f, y + s * r * 0.95f,
                   r * 0.58f, 0xF5741EFF);
        thick_line(x - c * r * 0.78f, y - s * r * 0.78f, x + c * r * 0.25f, y + s * r * 0.25f,
                   r * 0.72f, 0xFF8C2EFF);
        for (int k = -1; k <= 1; k++) {
            float a = spin + 3.14159f + k * 0.42f;
            thick_line(x - c * r * 0.75f, y - s * r * 0.75f,
                       x - c * r * 0.75f + cosf(a) * r * 0.62f, y - s * r * 0.75f + sinf(a) * r * 0.62f,
                       fmaxf(2.0f, r * 0.18f), 0x3AB440FF);
        }
        break;

    case PK_MELON: /* Heavy striped green Bronx watermelon! */
        ellipse(x, y, r * 1.12f, r * 0.94f, 0x1E6B2EFF);
        ellipse(x - r * 0.06f, y - r * 0.06f, r * 0.96f, r * 0.80f, 0x2E8E3EFF);
        for (int k = -1; k <= 1; k++) {
            float oy = k * r * 0.42f;
            thick_line(x - r * 0.85f, y + oy, x + r * 0.85f, y + oy, fmaxf(3.0f, r * 0.18f), 0x164E22FF);
        }
        disc(x - r * 0.35f, y - r * 0.32f, r * 0.22f, 0xA8F0A888);
        break;

    case PK_EGGPLANT: /* Glossy purple eggplant + green cap */
        ellipse(x, y + r * 0.12f, r * 0.74f, r * 0.98f, 0x4A1E78FF);
        ellipse(x - r * 0.08f, y + r * 0.08f, r * 0.56f, r * 0.80f, 0x6D2EA8FF);
        disc(x - r * 0.22f, y - r * 0.14f, r * 0.20f, 0xC898F8A0);
        disc(x, y - r * 0.74f, r * 0.34f, 0x308E34FF);
        thick_line(x, y - r * 0.84f, x + r * 0.18f, y - r * 1.15f, fmaxf(2.0f, r * 0.16f), 0x28782AFF);
        break;

    case PK_PINEAPPLE: /* Golden spiky pineapple + leafy crown */
        ellipse(x, y + r * 0.18f, r * 0.78f, r * 0.92f, 0xD88E1EFF);
        ellipse(x, y + r * 0.14f, r * 0.66f, r * 0.80f, 0xF6BE32FF);
        thick_line(x - r * 0.48f, y - r * 0.25f, x + r * 0.48f, y + r * 0.55f, 2, 0xA86414FF);
        thick_line(x + r * 0.48f, y - r * 0.25f, x - r * 0.48f, y + r * 0.55f, 2, 0xA86414FF);
        for (int k = -2; k <= 2; k++)
            thick_line(x, y - r * 0.62f, x + k * r * 0.28f, y - r * 1.25f + fabsf((float)k) * r * 0.14f,
                       fmaxf(2.5f, r * 0.18f), 0x2EA63EFF);
        break;

    case PK_CABBAGE: /* Crisp leafy green head of cabbage */
        disc(x, y, r, 0x389A44FF);
        disc(x - r * 0.12f, y - r * 0.10f, r * 0.82f, 0x62C85CFF);
        ring(x, y, r * 0.64f, 0xC4F4A8CC, 2);
        ring(x + r * 0.10f, y - r * 0.08f, r * 0.36f, 0xE2FFD0CC, 2);
        break;

    default:
        disc(x, y, r, 0xE83828FF);
        break;
    }
}

/* --------------------------------------------------------------------------
 * Oscar the Grouch & Trash Can Drawing
 * -------------------------------------------------------------------------- */

static void draw_trash_can(float x, float base_y, float sc, float lid_lift, float lid_spin, float hurt) {
    u32 body  = hurt > 0 ? 0xE8F4FFFF : 0x7A8692FF;
    u32 hi    = hurt > 0 ? WHITE : 0xA8B6C4FF;
    u32 dark  = 0x444E58FF;
    float w = 96 * sc, h = 112 * sc;

    ellipse(x, base_y + 6 * sc, w * 0.62f, 14 * sc, 0x00000060);
    /* Tapered galvanized steel can */
    guVector can[4] = {
        {x - w * 0.52f, base_y - h, 0},
        {x + w * 0.52f, base_y - h, 0},
        {x + w * 0.44f, base_y, 0},
        {x - w * 0.44f, base_y, 0},
    };
    u32 cc[4] = {hi, body, dark, body};
    GRRLIB_NGoneFilled(can, cc, 4);

    /* Vertical corrugated ribs */
    for (int k = -3; k <= 3; k++) {
        float rx0 = x + k * 12.5f * sc, rx1 = x + k * 10.6f * sc;
        thick_line(rx0, base_y - h + 8 * sc, rx1, base_y - 6 * sc, 3.0f * sc, k % 2 ? hi : dark);
    }
    /* Heavy steel rim & side handles */
    rect(x - w * 0.56f, base_y - h - 6 * sc, w * 1.12f, 11 * sc, hi);
    rect_outline(x - w * 0.56f, base_y - h - 6 * sc, w * 1.12f, 11 * sc, dark, 2);
    for (int side = -1; side <= 1; side += 2)
        ring(x + side * w * 0.54f, base_y - h * 0.58f, 10 * sc, dark, (int)fmaxf(2, 3 * sc));

    /* Yellow "SCRAM!" bumper sticker on the front of Oscar's can */
    if (sc >= 0.85f) {
        rect(x - 32 * sc, base_y - h * 0.52f, 64 * sc, 20 * sc, 0xF5D238FF);
        rect_outline(x - 32 * sc, base_y - h * 0.52f, 64 * sc, 20 * sc, 0x26282CFF, 2);
        text_c(x, base_y - h * 0.52f + 3 * sc, 0.36f * sc, 0x1A1E22FF, "SCRAM!");
    }

    /* Steel lid (either resting on rim, lifted like a hat, or popped spinning!) */
    float ly = base_y - h - 8 * sc - lid_lift * 92 * sc;
    float lx = x + (lid_spin != 0 ? sinf(lid_spin * 2.2f) * 32 * sc : 0);
    if (lid_lift < 1.8f) {
        ellipse(lx, ly, w * 0.58f, 12 * sc, dark);
        ellipse(lx, ly - 4 * sc, w * 0.56f, 11 * sc, hi);
        /* Top arch handle */
        thick_line(lx - 14 * sc, ly - 10 * sc, lx - 10 * sc, ly - 21 * sc, 4 * sc, dark);
        thick_line(lx + 14 * sc, ly - 10 * sc, lx + 10 * sc, ly - 21 * sc, 4 * sc, dark);
        thick_line(lx - 11 * sc, ly - 21 * sc, lx + 11 * sc, ly - 21 * sc, 4 * sc, dark);
    }
}

static void draw_oscar_face(Game *g, float x, float y, float sc, float hurt, int angry, float mouth_open, float t) {
    u32 fur_dark = hurt > 0 ? 0xD8FFD8FF : 0x387A28FF;
    u32 fur_mid  = hurt > 0 ? WHITE : 0x56A834FF;
    u32 fur_hi   = hurt > 0 ? WHITE : 0x76C846FF;

    /* Fuzzy shaggy green body & head tufts! */
    for (int k = 0; k < 10; k++) {
        float a = k * 0.6283f + sinf(t * 5 + k) * 0.06f;
        disc(x + cosf(a) * 30 * sc, y + sinf(a) * 26 * sc, 16 * sc, fur_dark);
    }
    ellipse(x, y + 4 * sc, 36 * sc, 32 * sc, fur_mid);
    for (int k = -2; k <= 2; k++)
        disc(x + k * 14 * sc, y - 22 * sc + fabsf((float)k) * 4 * sc, 12 * sc, fur_hi);

    /* Shaggy green arms */
    float wave = sinf(t * 8.0f) * 8.0f * sc;
    thick_line(x - 32 * sc, y + 18 * sc, x - 52 * sc, y + 6 * sc + wave, 14 * sc, fur_dark);
    thick_line(x + 32 * sc, y + 18 * sc, x + 52 * sc, y - 4 * sc - wave, 14 * sc, fur_mid);

    /* Big expressive eyes tracking the nearest player! */
    float px = x, py = y + 40;
    if (g) game_nearest_player(g, x, y, &px, &py);
    float dx = px - x, dy = py - y, d = sqrtf(dx * dx + dy * dy) + 0.01f;
    for (int side = -1; side <= 1; side += 2) {
        float ex = x + side * 14 * sc, ey = y - 6 * sc;
        disc(ex, ey, 11 * sc, 0xFFFDF0FF);
        disc(ex + dx / d * 4 * sc, ey + dy / d * 4 * sc, 4.5f * sc, 0x141418FF);
    }

    /* Iconic thick dark-brown bushy unibrow! */
    float tilt = angry ? 6.0f * sc : 2.5f * sc;
    thick_line(x - 28 * sc, y - 19 * sc - tilt * 0.5f, x, y - 15 * sc + tilt, 10 * sc, 0x5A3618FF);
    thick_line(x + 28 * sc, y - 19 * sc - tilt * 0.5f, x, y - 15 * sc + tilt, 10 * sc, 0x5A3618FF);
    thick_line(x - 24 * sc, y - 20 * sc - tilt * 0.5f, x, y - 17 * sc + tilt, 4 * sc, 0x7A4C24FF);
    thick_line(x + 24 * sc, y - 20 * sc - tilt * 0.5f, x, y - 17 * sc + tilt, 4 * sc, 0x7A4C24FF);

    /* Grumbling mouth (opens wide when tossing produce or shouting!) */
    float mh = (6.0f + 13.0f * clampf(mouth_open, 0, 1)) * sc;
    ellipse(x, y + 14 * sc, 20 * sc, mh, 0x3E1418FF);
    ellipse(x, y + 14 * sc + mh * 0.35f, 12 * sc, mh * 0.45f, 0xD84C58FF);
}

static void oscar_head_pos(float *hx, float *hy) {
    *hx = O.x;
    *hy = DOCK_Y - 108.0f - O.pop * 54.0f;
}

/* Title screen live preview for Hunts Point Grouch */
void produce_draw_preview(float t) {
    draw_hunts_point_bg(t, 1);
    float pop = 0.65f + 0.25f * sinf(t * 2.2f);
    float ox = CX + sinf(t * 0.9f) * 32.0f;
    draw_oscar_face(NULL, ox, DOCK_Y - 108.0f - pop * 48.0f, 1.0f, 0, 1, 0.45f + 0.3f * sinf(t * 4), t);
    draw_trash_can(ox, DOCK_Y + 2, 1.0f, 0.95f * pop, 0, 0);
    /* Flying tomatoes & produce arcing across the Bronx market preview */
    draw_produce_item(PK_TOMATO, 155 + sinf(t * 2.0f) * 28, 225 + cosf(t * 2.6f) * 16, 22, t * 3.0f);
    draw_produce_item(PK_CORN,   485 + cosf(t * 1.8f) * 24, 215 + sinf(t * 2.4f) * 18, 21, -t * 2.8f);
    draw_produce_item(PK_MELON,  215 + cosf(t * 1.3f) * 22, 300 + sinf(t * 1.9f) * 10, 24, t * 1.5f);
    draw_produce_item(PK_CARROT, 430 + sinf(t * 2.1f) * 24, 295 + cosf(t * 2.2f) * 12, 20, t * 4.2f);
}

/* --------------------------------------------------------------------------
 * Attacks & Helpers
 * -------------------------------------------------------------------------- */

static void throw_produce(Game *g, float sx, float sy, int kind, float tx, float ty, float speed_mult) {
    int hp = (kind == PK_MELON) ? 3 : (kind == PK_PINEAPPLE ? 2 : 1);
    int dmg = (kind == PK_MELON) ? DMG_MELON : (kind == PK_TOMATO ? DMG_TOMATO : DMG_PRODUCE);
    if (g->num_players == 1 && dmg > 3) dmg--;
    float r = (kind == PK_MELON) ? 38.0f : (kind == PK_PINEAPPLE || kind == PK_CABBAGE ? 30.0f : 26.0f);
    float arc = (kind == PK_MELON || kind == PK_CABBAGE) ? 130.0f
              : (kind == PK_CARROT ? 26.0f : 82.0f);
    u32 col = kind == PK_TOMATO ? 0xF03428FF
            : kind == PK_CORN ? 0xF8D22EFF
            : kind == PK_BROCCOLI ? 0x309838FF
            : kind == PK_CARROT ? 0xFF8424FF
            : kind == PK_MELON ? 0x2E8E3EFF
            : kind == PK_EGGPLANT ? 0x6D2EA8FF
            : kind == PK_PINEAPPLE ? 0xF6BE32FF : 0x62C85CFF;
    u32 splat = kind == PK_TOMATO ? 0xE82820D0
              : kind == PK_MELON ? 0xFF5070C8
              : kind == PK_EGGPLANT ? 0x7A38B8C0 : 0x68B848C0;

    float px = tx, py = ty;
    int who = game_nearest_player(g, sx, sy, &px, &py);
    Proj *p = game_spawn_proj(g, sx, sy, clampf(tx, 54, 586), clampf(ty, 180, 415),
                              PROJ_SPEED[O.phase] * speed_mult * frand(0.92f, 1.08f),
                              arc, r, hp, dmg, col);
    if (p) {
        p->kind = kind;
        p->splat = splat;
        p->target_pl = fabsf(tx - px) < 42.0f ? who : -1;
    }
}

static int pick_produce_kind(void) {
    if (O.throw_mode == 0) return PK_TOMATO; /* classic tomato barrage! */
    int pool_n = O.phase == 1 ? 5 : 8;
    static const int POOL[8] = {
        PK_TOMATO, PK_CORN, PK_BROCCOLI, PK_CARROT, PK_CABBAGE,
        PK_EGGPLANT, PK_PINEAPPLE, PK_MELON
    };
    return POOL[rand() % pool_n];
}

static void begin_oscar_attack(Game *g) {
    int roll = rand() % 100;
    if (!O.last_was_mega && roll < (O.phase == 1 ? 26 : O.phase == 2 ? 34 : 40)) {
        O.last_was_mega = 1;
        O.mega_dmg = 0;
        O.mega_need = MEGA_NEED_BASE + MEGA_NEED_PER * (nplayers(g) - 1);
        O.mega_done = 0;
        O.last_mega_pl = -1;
        O.mouth = 1.0f;
        set_state(OS_MEGA_WINDUP, MEGA_TIME[O.phase]);
        sound_play_at(SFX_ROAR, O.x);
        game_warn(g);
        game_popup(g, O.x, DOCK_Y - 190, 0xFF7058FF, "MEGA MELON!");
    } else if (roll < 56) {
        O.last_was_mega = 0;
        O.throw_mode = 0; /* Classic Oscar Tomato Barrage! */
        O.throws_left = 3 + O.phase + (nplayers(g) >= 3 ? 1 : 0);
        O.throw_sub_t = 0.25f;
        O.mouth = 1.0f;
        set_state(OS_THROW, 0);
        sound_play_at(SFX_BREACH, O.x);
        game_warn(g);
        game_popup(g, O.x, DOCK_Y - 185, 0xFF5040FF, "TOMATO TIME!");
    } else if (roll < 86) {
        O.last_was_mega = 0;
        O.throw_mode = 1; /* All Sorts of NYC Produce! */
        O.throws_left = 3 + O.phase;
        O.throw_sub_t = 0.25f;
        O.mouth = 1.0f;
        set_state(OS_THROW, 0);
        sound_play_at(SFX_BREACH, O.x);
        game_warn(g);
        static const char *const QUIPS[3] = {"EAT YOUR VEGGIES!", "PRODUCE SALAD!", "FRESH FROM THE BRONX!"};
        game_popup(g, O.x, DOCK_Y - 185, 0x80FF78FF, QUIPS[rand() % 3]);
    } else {
        /* Quick lid-duck peekaboo before popping right back up */
        O.last_was_mega = 0;
        set_state(OS_DUCK_LID, 1.05f);
        game_popup(g, O.x, DOCK_Y - 150, 0xFFE860FF, "SCRAM!");
    }
}

/* --------------------------------------------------------------------------
 * BossDef Callbacks
 * -------------------------------------------------------------------------- */

static void produce_init(Game *g) {
    memset(&O, 0, sizeof O);
    O.phase = 1;
    O.x = CX;
    O.y = DOCK_Y;
    O.dir = 1;
    O.speed = 92.0f;
    O.pop = 0.85f;
    O.lid_lift = 0.90f;
    O.lid_hp = O.lid_hp_max = LID_HP_BASE + 3 * (nplayers(g) - 1);
    O.atk_cd = 1.2f;
    O.mini_cd = 3.2f;
    O.lift_cd = 4.8f;
    set_state(OS_PEEK, 0);
    game_banner(g, "HUNTS POINT PRODUCE MARKET!", 2.8f);
}

static void update_minicans(Game *g, float dt, int fighting) {
    for (int i = 0; i < MAX_MINICANS; i++) {
        MiniCan *m = &O.mini[i];
        if (!m->active) continue;
        if (m->hurt > 0) m->hurt -= dt;
        m->t += dt;
        if (g->boss_dead) { m->active = 0; continue; }
        m->expose = clampf(m->t * 2.8f, 0, 1);
        float before = m->attack;
        m->attack -= dt;
        if (before > 0.65f && m->attack <= 0.65f) game_warn(g);
        if (m->attack <= 0 && fighting) {
            float px = frand(110, 530), py = frand(240, 400);
            game_nearest_player(g, m->x, m->y - 50, &px, &py);
            int kind = (rand() % 2 == 0) ? PK_TOMATO : PK_CARROT;
            throw_produce(g, m->x, m->y - 68, kind, px + frand(-40, 40), py, 0.92f);
            sound_play_at(SFX_POP, m->x);
            m->attack = 2.6f + (g->num_players == 1 ? 0.9f : 0.0f);
        }
        if (m->t >= m->dur) m->active = 0;
    }
    if (!fighting) return;
    O.mini_cd -= dt;
    if (O.mini_cd <= 0) {
        int cap = O.phase >= 2 ? 2 : 1;
        int cnt = 0, slot = -1;
        for (int i = 0; i < MAX_MINICANS; i++) {
            if (O.mini[i].active) cnt++;
            else if (slot < 0) slot = i;
        }
        if (cnt < cap && slot >= 0) {
            MiniCan *m = &O.mini[slot];
            memset(m, 0, sizeof *m);
            m->active = 1;
            m->side = slot;
            m->x = slot == 0 ? 112.0f : 528.0f;
            m->y = DOCK_Y + 6.0f;
            m->hp = m->hp_max = 2 + (g->num_players >= 3);
            m->dur = 7.5f;
            m->attack = 1.65f;
        }
        O.mini_cd = MINI_EVERY[O.phase] * frand(0.85f, 1.15f);
    }
}

static void update_forklift(Game *g, float dt, int fighting) {
    if (O.lift.active) {
        if (O.lift.hurt > 0) O.lift.hurt -= dt;
        O.lift.x += O.lift.dir * O.lift.speed * dt;
        if (O.lift.x < -120 || O.lift.x > 760) O.lift.active = 0;
        return;
    }
    if (!fighting) return;
    O.lift_cd -= dt;
    if (O.lift_cd <= 0) {
        O.lift.active = 1;
        O.lift.crate_alive = 1;
        O.lift.dir = (rand() & 1) ? 1.0f : -1.0f;
        O.lift.x = O.lift.dir > 0 ? -90.0f : 730.0f;
        O.lift.speed = 92.0f;
        O.lift.hurt = 0;
        O.lift_cd = 11.5f;
    }
}

static void produce_update(Game *g, float dt) {
    O.t += dt;
    if (O.hurt > 0) O.hurt -= dt;
    if (O.roar > 0) O.roar -= dt;
    if (O.mouth > 0) O.mouth = fmaxf(0, O.mouth - dt * 1.4f);
    if (O.lid_pop_t > 0) {
        O.lid_pop_t -= dt;
        if (O.lid_pop_t <= 0) O.lid_hp = O.lid_hp_max;
    }

    int fighting = g->state == ST_FIGHT && !g->boss_dead;
    update_minicans(g, dt, fighting);
    update_forklift(g, dt, fighting);

    if (g->boss_dead) {
        if (O.state != OS_DEAD) {
            set_state(OS_DEAD, 0);
            game_popup(g, O.x, DOCK_Y - 165, 0x90FF78FF, "AW, PHUUEY!");
        }
        O.dead_t += dt;
        O.pop = lerpf(O.pop, 0.0f, clampf(dt * 3.5f, 0, 1));
        O.lid_lift = lerpf(O.lid_lift, 0.0f, clampf(dt * 4.0f, 0, 1));
        return;
    }

    if (fighting) {
        int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
        if (phase != O.phase) {
            O.phase = phase;
            O.roar = 1.4f;
            O.mouth = 1.0f;
            game_shake(g, 12);
            game_hitstop(g, 0.10f);
            game_rumble(g, -1, 0.35f);
            game_banner(g, phase == 2 ? "ROTTEN MOOD!" : "SUPER GROUCHY!", 2.2f);
            sound_play(SFX_ROAR);
        }
    }

    O.st += dt;
    switch (O.state) {
    case OS_PEEK: {
        float spd = O.speed * (1.0f + 0.22f * (O.phase - 1));
        O.x += O.dir * spd * dt;
        if (O.x > 465.0f) { O.x = 465.0f; O.dir = -1; }
        if (O.x < 175.0f) { O.x = 175.0f; O.dir = 1; }
        O.pop = lerpf(O.pop, 0.85f + 0.10f * sinf(O.t * 4.0f), clampf(dt * 6, 0, 1));
        O.lid_lift = O.lid_pop_t > 0 ? 2.5f : lerpf(O.lid_lift, 0.92f, clampf(dt * 6, 0, 1));
        if (fighting && O.roar <= 0) {
            O.atk_cd -= dt;
            if (O.atk_cd <= 0) begin_oscar_attack(g);
        }
        break;
    }
    case OS_DUCK_LID: {
        O.pop = lerpf(O.pop, 0.12f, clampf(dt * 9, 0, 1));
        O.lid_lift = O.lid_pop_t > 0 ? 2.5f : lerpf(O.lid_lift, 0.05f, clampf(dt * 9, 0, 1));
        O.x += O.dir * 125.0f * dt;
        if (O.x > 465.0f) O.dir = -1;
        if (O.x < 175.0f) O.dir = 1;
        if (O.st >= O.dur) {
            set_state(OS_PEEK, 0);
            O.atk_cd = 0.45f;
        }
        break;
    }
    case OS_THROW: {
        O.pop = lerpf(O.pop, 1.05f, clampf(dt * 8, 0, 1));
        O.lid_lift = O.lid_pop_t > 0 ? 2.5f : lerpf(O.lid_lift, 1.08f, clampf(dt * 8, 0, 1));
        O.throw_sub_t -= dt;
        if (O.throw_sub_t <= 0 && fighting) {
            float hx, hy;
            oscar_head_pos(&hx, &hy);
            float px = CX, py = 320;
            game_nearest_player(g, hx, hy, &px, &py);
            float spread = (O.throws_left % 2 ? 1 : -1) * frand(15, 115);
            int kind = pick_produce_kind();
            throw_produce(g, hx + (O.throws_left % 2 ? 42 : -42), hy + 10,
                          kind, px + spread, py + frand(-35, 35), 1.0f);
            sound_play_at(SFX_POP, hx);
            O.mouth = 0.85f;
            if (--O.throws_left <= 0) {
                set_state(OS_PEEK, 0);
                O.atk_cd = ATK_EVERY[O.phase] * frand(0.85f, 1.15f);
            } else {
                O.throw_sub_t = O.phase >= 3 ? 0.24f : (O.phase == 2 ? 0.30f : 0.36f);
            }
        }
        break;
    }
    case OS_MEGA_WINDUP: {
        O.x = lerpf(O.x, CX, clampf(dt * 3.5f, 0, 1));
        O.pop = lerpf(O.pop, 1.12f, clampf(dt * 6, 0, 1));
        O.lid_lift = 2.5f; /* lid off while hoisting colossal melon! */
        O.mouth = 1.0f;
        if (!O.mega_done && O.mega_dmg >= O.mega_need) {
            O.mega_done = 1;
            game_damage_boss(g, O.last_mega_pl, 28, O.x, DOCK_Y - 160);
            game_add_score(g, O.last_mega_pl, 650, O.x, DOCK_Y - 195, "SQUASHED!");
            game_add_overdrive(g, 18.0f);
            sound_play_at(SFX_BLOCK, O.x);
            game_hitstop(g, 0.10f);
            game_shake(g, 10);
            game_rumble(g, -1, 0.25f);
            game_particles(g, O.x, DOCK_Y - 210, 28, 0xFF5070FF, 300, 6, 260);
            game_particles(g, O.x, DOCK_Y - 210, 14, 0x2E8E3EFF, 240, 5, 220);
            set_state(OS_STUN, 2.0f);
        } else if (O.st >= O.dur) {
            sound_play_at(SFX_SLAM, O.x);
            game_damage_team(g, g->num_players == 1 ? 10 : DMG_MEGA_SLAM, O.x, 320);
            game_popup(g, O.x, 260, 0xFF5050FF, "MELON SPLAT!");
            game_shake(g, 16);
            game_hitstop(g, 0.08f);
            game_particles(g, CX, 320, 30, 0xFF5070FF, 320, 7, 260);
            set_state(OS_PEEK, 0);
            O.atk_cd = ATK_EVERY[O.phase];
        }
        break;
    }
    case OS_STUN: {
        O.pop = lerpf(O.pop, 0.95f, clampf(dt * 6, 0, 1));
        O.lid_lift = 2.5f;
        if (O.st >= O.dur) {
            set_state(OS_PEEK, 0);
            O.atk_cd = 1.1f;
        }
        break;
    }
    case OS_DEAD:
        break;
    }
}

static void produce_draw_back(Game *g) {
    (void)g;
    draw_hunts_point_bg(O.t, O.phase);
}

static void draw_forklift(void) {
    if (!O.lift.active) return;
    float fx = O.lift.x, fy = DOCK_Y + 34.0f, d = O.lift.dir;
    /* Yellow Hunts Point forklift body + safety cage + forks */
    ellipse(fx, fy + 10, 44, 9, 0x00000055);
    rect(fx - 28, fy - 24, 56, 26, 0xF4BE20FF);
    rect_outline(fx - 28, fy - 24, 56, 26, 0x26282CFF, 2);
    rect(fx - 22, fy - 52, 40, 28, 0x2A303870);
    rect_outline(fx - 22, fy - 52, 40, 28, 0x202428FF, 3);
    /* Beacon light on roof */
    disc(fx, fy - 56, 5, sinf(O.t * 16) > 0 ? 0xFF8820FF : 0xFFE860FF);
    /* Wheels */
    disc(fx - 18, fy + 2, 10, 0x1E2024FF);
    disc(fx + 18, fy + 2, 10, 0x1E2024FF);
    disc(fx - 18, fy + 2, 4, 0x9098A0FF);
    disc(fx + 18, fy + 2, 4, 0x9098A0FF);
    /* Mast + Forks */
    float mx = fx + d * 30;
    rect(mx - 3, fy - 58, 6, 62, 0x2A3038FF);
    rect(d > 0 ? mx : mx - 36, fy - 4, 36, 5, 0x4A525CFF);
    /* Golden shootable Fresh Produce Crate! */
    if (O.lift.crate_alive) {
        float cx = fx + d * 48, cy = fy - 24;
        glow(cx, cy, 34, col_alpha(0xFFE848FF, 0.45f + 0.2f * sinf(O.t * 8)));
        rect(cx - 20, cy - 18, 40, 34, O.lift.hurt > 0 ? WHITE : 0xE6A834FF);
        rect_outline(cx - 20, cy - 18, 40, 34, 0xFFE860FF, 3);
        disc(cx - 8, cy - 20, 6, 0xF03428FF);
        disc(cx + 2, cy - 22, 6, 0x58D048FF);
        disc(cx + 10, cy - 20, 6, 0xFF8C28FF);
        text_c(cx, cy - 42, 0.42f, 0x90FF88FF, "+HP CRATE");
    }
}

static void produce_draw_boss(Game *g) {
    /* Mini-can side grouches behind Oscar */
    for (int i = 0; i < MAX_MINICANS; i++) {
        MiniCan *m = &O.mini[i];
        if (!m->active) continue;
        float mx = m->x, my = m->y;
        draw_oscar_face(g, mx, my - 68.0f - m->expose * 22.0f, 0.56f, m->hurt, 1,
                        m->attack < 0.65f ? 0.9f : 0.25f, O.t + i * 2.0f);
        draw_trash_can(mx, my, 0.60f, 0.65f * m->expose, 0, m->hurt);
        if (m->attack < 0.65f) {
            float prog = clampf(1.0f - m->attack / 0.65f, 0, 1);
            arc_ring(mx, my - 88, 24, prog, 0xFF4038FF, 3);
            text_c(mx, my - 122, 0.54f, 0xFFE860FF, "!");
        }
        if (m->hp < m->hp_max)
            bar(mx - 18, my - 116, 36, 4, m->hp / (float)m->hp_max, 0x80FF60FF, 0x301018FF);
    }

    /* Main Boss: Oscar the Grouch + his giant Bronx trash can! */
    float hx, hy;
    oscar_head_pos(&hx, &hy);
    if (O.pop > 0.14f) {
        draw_oscar_face(g, hx, hy, 1.06f, O.hurt, O.phase >= 2 || O.state == OS_MEGA_WINDUP,
                        O.mouth, O.t);
    }
    draw_trash_can(O.x, DOCK_Y + 4, 1.06f, O.lid_lift, O.lid_pop_t > 0 ? O.t * 5.0f : 0, O.hurt);

    /* Adorable little orange worm pal peeking over the rim of Oscar's can! */
    if (!g->boss_dead) {
        float wx = O.x - 42, wy = DOCK_Y - 118 + sinf(O.t * 4.5f) * 3.0f;
        thick_line(wx, wy + 12, wx - 5, wy, 7, 0xFF8838FF);
        disc(wx - 5, wy - 2, 4.5f, 0xFFA048FF);
        disc(wx - 7, wy - 3, 1.4f, BLACK);
        disc(wx - 3, wy - 3, 1.4f, BLACK);
    }

    /* Colossal Bronx Watermelon hoisted overhead during OS_MEGA_WINDUP */
    if (O.state == OS_MEGA_WINDUP && !g->boss_dead) {
        float u = clampf(O.st / fmaxf(O.dur, 0.1f), 0, 1);
        float mr = lerpf(32.0f, 54.0f, ease(u));
        float mx = O.x, my = hy - 58.0f - 10.0f * sinf(O.t * 14.0f);
        draw_produce_item(PK_MELON, mx, my, mr, sinf(O.t * 8.0f) * 0.2f);
        ring(mx, my, mr + 8 + 4 * sinf(O.t * 20), u > 0.72f ? 0xFF3830FF : 0xFFE848FF, 4);
        arc_ring(mx, my, mr + 14, u, 0xFF3830FF, 3);
        bar(O.x - 64, my - mr - 24, 128, 11, O.mega_dmg / (float)O.mega_need, 0x60FF90FF, 0x481018FF);
        text_c(O.x, my - mr - 44, 0.56f, 0xFFE858FF, "SQUASH IT!");
    }

    /* Weak-point ring on Oscar's fuzzy head when exposed */
    if (!g->boss_dead && g->state == ST_FIGHT && O.pop > 0.35f) {
        float pulse = 0.5f + 0.5f * sinf(O.t * 8.0f);
        ring(hx, hy, 42 + pulse * 4, O.state == OS_STUN ? 0x60FF90EE : 0xFFE040D8, 3);
        if (O.state == OS_STUN) {
            text_c(hx, hy - 58, 0.60f, 0x60FF90FF, "STUNNED! x2");
            for (int k = 0; k < 3; k++) {
                float a = O.t * 6 + k * 2.1f;
                spr(SPR_SPARK, hx + cosf(a) * 34, hy - 34 + sinf(a) * 8, 7, 1, a, 0xFFE040FF);
            }
        }
    }
}

static void produce_draw_front(Game *g) {
    draw_forklift();
    float pad = g->safe_area ? 12.0f : 0.0f;
    if (g->state == ST_FIGHT && !g->boss_dead) {
        const char *status = O.phase == 3 ? "BRONX MARKET: SUPER GROUCHY!"
                           : O.phase == 2 ? "BRONX MARKET: ROTTEN MOOD!"
                                          : "HUNTS POINT PRODUCE MARKET";
        float w = text_width(status, 0.44f) + 26.0f;
        rect(CX - w * 0.5f, 60.0f + pad, w, 24, 0x0B1E14CC);
        rect_outline(CX - w * 0.5f, 60.0f + pad, w, 24, 0xF5D042CC, 2);
        text_c(CX, 64.0f + pad, 0.44f, 0xFFE868FF, "%s", status);
    }
}

static void produce_draw_proj(Game *g, const Proj *p) {
    (void)g;
    draw_produce_item(p->kind, p->x, p->y, p->cur_r, p->spin * 1.6f);
    if (p->hp > 1) {
        for (int k = 0; k < p->hp; k++)
            disc(p->x - (p->hp - 1) * 5 + k * 10, p->y - p->cur_r - 10, 3.2f, 0xFFE848FF);
    }
}

/* --------------------------------------------------------------------------
 * Shooting & Hit Detection
 * -------------------------------------------------------------------------- */

static int produce_shoot(Game *g, int player, float x, float y, float r, int power) {
    int result = HIT_NONE;

    /* 1. Passing Hunts Point Forklift golden Fresh Produce Crate (+10 Team HP!) */
    if (O.lift.active && O.lift.crate_alive) {
        float cx = O.lift.x + O.lift.dir * 48.0f, cy = DOCK_Y + 10.0f;
        if (near2(cx, cy, x, y, 26.0f + r)) {
            O.lift.crate_alive = 0;
            O.lift.hurt = 0.14f;
            int cap = game_team_hp_max(g);
            int heal = cap - g->team_hp;
            if (heal > 10) heal = 10;
            if (heal < 0) heal = 0;
            g->team_hp += heal;
            if (heal > 0) { g->heal_amount = heal; g->heal_flash = 1.6f; }
            sound_play_at(SFX_RESCUE, cx);
            char msg[32];
            if (heal > 0) snprintf(msg, sizeof msg, "FRESH SNACK! +%d HP", heal);
            else strcpy(msg, "FRESH BONUS! +400");
            game_add_score(g, player, 400, cx, cy - 26, msg);
            game_add_overdrive(g, 14.0f);
            game_particles_k(g, cx, cy, 16, 0x80FF78FF, 240, 5, 140, PK_STAR);
            return HIT_SIDE_TARGET;
        }
    }

    /* 2. Side Bay Mini-Can Grouches */
    for (int i = 0; i < MAX_MINICANS; i++) {
        MiniCan *m = &O.mini[i];
        if (!m->active || m->expose < 0.25f) continue;
        float mx = m->x, my = m->y - 82.0f;
        if (!near2(mx, my, x, y, 30.0f + r)) continue;
        m->hurt = 0.12f;
        m->hp -= power;
        game_damage_boss(g, player, 2 * power, mx, my);
        if (m->hp <= 0) {
            m->active = 0;
            sound_play_at(SFX_POP, mx);
            game_damage_boss(g, player, 8, mx, my);
            game_add_score(g, player, 250, mx, my - 26, "BONKED!");
            game_add_overdrive(g, 8.0f);
            game_particles(g, mx, my, 14, 0x70E848FF, 220, 5, 220);
            game_spark(g, mx, my, 34);
        }
        result = HIT_SIDE_TARGET;
        if (r < 20) return result;
    }

    if (O.state == OS_DEAD) return result;

    float hx, hy;
    oscar_head_pos(&hx, &hy);

    /* 3. Mega Watermelon hoisted overhead during OS_MEGA_WINDUP! */
    if (O.state == OS_MEGA_WINDUP) {
        float u = clampf(O.st / fmaxf(O.dur, 0.1f), 0, 1);
        float mr = lerpf(32.0f, 54.0f, ease(u));
        float mx = O.x, my = hy - 58.0f;
        if (near2(mx, my, x, y, mr + 8 + r)) {
            int dmg = 6 * power;
            game_damage_boss(g, player, dmg, mx, my);
            O.mega_dmg += dmg;
            O.last_mega_pl = player;
            O.hurt = 0.10f;
            game_particles(g, x, y, 8, 0xFF5070FF, 200, 4, 200);
            return HIT_WEAK;
        }
    }

    /* 4. Oscar's exposed fuzzy head! */
    if (O.pop > 0.30f && near2(hx, hy, x, y, 42.0f + r)) {
        int mult = (O.state == OS_STUN) ? 2 : 1;
        int dmg = HEAD_DMG * power * mult;
        game_damage_boss(g, player, dmg, hx, hy);
        O.hurt = 0.10f;
        O.mouth = 0.7f;
        if (O.state == OS_MEGA_WINDUP) { O.mega_dmg += dmg; O.last_mega_pl = player; }
        game_particles(g, hx, hy, 8, 0x76C846FF, 180, 4, 180);
        return HIT_WEAK;
    }

    /* 5. Oscar's steel lid: blast it off when lifted or hiding! */
    if (O.lid_pop_t <= 0 && O.lid_lift < 1.8f) {
        float ly = DOCK_Y + 4 - 112 * 1.06f - 8 * 1.06f - O.lid_lift * 92 * 1.06f;
        if (fabsf(x - O.x) < 58.0f + r && fabsf(y - ly) < 18.0f + r) {
            O.lid_hp -= power;
            O.hurt = 0.08f;
            game_particles(g, x, ly, 6, 0xD0DCE8FF, 200, 3, 240);
            if (O.lid_hp <= 0) {
                O.lid_pop_t = 6.5f;
                sound_play_at(SFX_SHIELD_BREAK, O.x);
                game_damage_boss(g, player, 14, O.x, ly);
                game_add_score(g, player, 400, O.x, ly - 24, "LID POPPED!");
                game_add_overdrive(g, 14.0f);
                game_hitstop(g, 0.07f);
                if (O.state == OS_DUCK_LID || O.state == OS_PEEK) set_state(OS_STUN, 1.5f);
                return HIT_WEAK;
            }
            if (O.state == OS_DUCK_LID) return HIT_ARMOR;
            game_damage_boss(g, player, 2 * power, O.x, ly);
            return HIT_SIDE_TARGET;
        }
    }

    /* 6. Steel trash can body = armor ("CLANG!") */
    if (result == HIT_NONE && fabsf(x - O.x) < 52.0f + r && y > DOCK_Y - 120.0f && y < DOCK_Y + 8.0f) {
        return HIT_ARMOR;
    }
    return result;
}

/* --------------------------------------------------------------------------
 * Autoplay / Balance Simulator Targeting
 * -------------------------------------------------------------------------- */

static int produce_demo_target(Game *g, int which, float *x, float *y) {
    if (g->boss_dead) return 0;

    /* Odd bots prioritize popping incoming tomatoes/watermelons! */
    float bz = -1;
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        if (p->z > bz && (which % 2 == 1 || p->hp > 1 || p->z > 0.55f)) {
            bz = p->z;
            *x = p->x;
            *y = p->y;
        }
    }
    if (bz >= 0) return 1;

    /* Shoot passing forklift fresh crate if team HP < 85 */
    if (O.lift.active && O.lift.crate_alive && g->team_hp < game_team_hp_max(g) - 10) {
        float cx = O.lift.x + O.lift.dir * 48.0f;
        if (cx > 60 && cx < 580) { *x = cx; *y = DOCK_Y + 10.0f; return 1; }
    }

    /* Interrupt Mega Watermelon Windup! */
    float hx, hy;
    oscar_head_pos(&hx, &hy);
    if (O.state == OS_MEGA_WINDUP) { *x = O.x; *y = hy - 58.0f; return 1; }

    /* Clear side mini-can grouches */
    for (int i = 0; i < MAX_MINICANS; i++) {
        MiniCan *m = &O.mini[(i + which) % MAX_MINICANS];
        if (m->active && m->expose > 0.4f) { *x = m->x; *y = m->y - 82.0f; return 1; }
    }

    /* Aim at Oscar's fuzzy head when peeking */
    if (O.pop > 0.35f) {
        *x = hx + O.dir * 16.0f;
        *y = hy;
        return 1;
    }
    return 0;
}

const BossDef BOSS_PRODUCE = {
    .name = "HUNTS POINT GROUCH",
    .tagline = "Oscar throws Bronx market produce!",
    .implemented = 1,
    .base_hp = 620,
    .hp_per_extra_player = 320,
    .init = produce_init,
    .update = produce_update,
    .draw_back = produce_draw_back,
    .draw_boss = produce_draw_boss,
    .draw_front = produce_draw_front,
    .shoot = produce_shoot,
    .demo_target = produce_demo_target,
    .draw_proj = produce_draw_proj,
};
