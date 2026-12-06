/* DEAD WHEELS: OLD MAN GRINDZ - a zombie skatepark session at the Flushing
 * Meadows skatepark, Queens.
 *
 * A horde of goofy zombie riders of all ages (mostly old-timers: grandpa on a
 * longboard, grandma on a mobility kick scooter, cardigan skaters, plus adult
 * men and women on boards and BMX bikes and small, fast kid zombies on
 * scooters) roll across the plaza toward you, grinding ledges, jumping the
 * stairs and launching off the kicker. Shoot a rider to knock them off their
 * ride (2 hits for adults, 3 for the tough old-timers, 1 for kids; ANY hit
 * knocks an airborne rider off). A rider who reaches the front costs team HP.
 * Some riders throw their skateboard, bike wheel or scooter handlebar
 * spinning at the screen: pop it like ink.
 *
 * The boss, OLD MAN GRINDZ, a giant elderly zombie pro on an oversized
 * longboard, cruises in front of the bank. Weak points: his HEAD and the two
 * big WHEELS of his board (break a wheel and he wobbles, stunned). Attacks:
 *   BIG BOARD THROW  - lifts a giant board overhead (target marker), then
 *                      throws it: a tough projectile, shoot it down.
 *   BANK-LAUNCH SLAM - rolls up the bank and launches high, then hangs over
 *                      a red landing zone. Fill the BAIL HIM! meter (double
 *                      damage while he's airborne) or he slams down on you.
 *   SKATE SESH       - whistles up a pack of riders dropping in off the bank.
 * Phases: 1 (>60%), 2 GNARLY! (<=60%), 3 DEAD MAN'S SESSION! (<=25%: double
 * board throws, bigger packs, faster everything).
 */
#include <math.h>
#include <stdlib.h>
#include "game.h"

#define FLOOR_Y 300.0f     /* back edge of the plaza (foot of the bank) */
#define FRONT_Y 470.0f     /* riders reaching this line hit the team */
#define MAX_RIDERS 12
#define CRUISE_Y 312.0f
#define GRAV 650.0f

typedef struct { float x, y, c, s, sc, dir; } Pose;

enum { V_BOARD, V_LONGBOARD, V_BMX, V_SCOOTER, V_MOBILITY };
enum { HAIR_TUFT, HAIR_BUN, HAIR_SHORT, HAIR_LONG, HAIR_CAP };
enum { PK_BOARD = 1, PK_WHEEL, PK_BAR, PK_BIGBOARD };

typedef struct {
    float h;               /* standing height in px at perspective scale 1 */
    u32 skin, shirt, pants, hair, ride;
    int hair_style, vehicle, hp, cardigan, skirt, glasses;
    float speed;
} RiderType;

static const RiderType TYPES[] = {
    /* grandpa on a longboard */
    {74, 0x9CC08AFF, 0x8A5A3CFF, 0x5A5F6AFF, 0xDADADAFF, 0x2E7D5AFF, HAIR_TUFT, V_LONGBOARD, 3, 1, 0, 1, 70},
    /* grandma on a mobility-style kick scooter */
    {64, 0xA8C49AFF, 0xA04C9CFF, 0x6A4A8AFF, 0xE8E8E8FF, 0xD03030FF, HAIR_BUN, V_MOBILITY, 3, 1, 1, 1, 58},
    /* old guy in a grey cardigan on a skateboard */
    {72, 0x94B884FF, 0x8E9098FF, 0x3E4A5AFF, 0xBDBDBDFF, 0xE0A020FF, HAIR_SHORT, V_BOARD, 3, 1, 0, 0, 78},
    /* man on a BMX, red hoodie */
    {72, 0x8FB57EFF, 0xD04040FF, 0x30406AFF, 0x302820FF, 0x2A2A2AFF, HAIR_SHORT, V_BMX, 2, 0, 0, 0, 112},
    /* woman skater, teal jacket, ginger hair */
    {68, 0x9ABF88FF, 0x30A0A0FF, 0x404040FF, 0xC07030FF, 0x8040C0FF, HAIR_LONG, V_BOARD, 2, 0, 0, 0, 98},
    /* woman on a BMX, yellow top */
    {68, 0xA2C690FF, 0xF0A020FF, 0x3A3A5AFF, 0x503020FF, 0x1060D0FF, HAIR_LONG, V_BMX, 2, 0, 0, 0, 112},
    /* kid on a scooter, lime shirt, blue cap */
    {44, 0xA8D090FF, 0x50D040FF, 0x3060A0FF, 0x2050D0FF, 0xFF6020FF, HAIR_CAP, V_SCOOTER, 1, 0, 0, 0, 150},
    /* kid on a scooter, pink shirt, pigtails */
    {42, 0xB0D49AFF, 0xFF60A0FF, 0x504080FF, 0x6A3A1AFF, 0x20C0C0FF, HAIR_BUN, V_SCOOTER, 1, 0, 0, 0, 155},
};
static const int TYPE_WEIGHT[] = {3, 3, 3, 2, 2, 2, 2, 1}; /* mostly old-timers */
#define NUM_TYPES (int)(sizeof TYPES / sizeof TYPES[0])

/* Obstacles: footprint on the floor (x0..x1, y0..y1) and height. */
enum { OB_LEDGE, OB_STAIRS, OB_KICKER, OB_MANUAL };
typedef struct { int kind; float x0, x1, y0, y1, h; } Obstacle;
static const Obstacle OBS[] = {
    {OB_LEDGE, 60, 220, 336, 352, 16},
    {OB_LEDGE, 430, 600, 356, 374, 18},
    {OB_STAIRS, 255, 370, 318, 356, 22},
    {OB_MANUAL, 150, 300, 392, 408, 8},
    {OB_KICKER, 470, 540, 398, 420, 22},
};
#define NUM_OBS (int)(sizeof OBS / sizeof OBS[0])

enum { R_OFF, R_ROLL, R_TUMBLE };
typedef struct {
    int state, type, hp, thrower, thrown, wp, obs_used;
    float x, y, z, vz, t, dir, speed;
    float tx[2], ty[2];          /* waypoints */
    float start_y, throw_frac, hurt, grind_fx;
    float tum_vx, tum_rot, ride_x, ride_y, ride_vx, ride_rot;  /* tumble */
    float wob;
} Rider;

enum { B_CRUISE, B_THROW, B_LAUNCH, B_HANG, B_DROP, B_RECOVER, B_RETURN, B_BAIL, B_STUN, B_SUMMON, B_DEAD };

static struct {
    float t;
    int phase, state;
    float st, dur, atk_timer, roar;
    float x, y, z, dir, speed;
    float fx, fy;               /* lerp from */
    float tx, ty;               /* target (slam landing / throw aim) */
    int wheel_hp[2];
    float wheel_regrow[2], hurt, spin;
    int slam_dmg, slam_need, throws_left;
    float rider_timer;
    Rider r[MAX_RIDERS];
} B;

/* per-phase tuning (index 0 unused) */
static const float ATK_EVERY[4] = {0, 2.6f, 2.0f, 1.6f};
static const float THROW_T[4] = {0, 1.3f, 1.1f, 0.95f};
static const float HANG_T[4] = {0, 1.9f, 1.7f, 1.5f};
static const float RIDER_EVERY[4] = {0, 1.15f, 1.0f, 0.9f};
static const int RIDER_CAP[4] = {0, 6, 7, 8};
static const float THROW_P[4] = {0, 0.30f, 0.38f, 0.45f};
static const float ITEM_SPEED[4] = {0, 0.50f, 0.56f, 0.62f};
static const int SESH_SIZE[4] = {0, 2, 3, 4};

#define DMG_FRONT 3
#define DMG_ITEM 4
#define DMG_BIGBOARD 12
#define DMG_SLAM 16
#define HEAD_DMG 4
#define WHEEL_DMG 3
#define RIDER_HIT_DMG 1
#define RIDER_KO_DMG 2
#define AIR_KO_BONUS 4
#define WHEEL_HP 6
#define SLAM_NEED_BASE 44
#define SLAM_NEED_PER_PLAYER 16

static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static int nplayers(Game *g) { return g->num_players < 1 ? 1 : g->num_players; }
static float persp(float y) { return lerpf(0.75f, 1.45f, clampf((y - FLOOR_Y) / (480 - FLOOR_Y), 0, 1.2f)); }
static void set_state(int s, float dur) { B.state = s; B.st = 0; B.dur = dur; }

/* ------------------------------------------------------------ pose helpers */
static void pp(const Pose *p, float lx, float ly, float *ox, float *oy) {
    *ox = p->x + p->dir * p->sc * (lx * p->c - ly * p->s);
    *oy = p->y + p->sc * (lx * p->s + ly * p->c);
}
static void pline(const Pose *p, float ax, float ay, float bx, float by, float w, u32 col) {
    float x1, y1, x2, y2;
    pp(p, ax, ay, &x1, &y1); pp(p, bx, by, &x2, &y2);
    thick_line(x1, y1, x2, y2, w * p->sc, col);
}
static void pdisc(const Pose *p, float lx, float ly, float r, u32 col) {
    float x, y;
    pp(p, lx, ly, &x, &y);
    disc(x, y, r * p->sc, col);
}
static void pring(const Pose *p, float lx, float ly, float r, u32 col, int th) {
    float x, y;
    pp(p, lx, ly, &x, &y);
    ring(x, y, r * p->sc, col, th);
}
static void ptri(const Pose *p, float ax, float ay, float bx, float by, float cx, float cy, u32 col) {
    guVector v[3];
    float x, y;
    pp(p, ax, ay, &x, &y); v[0] = (guVector){x, y, 0};
    pp(p, bx, by, &x, &y); v[1] = (guVector){x, y, 0};
    pp(p, cx, cy, &x, &y); v[2] = (guVector){x, y, 0};
    u32 c[3] = {col, col, col};
    GRRLIB_NGoneFilled(v, c, 3);
}
static Pose mkpose(float x, float y, float ang, float sc, float dir) { return (Pose){x, y, cosf(ang), sinf(ang), sc, dir}; }

/* ------------------------------------------------------------- drawing kit */
static float deck_height(int v) {
    switch (v) { case V_BMX: return 12; case V_MOBILITY: return 9; case V_LONGBOARD: return 7; case V_SCOOTER: return 5; default: return 6; }
}

static void draw_vehicle(const Pose *p, int v, u32 col, int wheels_ok_mask) {
    u32 wheel = 0xF0E6B0FF, metal = 0xC8CED6FF, black = 0x1C1C1CFF;
    switch (v) {
    case V_BOARD:
        pline(p, -17, -4, 17, -4, 3.5f, col);
        pline(p, 17, -4, 21, -7.5f, 3, col);
        pline(p, -17, -4, -21, -7.5f, 3, col);
        pline(p, -11, -3, -11, -1, 2, metal); pline(p, 11, -3, 11, -1, 2, metal);
        pdisc(p, -11, -1, 2.6f, wheel); pdisc(p, 11, -1, 2.6f, wheel);
        break;
    case V_LONGBOARD:
        pline(p, -26, -5, 26, -5, 4.5f, col);
        pline(p, -24, -5.8f, 24, -5.8f, 1.2f, 0xFFFFFF60);
        pline(p, -18, -3, -18, -1.5f, 2.5f, metal); pline(p, 18, -3, 18, -1.5f, 2.5f, metal);
        if (wheels_ok_mask & 1) pdisc(p, -18, -1.5f, 3.4f, wheel);
        if (wheels_ok_mask & 2) pdisc(p, 18, -1.5f, 3.4f, wheel);
        break;
    case V_BMX:
        for (int s = -1; s <= 1; s += 2) {
            pring(p, s * 15, -10, 10, black, 3);
            pline(p, s * 15 - 7, -10, s * 15 + 7, -10, 0.8f, metal);
            pline(p, s * 15, -17, s * 15, -3, 0.8f, metal);
        }
        pline(p, -15, -10, -3, -12, 2.5f, col);
        pline(p, -3, -12, -5, -26, 2.5f, col);
        pline(p, -5, -26, 10, -24, 2.5f, col);
        pline(p, -3, -12, 10, -24, 2.5f, col);
        pline(p, 10, -24, 15, -10, 2.5f, col);
        pline(p, 10, -24, 11, -31, 2, metal);
        pline(p, 8, -31, 14, -32, 2.2f, black);
        pline(p, -9, -27, -2, -27, 2.5f, black);
        break;
    case V_SCOOTER:
        pline(p, -11, -3, 9, -3, 3, col);
        pdisc(p, -11, -1.5f, 2.6f, 0xFFFFFFFF); pdisc(p, 11, -1.5f, 2.6f, 0xFFFFFFFF);
        pline(p, 10, -3, 12, -32, 2, metal);
        pline(p, 9, -32, 15, -32, 2.5f, black);
        break;
    case V_MOBILITY:
        pline(p, -15, -6, 13, -6, 6, col);
        pdisc(p, -13, -2, 3.8f, black); pdisc(p, 11, -2, 3.8f, black); pdisc(p, -1, -2, 3, black);
        pline(p, 12, -6, 15, -30, 3, metal);
        pline(p, 14, -27, 23, -27, 8, 0xC89A50FF);
        pline(p, 14, -24, 23, -24, 1, 0x8A6A30FF);
        pline(p, 11, -33, 18, -33, 3, black);
        break;
    }
}

enum { ARMS_FORWARD, ARMS_UP, ARMS_FLAIL };
/* A goofy zombie standing with feet at the pose origin, 70 units tall. */
static void draw_zombie(const Pose *p, const RiderType *ty, int arms, float t, int is_boss) {
    u32 dark = 0x202020FF;
    if (ty->hair_style == HAIR_LONG) pline(p, 2, -64, -3, -46, 8, ty->hair);
    /* legs (knees a bit bent) */
    pline(p, 0, -30, -3, -15, 6, ty->pants); pline(p, -3, -15, -4, 0, 5.5f, ty->pants);
    pline(p, 1, -30, 6, -15, 6, ty->pants); pline(p, 6, -15, 5, 0, 5.5f, ty->pants);
    pline(p, -6, 0, 0, 0, 3, dark); pline(p, 3, 0, 9, 0, 3, dark);
    if (ty->skirt) ptri(p, -10, -14, 12, -14, 1, -40, ty->pants);
    /* back arm */
    if (arms == ARMS_FORWARD) { pline(p, 2, -47, 14, -45, 5, col_lerp(ty->shirt, BLACK, 0.25f)); pline(p, 14, -45, 24, -43, 4, col_lerp(ty->skin, BLACK, 0.2f)); }
    /* torso */
    pline(p, 0, -30, 4, -52, 15, ty->shirt);
    if (ty->cardigan) { pline(p, 4, -32, 7, -51, 1.5f, col_lerp(ty->shirt, WHITE, 0.3f)); pdisc(p, 6, -45, 1.3f, 0xF0E0C0FF); pdisc(p, 5.5f, -39, 1.3f, 0xF0E0C0FF); }
    /* front arm */
    if (arms == ARMS_FORWARD) {
        float wob = sinf(t * 6) * 1.5f;
        pline(p, 4, -50, 16, -49 + wob, 5, ty->shirt);
        pline(p, 16, -49 + wob, 27, -47 + wob, 4, ty->skin);
        pdisc(p, 28, -47 + wob, 2.6f, ty->skin);
    } else if (arms == ARMS_UP) {
        pline(p, 3, -50, 6, -66, 5, ty->shirt); pline(p, 6, -66, 9, -80, 4, ty->skin);
        pline(p, 5, -50, 14, -64, 5, ty->shirt); pline(p, 14, -64, 18, -80, 4, ty->skin);
    } else {
        float a = sinf(t * 18) * 10;
        pline(p, 4, -50, 18, -62 + a, 4.5f, ty->shirt); pline(p, 2, -50, -12, -60 - a, 4.5f, ty->shirt);
    }
    /* head */
    if (ty->hair_style == HAIR_SHORT || ty->hair_style == HAIR_LONG) pdisc(p, 5, -64.5f, 9.6f, ty->hair);
    pdisc(p, 7.5f, -62, 9, ty->skin);
    pline(p, 2, -58, 4, -55, 1.2f, 0x5A7A4AFF); /* stitch */
    if (ty->hair_style == HAIR_TUFT) { pdisc(p, -1, -66, 3.5f, ty->hair); pdisc(p, 2, -70, 3, ty->hair); pdisc(p, 9, -71, 2.5f, ty->hair); }
    if (ty->hair_style == HAIR_BUN) { pdisc(p, -2, -69, 5.5f, ty->hair); pdisc(p, 6, -70, 7, ty->hair); }
    if (ty->hair_style == HAIR_CAP) { pdisc(p, 7, -67, 8.5f, ty->hair); pline(p, 9, -68, 20, -67, 3, ty->hair); }
    /* goofy eyes: one big, one small */
    pdisc(p, 10, -64, 2.8f, WHITE); pdisc(p, 14.5f, -63, 3.6f, WHITE);
    float lk = sinf(t * 3 + p->x) * 0.8f;
    pdisc(p, 10.5f + lk, -64, 1.1f, dark); pdisc(p, 15 + lk, -62.5f, 1.4f, dark);
    if (ty->glasses || is_boss) { pring(p, 10, -64, 3.8f, 0x303030FF, 1); pring(p, 14.5f, -63, 4.6f, 0x303030FF, 1); }
    pline(p, 9, -57, 15.5f, -58, 1.6f, 0x4A1A1AFF);
    pdisc(p, 12, -57.2f, 1.1f, WHITE); /* one tooth */
    if (is_boss) {
        pdisc(p, 10, -55, 5.5f, 0xF2F2F2FF);                  /* beard */
        pline(p, 0, -68, 15, -69, 2.5f, 0xE03030FF);          /* sweatband */
        pdisc(p, 10, -64, 2.8f, WHITE); pdisc(p, 14.5f, -63, 3.6f, WHITE);
        pdisc(p, 10.5f + lk, -64, 1.1f, 0xC02020FF); pdisc(p, 15 + lk, -62.5f, 1.4f, 0xC02020FF);
    }
}

/* ------------------------------------------------------------------ riders */
static int obstacle_at(float x, float y) {
    for (int i = 0; i < NUM_OBS; i++)
        if (x >= OBS[i].x0 && x <= OBS[i].x1 && y >= OBS[i].y0 && y <= OBS[i].y1) return i;
    return -1;
}

static int pick_type(void) {
    int total = 0;
    for (int i = 0; i < NUM_TYPES; i++) total += TYPE_WEIGHT[i];
    int r = rand() % total;
    for (int i = 0; i < NUM_TYPES; i++) { if (r < TYPE_WEIGHT[i]) return i; r -= TYPE_WEIGHT[i]; }
    return 0;
}

static void spawn_rider(int drop_in) {
    int slot = -1;
    for (int i = 0; i < MAX_RIDERS; i++) if (B.r[i].state == R_OFF) { slot = i; break; }
    if (slot < 0) return;
    Rider *r = &B.r[slot];
    *r = (Rider){0};
    r->state = R_ROLL;
    r->type = pick_type();
    r->hp = TYPES[r->type].hp;
    r->speed = TYPES[r->type].speed * frand(0.9f, 1.1f);
    if (drop_in) {
        r->x = frand(80, 560); r->y = FLOOR_Y + 4; r->z = 70; r->vz = 110;
    } else {
        int left = rand() & 1;
        r->x = left ? -30 : 670; r->y = frand(306, 345); r->z = 0;
    }
    r->start_y = r->y;
    int ob = rand() % (NUM_OBS + 1);
    if (ob < NUM_OBS) { r->tx[0] = (OBS[ob].x0 + OBS[ob].x1) / 2 + frand(-20, 20); r->ty[0] = (OBS[ob].y0 + OBS[ob].y1) / 2; }
    else { r->tx[0] = frand(120, 520); r->ty[0] = frand(340, 400); }
    r->tx[1] = clampf(r->tx[0] + frand(-120, 120), 40, 600); r->ty[1] = FRONT_Y + 6;
    r->thrower = (rand() % 1000) / 1000.0f < THROW_P[B.phase];
    r->throw_frac = frand(0.3f, 0.6f);
    r->dir = r->tx[0] >= r->x ? 1 : -1;
    r->wob = frand(0, 6);
}

static void knock_off(Game *g, Rider *r, int player, int air) {
    r->state = R_TUMBLE; r->t = 0;
    r->tum_vx = -r->dir * frand(40, 90); r->vz = frand(220, 300); r->tum_rot = 0;
    r->ride_x = r->x; r->ride_y = r->y; r->ride_vx = r->dir * r->speed * 1.3f; r->ride_rot = 0;
    game_damage_boss(g, player, RIDER_KO_DMG + (air ? AIR_KO_BONUS : 0), r->x, r->y - r->z - 40);
    static const char *const MSG[] = {"WIPEOUT!", "BAIL!", "FACEPLANT!", "OOF!"};
    game_popup(g, r->x, r->y - r->z - 70 * persp(r->y), air ? 0xFFE040FF : 0x60FF60FF, air ? "AIR KO!" : MSG[rand() % 4]);
    game_particles(g, r->x, r->y - r->z - 30 * persp(r->y), 10, 0xFFF080FF, 160, 4, 200);
}

static void rider_throw(Game *g, Rider *r) {
    const RiderType *ty = &TYPES[r->type];
    float sc = persp(r->y) * ty->h / 70;
    float hx = r->x + r->dir * 26 * sc, hy = r->y - r->z - 50 * sc;
    int kind = ty->vehicle == V_BMX ? PK_WHEEL : (ty->vehicle == V_SCOOTER || ty->vehicle == V_MOBILITY ? PK_BAR : PK_BOARD);
    u32 col = ty->ride;
    Proj *p = game_spawn_proj(g, hx, hy, frand(110, 530), frand(240, 420), ITEM_SPEED[B.phase] * frand(0.9f, 1.1f), 60, 30, 1, DMG_ITEM, col);
    if (p) { p->kind = kind; p->splat = 0xB0A89040; }
    r->thrown = 1;
    game_popup(g, hx, hy - 10, 0xFFFFFFFF, "YEET!");
}

static void update_riders(Game *g, float dt) {
    int fighting = g->state == ST_FIGHT && !g->boss_dead;
    for (int i = 0; i < MAX_RIDERS; i++) {
        Rider *r = &B.r[i];
        if (r->state == R_OFF) continue;
        r->t += dt;
        if (r->hurt > 0) r->hurt -= dt;
        if (r->state == R_TUMBLE) {
            r->x += r->tum_vx * dt;
            r->z += r->vz * dt; r->vz -= GRAV * 1.3f * dt;
            if (r->z < 0) { r->z = 0; r->vz = -r->vz * 0.3f; r->tum_vx *= 0.5f; }
            r->tum_rot += dt * (r->t < 0.8f ? 11 : 2);
            r->ride_x += r->ride_vx * dt; r->ride_rot += dt * 6;
            if (r->t > 1.4f) r->state = R_OFF;
            continue;
        }
        if (g->boss_dead) { knock_off(g, r, -1, 0); continue; }
        /* move toward waypoint */
        float dx = r->tx[r->wp] - r->x, dy = r->ty[r->wp] - r->y, d = sqrtf(dx * dx + dy * dy) + 0.01f;
        float sp = r->speed * (r->z > 0 ? 1.05f : 1);
        r->x += dx / d * sp * dt; r->y += dy / d * sp * dt;
        if (fabsf(dx) > 2) r->dir = dx > 0 ? 1 : -1;
        if (d < 14 && r->wp == 0) r->wp = 1;
        /* obstacles: grind ledges / manual pad, launch off stairs and kicker */
        int ob = obstacle_at(r->x, r->y);
        float support = 0;
        if (ob >= 0) {
            const Obstacle *o = &OBS[ob];
            if ((o->kind == OB_KICKER || o->kind == OB_STAIRS) && !(r->obs_used & (1 << ob)) && r->z < 4) {
                r->obs_used |= 1 << ob;
                r->vz = o->kind == OB_KICKER ? 320 : 240;
                r->z = 2;
            } else if (o->kind == OB_LEDGE || o->kind == OB_MANUAL) {
                support = o->h * persp(r->y);
            }
        }
        if (r->z <= support + 0.5f && r->vz <= 0) {
            r->z = support; r->vz = 0;
            if (support > 0) { r->grind_fx -= dt; if (r->grind_fx <= 0) { r->grind_fx = 0.06f; game_particles(g, r->x - r->dir * 10, r->y - r->z, 2, 0xFFD040FF, 120, 2.5f, 300); } }
        } else {
            r->z += r->vz * dt; r->vz -= GRAV * dt;
            if (r->z < support) { r->z = support; r->vz = 0; }
        }
        /* throw */
        float prog = (r->y - r->start_y) / (FRONT_Y - r->start_y + 0.01f);
        if (fighting && r->thrower && !r->thrown && prog > r->throw_frac) rider_throw(g, r);
        if (r->y >= FRONT_Y) {
            r->state = R_OFF;
            if (fighting) { game_damage_team(g, nplayers(g) == 1 ? DMG_FRONT - 1 : DMG_FRONT, clampf(r->x, 40, 600), 430); game_shake(g, 4); }
        }
    }
    if (!fighting) return;
    B.rider_timer -= dt;
    if (B.rider_timer <= 0) {
        int n = 0;
        for (int i = 0; i < MAX_RIDERS; i++) if (B.r[i].state == R_ROLL) n++;
        int np = nplayers(g);
        int cap = RIDER_CAP[B.phase] + (np == 1 ? -1 : np - 2);
        if (n < cap) spawn_rider(rand() % 2);
        B.rider_timer = RIDER_EVERY[B.phase] * frand(0.8f, 1.2f) * (np == 1 ? 1.35f : 1.0f / (1 + 0.15f * (np - 2)));
    }
}

static float rider_scale(const Rider *r) { return persp(r->y) * TYPES[r->type].h / 70; }
static void rider_center(const Rider *r, float *x, float *y) {
    float sc = rider_scale(r);
    *x = r->x + r->dir * 6 * sc;
    *y = r->y - r->z - (deck_height(TYPES[r->type].vehicle) + 36) * sc;
}

static void draw_rider(Game *g, Rider *r) {
    const RiderType *ty = &TYPES[r->type];
    float sc = rider_scale(r);
    float dh = deck_height(ty->vehicle);
    ellipse(r->x, r->y + 1, 22 * sc, 5 * sc, 0x00000040); /* shadow */
    if (r->state == R_TUMBLE) {
        Pose vp = mkpose(r->ride_x, r->ride_y, r->ride_rot, sc, r->dir);
        draw_vehicle(&vp, ty->vehicle, ty->ride, 3);
        Pose fp = mkpose(r->x, r->y - r->z - 30 * sc, r->tum_rot, sc, r->dir);
        fp.y += 30 * sc * fp.c; /* rotate roughly about the hips */
        Pose body = mkpose(r->x - r->dir * 30 * sc * fp.s, r->y - r->z - 30 * sc + 30 * sc * fp.c, r->tum_rot, sc, r->dir);
        draw_zombie(&body, ty, ARMS_FLAIL, B.t, 0);
        if (r->t < 1.0f)
            for (int k = 0; k < 3; k++) {
                float a = B.t * 6 + k * 2.1f;
                disc(r->x + cosf(a) * 16 * sc, r->y - r->z - 80 * sc + sinf(a) * 5 * sc, 3 * sc, 0xFFE040FF);
            }
        return;
    }
    float tilt = r->z > 4 ? -0.25f * (r->vz > 0 ? 1 : -0.6f) : 0;
    Pose vp = mkpose(r->x, r->y - r->z, tilt, sc, r->dir);
    draw_vehicle(&vp, ty->vehicle, ty->ride, 3);
    float bob = sinf(B.t * 7 + r->wob) * 0.8f;
    Pose fp = mkpose(r->x - r->dir * (ty->vehicle == V_BMX ? 1 : (ty->vehicle == V_SCOOTER || ty->vehicle == V_MOBILITY ? 6 : 0)) * sc,
                     r->y - r->z - (dh + bob) * sc, tilt * 0.5f + 0.12f, sc, r->dir);
    if (r->hurt > 0) { RiderType t2 = *ty; t2.shirt = WHITE; t2.skin = 0xE0FFE0FF; draw_zombie(&fp, &t2, ARMS_FORWARD, B.t, 0); }
    else draw_zombie(&fp, ty, ARMS_FORWARD, B.t, 0);
    if (r->z > 6) { /* airborne = vulnerable */
        float cx, cy;
        rider_center(r, &cx, &cy);
        ring(cx, cy, 40 * sc + 4 * sinf(B.t * 14), 0xFFE040C0, 2);
    }
}

/* -------------------------------------------------------------------- boss */
static const RiderType GRINDZ = {70, 0x9CC08AFF, 0x8A2A3AFF, 0x9A8A60FF, 0xF0F0F0FF, 0x1E5FD0FF, HAIR_TUFT, V_LONGBOARD, 0, 1, 0, 1, 0};

static float boss_scale(void) {
    if (B.state == B_LAUNCH || B.state == B_HANG || B.state == B_DROP || B.state == B_BAIL) return 2.4f;
    return clampf(2.75f * persp(B.y), 1.9f, 3.0f);
}

static Pose boss_pose(void) {
    float ang = 0;
    if (B.state == B_BAIL) ang = B.spin;
    else if (B.state == B_STUN) ang = 0.15f * sinf(B.t * 20);
    else if (B.state == B_HANG) ang = 0.1f * sinf(B.t * 3);
    return mkpose(B.x, B.y - B.z, ang, boss_scale(), B.dir);
}

static void boss_weak(float *hx, float *hy, float wx[2], float wy[2]) {
    Pose p = boss_pose();
    float dh = deck_height(V_LONGBOARD);
    Pose fp = p; fp.y -= dh * p.sc * p.c; fp.x += p.dir * dh * p.sc * p.s;
    pp(&fp, 7.5f, -62, hx, hy);
    pp(&p, -18, -1.5f, &wx[0], &wy[0]);
    pp(&p, 18, -1.5f, &wx[1], &wy[1]);
}

static void grindz_init(Game *g) {
    for (int i = 0; i < MAX_RIDERS; i++) B.r[i].state = R_OFF;
    B.t = 0; B.phase = 1; B.roar = 0;
    set_state(B_CRUISE, 0);
    B.x = 320; B.y = CRUISE_Y; B.z = 0; B.dir = 1; B.speed = 80;
    B.atk_timer = 3.5f; B.rider_timer = 1.0f;
    B.wheel_hp[0] = B.wheel_hp[1] = WHEEL_HP;
    B.wheel_regrow[0] = B.wheel_regrow[1] = 0;
    B.hurt = 0; B.spin = 0; B.throws_left = 0;
    game_banner(g, "DEAD WHEELS!", 3.0f);
}

static void begin_attack(Game *g) {
    int roll = rand() % 100;
    int sesh = B.phase == 1 ? 20 : 25, slam = B.phase == 1 ? 35 : 40;
    if (roll < sesh) {
        set_state(B_SUMMON, 0.9f);
        game_popup(g, B.x, B.y - 190, 0xFFE040FF, "SKATE SESH!");
    } else if (roll < sesh + slam) {
        float px, py;
        int who = game_nearest_player(g, 320, 300, &px, &py);
        B.tx = who >= 0 ? clampf(px + frand(-60, 60), 110, 530) : frand(120, 520);
        B.ty = frand(405, 430);
        B.fx = B.x; B.fy = B.y;
        B.slam_dmg = 0;
        B.slam_need = SLAM_NEED_BASE + SLAM_NEED_PER_PLAYER * (nplayers(g) - 1);
        set_state(B_LAUNCH, 0.8f);
        game_banner(g, "BAIL HIM!", 1.2f);
    } else {
        B.throws_left = B.phase == 3 ? 2 : 1;
        float px, py;
        int who = game_nearest_player(g, 320, 300, &px, &py);
        B.tx = who >= 0 ? clampf(px + frand(-40, 40), 90, 550) : frand(120, 520);
        B.ty = who >= 0 ? clampf(py + frand(-30, 30), 200, 420) : frand(260, 400);
        set_state(B_THROW, THROW_T[B.phase]);
    }
}

static void grindz_update(Game *g, float dt) {
    B.t += dt;
    if (B.hurt > 0) B.hurt -= dt;
    if (B.roar > 0) B.roar -= dt;
    int fighting = g->state == ST_FIGHT && !g->boss_dead;
    for (int w = 0; w < 2; w++)
        if (B.wheel_hp[w] <= 0 && (B.wheel_regrow[w] -= dt) <= 0) B.wheel_hp[w] = WHEEL_HP;

    if (g->boss_dead && B.state != B_DEAD) {
        set_state(B_DEAD, 0);
        B.spin = 0;
        game_particles(g, B.x, B.y - B.z - 100, 40, 0xFFF080FF, 300, 6, 250);
    }
    if (fighting) {
        int phase = boss_hp_frac(g) > 0.6f ? 1 : (boss_hp_frac(g) > 0.25f ? 2 : 3);
        if (phase != B.phase) {
            B.phase = phase; B.roar = 1.4f;
            game_shake(g, 12);
            game_banner(g, phase == 2 ? "GNARLY!" : "DEAD MAN'S SESSION!", 2.2f);
        }
    }
    B.st += dt;
    float u = B.dur > 0 ? clampf(B.st / B.dur, 0, 1) : 1;
    switch (B.state) {
    case B_CRUISE:
        B.x += B.dir * B.speed * (1 + 0.2f * B.phase) * dt;
        if (B.x > 520) B.dir = -1;
        if (B.x < 120) B.dir = 1;
        B.y = lerpf(B.y, CRUISE_Y, dt * 3); B.z = 0;
        if (fighting && B.roar <= 0) { B.atk_timer -= dt; if (B.atk_timer <= 0) begin_attack(g); }
        break;
    case B_THROW:
        if (u >= 1) {
            float hx, hy, wx[2], wy[2];
            boss_weak(&hx, &hy, wx, wy);
            Proj *p = game_spawn_proj(g, hx, hy - 30, B.tx, B.ty, ITEM_SPEED[B.phase] * 1.05f, 70, 52, 4 + (nplayers(g) > 2), DMG_BIGBOARD, GRINDZ.ride);
            if (p) { p->kind = PK_BIGBOARD; p->splat = 0xB0A89050; }
            game_popup(g, hx, hy - 60, 0xFF8040FF, "HEADS UP!");
            if (--B.throws_left > 0) {
                B.tx = clampf(B.tx + frand(-220, 220), 90, 550);
                B.ty = frand(240, 410);
                set_state(B_THROW, 0.55f);
            } else {
                set_state(B_CRUISE, 0);
                B.atk_timer = ATK_EVERY[B.phase] * frand(0.85f, 1.15f);
            }
        }
        break;
    case B_SUMMON:
        if (u >= 1) {
            int n = SESH_SIZE[B.phase] + (nplayers(g) >= 3) - (nplayers(g) == 1);
            for (int k = 0; k < n; k++) spawn_rider(1);
            set_state(B_CRUISE, 0);
            B.atk_timer = ATK_EVERY[B.phase] * frand(0.85f, 1.15f);
        }
        break;
    case B_LAUNCH:
        /* roll back up the bank, then launch toward the landing zone */
        if (u < 0.35f) { float v = u / 0.35f; B.y = lerpf(B.fy, FLOOR_Y - 4, v); B.z = 60 * v * v; }
        else { float v = (u - 0.35f) / 0.65f; B.y = lerpf(FLOOR_Y - 4, B.ty, ease(v)); B.x = lerpf(B.fx, B.tx, ease(v)); B.z = lerpf(60, B.ty - 250, ease(v)); }
        B.dir = B.tx >= B.fx ? 1 : -1;
        if (u >= 1) set_state(B_HANG, HANG_T[B.phase]);
        break;
    case B_HANG:
        B.x = B.tx; B.y = B.ty; B.z = (B.ty - 250) + sinf(B.t * 4) * 6;
        if (B.slam_dmg >= B.slam_need) {
            game_damage_boss(g, -1, 25, B.x, B.y - B.z - 120);
            game_popup(g, B.x, B.y - B.z - 170, 0x60FF60FF, "HE BAILED!");
            set_state(B_BAIL, 1.0f); B.spin = 0;
        } else if (u >= 1) set_state(B_DROP, 0.22f);
        break;
    case B_DROP:
        B.z = lerpf(B.ty - 250, 0, u * u);
        if (u >= 1) {
            game_damage_team(g, DMG_SLAM, B.x, B.y - 20);
            game_popup(g, B.x, B.y - 80, 0xFF6060FF, "SLAM!");
            game_shake(g, 18);
            game_particles(g, B.x, B.y, 30, 0xD8D8D0FF, 320, 7, 500);
            set_state(B_RECOVER, 0.8f);
        }
        break;
    case B_BAIL:
        B.spin += dt * 9;
        B.z = (B.ty - 250) * (1 - u * u) + sinf(u * M_PI) * 40;
        if (u >= 1) {
            B.z = 0; B.spin = 0;
            game_particles(g, B.x, B.y, 20, 0xFFF080FF, 200, 5, 300);
            set_state(B_STUN, 1.4f);
        }
        break;
    case B_STUN:
    case B_RECOVER:
        B.z = 0;
        if (u >= 1) { B.fx = B.x; B.fy = B.y; set_state(B_RETURN, 1.0f); }
        break;
    case B_RETURN:
        B.y = lerpf(B.fy, CRUISE_Y, ease(u));
        if (u >= 1) { set_state(B_CRUISE, 0); B.atk_timer = ATK_EVERY[B.phase] * 0.8f; }
        break;
    case B_DEAD:
        B.st += 0;
        B.spin = lerpf(B.spin, -1.45f, dt * 2);
        B.y = lerpf(B.y, CRUISE_Y + 30, dt * 2); B.z = 0;
        break;
    }
    update_riders(g, dt);
}

/* -------------------------------------------------------------- scenery */
static void cloud(float x, float y, float s) {
    disc(x + 3 * s, y + 7 * s, 20 * s, 0xE2EEF8FF); disc(x + 30 * s, y + 9 * s, 22 * s, 0xE2EEF8FF);
    disc(x, y, 20 * s, WHITE); disc(x + 26 * s, y - 8 * s, 25 * s, WHITE); disc(x + 52 * s, y, 19 * s, WHITE);
}

static void sycamore(float x, float base, float h) {
    rect(x - 6, base - h * 0.5f, 12, h * 0.5f, 0xC9C2AEFF);
    rect(x - 6, base - h * 0.42f, 5, 6, 0x8A8270FF); rect(x + 1, base - h * 0.3f, 4, 7, 0x8A8270FF);
    static const float L[][3] = {{0, -0.78f, 0.30f}, {-0.26f, -0.62f, 0.24f}, {0.27f, -0.64f, 0.25f}, {-0.1f, -0.92f, 0.2f}, {0.16f, -0.86f, 0.2f}};
    for (int i = 0; i < 5; i++) disc(x + L[i][0] * h, base + L[i][1] * h, L[i][2] * h, i % 2 ? 0x3E8E3AFF : 0x2F7A30FF);
    disc(x - 0.08f * h, base - 0.85f * h, 0.12f * h, 0x5CAA4CFF);
    disc(x + 0.2f * h, base - 0.7f * h, 0.1f * h, 0x5CAA4CFF);
}

static void lamppost(float x, float base, float h) {
    rect(x - 2, base - h, 4, h, 0x2A2E34FF);
    thick_line(x, base - h, x + 14, base - h - 4, 3, 0x2A2E34FF);
    ellipse(x + 16, base - h - 2, 7, 3, 0xFFF2C0FF);
}

static void draw_obstacle(const Obstacle *o) {
    u32 top = 0xC9CCCEFF, face = 0xA8ACB0FF, coping = 0x3A3E44FF, rail = 0x161616FF;
    float x0 = o->x0, x1 = o->x1, y0 = o->y0, y1 = o->y1, h = o->h * persp((y0 + y1) / 2);
    switch (o->kind) {
    case OB_LEDGE:
    case OB_MANUAL:
        ellipse((x0 + x1) / 2, y1 + 2, (x1 - x0) / 2 + 6, 5, 0x00000030);
        rect(x0, y0 - h, x1 - x0, y1 - y0, top);
        rect(x0, y1 - h, x1 - x0, h, face);
        rect(x0, y1 - h - 2, x1 - x0, 4, coping);
        if (o->kind == OB_LEDGE) rect(x0, y0 - h - 1, x1 - x0, 3, coping);
        break;
    case OB_STAIRS: {
        int n = 4;
        for (int k = 0; k < n; k++) {
            float yy = y0 + (y1 - y0) * k / n, hh = h * (1 - (float)k / n);
            rect(x0, yy - hh, x1 - x0, (y1 - y0) / n + 1, top);
            rect(x0, yy - hh + (y1 - y0) / n, x1 - x0, 3, face);
        }
        rect(x0 - 30, y0 - h - 8, 30, 14, top); rect(x0 - 30, y0 - h + 6, 30, h, face);
        for (int s = 0; s < 2; s++) { /* black handrails down the stairs */
            float rx = x0 + 10 + s * (x1 - x0 - 20);
            float ty = y0 - h - 16, by = y1 - 16;
            thick_line(rx, y0 - h, rx, ty, 3, rail);
            thick_line(rx, y1, rx, by, 3, rail);
            thick_line(rx, (y0 - h + y1) / 2, rx, (ty + by) / 2, 2, rail);
            thick_line(rx - 2, ty, rx + 2, by, 3.5f, rail);
        }
        break;
    }
    case OB_KICKER: {
        ellipse((x0 + x1) / 2, y1 + 2, (x1 - x0) / 2 + 6, 5, 0x00000030);
        guVector v[4] = {{x0, y1, 0}, {x1, y1, 0}, {x1, y1 - h, 0}, {x0, y1 - 2, 0}};
        u32 c[4] = {face, face, top, top};
        GRRLIB_NGoneFilled(v, c, 4);
        rect(x1 - 3, y1 - h - 1, 4, h, coping);
        thick_line(x0, y1 - 2, x1, y1 - h, 2, coping);
        break;
    }
    }
}

static void grindz_draw_back(Game *g) {
    (void)g;
    grad_rect(0, 0, SCREEN_W, 200, 0x3D9BF0FF, 0xBFE4FFFF);
    for (int i = 0; i < 4; i++) {
        float x = fmodf(i * 200 + B.t * (5 + i * 2) + 900, 820) - 120;
        cloud(x, 55 + (i % 2) * 40, 0.85f + 0.2f * (i % 2));
    }
    for (int i = 0; i < 7; i++) sycamore(30 + i * 100 + (i % 2) * 20, 222, 150 + (i % 3) * 20);
    lamppost(150, 222, 110); lamppost(400, 222, 118); lamppost(600, 222, 105);
    /* black railing fence at the back edge */
    rect(0, 196, SCREEN_W, 3, 0x1A1A1AFF);
    rect(0, 214, SCREEN_W, 2, 0x1A1A1AFF);
    for (int x = 0; x < SCREEN_W; x += 12) rect(x, 196, 2, 24, 0x1A1A1AFF);
    /* the long bank / quarter-pipe wall across the back */
    grad_rect(0, 220, SCREEN_W, FLOOR_Y - 220, 0xB4B8BCFF, 0xD7DADCFF);
    rect(0, 218, SCREEN_W, 5, 0x50555CFF);
    grad_rect(0, 270, SCREEN_W, FLOOR_Y - 270, 0xD7DADCFF, 0xE6E8EAFF); /* the curved transition */
    for (int k = 0; k < 4; k++) rect(0, 236 + k * 16, SCREEN_W, 1, 0xC6C9CC90);
    for (int k = 0; k < 6; k++) rect(240 + k * 70, 225 + (k % 3) * 9, 26, 3, 0x9CA0A660); /* scuffs */
    /* bleacher steps + rails on the left */
    for (int k = 0; k < 5; k++) {
        float y = 222 + k * 16, w = 190 - k * 8;
        rect(0, y, w, 16, k % 2 ? 0xC4C7CAFF : 0xB0B4B8FF);
        rect(0, y + 14, w, 2, 0x8E9398FF);
    }
    for (int k = 0; k < 3; k++) thick_line(40 + k * 55, 214, 60 + k * 55, 296, 2.5f, 0x161616FF);
    /* plaza floor */
    grad_rect(0, FLOOR_Y, SCREEN_W, 480 - FLOOR_Y, 0xD4D6D8FF, 0xBDBFC2FF);
    rect(0, FLOOR_Y, SCREEN_W, 2, 0x9A9EA4FF);
    for (int k = 0; k < 9; k++) thick_line(320 + (k - 4) * 60, FLOOR_Y, 320 + (k - 4) * 190, 480, 1.2f, 0xA6AAAE80);
    for (int k = 1; k < 5; k++) { float y = FLOOR_Y + k * k * 9 + k * 6; rect(0, y, SCREEN_W, 1, 0xA6AAAE80); }
}

static void grindz_draw_boss(Game *g) { (void)g; /* everything is depth-sorted in draw_front */ }

static void draw_grindz(Game *g) {
    Pose p = boss_pose();
    float dh = deck_height(V_LONGBOARD);
    ellipse(B.x, B.y + 2, 60 * p.sc / 2.4f, 12, 0x00000050);
    if (B.state == B_DEAD) { /* flat on his back, board rolling away */
        Pose bp = mkpose(B.x + 70 + B.t * 0, B.y, 0, p.sc, 1);
        draw_vehicle(&bp, V_LONGBOARD, GRINDZ.ride, 3);
        Pose fp = mkpose(B.x - 20, B.y - 10, -1.45f, p.sc, 1);
        draw_zombie(&fp, &GRINDZ, ARMS_FLAIL, B.t, 1);
        return;
    }
    int mask = (B.wheel_hp[0] > 0 ? 1 : 0) | (B.wheel_hp[1] > 0 ? 2 : 0);
    Pose bp = p;
    if (B.state == B_HANG) { bp = mkpose(B.x, B.y - B.z, 0.25f * sinf(B.t * 7), p.sc, B.dir); }
    draw_vehicle(&bp, V_LONGBOARD, GRINDZ.ride, mask);
    if (B.state != B_BAIL) { /* flames on the deck */
        pline(&bp, -14, -6.5f, -4, -6.5f, 2, 0xFF9020FF);
        pline(&bp, 0, -6.5f, 10, -6.5f, 2, 0xFFD040FF);
    }
    Pose fp = p; fp.y -= dh * p.sc * p.c; fp.x += p.dir * dh * p.sc * p.s;
    RiderType ty = GRINDZ;
    if (B.hurt > 0) { ty.shirt = col_lerp(ty.shirt, WHITE, 0.6f); ty.skin = col_lerp(ty.skin, WHITE, 0.5f); }
    int arms = B.state == B_THROW || B.state == B_SUMMON ? ARMS_UP : (B.state == B_BAIL || B.state == B_STUN ? ARMS_FLAIL : ARMS_FORWARD);
    draw_zombie(&fp, &ty, arms, B.t, 1);
    if (B.state == B_THROW) { /* giant spare board overhead */
        Pose ob = mkpose(0, 0, 0, p.sc, B.dir);
        pp(&fp, 12, -84, &ob.x, &ob.y);
        pline(&ob, -24, 0, 24, 0, 5, GRINDZ.ride);
        pdisc(&ob, -16, -4, 3, 0xF0E6B0FF); pdisc(&ob, 16, -4, 3, 0xF0E6B0FF);
    }
    if (B.state == B_SUMMON) text_c(B.x, B.y - 180, 0.8f, WHITE, "TWEEET!");
    if (B.state == B_STUN) for (int k = 0; k < 4; k++) {
        float a = B.t * 5 + k * 1.57f, hx, hy, wx[2], wy[2];
        boss_weak(&hx, &hy, wx, wy);
        disc(hx + cosf(a) * 30, hy - 30 + sinf(a) * 8, 4, 0xFFE040FF);
    }
    /* weak point markers */
    float hx, hy, wx[2], wy[2];
    boss_weak(&hx, &hy, wx, wy);
    float pulse = 0.5f + 0.5f * sinf(B.t * 8);
    ring(hx, hy, 9 * p.sc + 8 + pulse * 3, 0xFFE040D0, 3);
    for (int w = 0; w < 2; w++) {
        if (B.wheel_hp[w] <= 0) continue;
        ring(wx[w], wy[w], 3.4f * p.sc + 7 + pulse * 2, 0xFF8040D0, 2);
        bar(wx[w] - 14, wy[w] + 12, 28, 4, B.wheel_hp[w] / (float)WHEEL_HP, 0xFFB040FF, 0x400000FF);
    }
    if (B.state == B_LAUNCH || B.state == B_HANG || B.state == B_BAIL) text_c(hx, hy - 9 * p.sc - 40, 0.55f, 0xFF8080FF, "x2");
}

typedef struct { float key; int kind, idx; } Drawable;

static void grindz_draw_front(Game *g) {
    /* slam landing zone */
    if (B.state == B_LAUNCH || B.state == B_HANG || B.state == B_DROP) {
        float blink = 0.4f + 0.5f * (sinf(B.t * 18) > 0);
        ellipse(B.tx, B.ty, 95, 28, col_alpha(0xFF2020FF, 0.18f + 0.18f * blink));
        float u = B.state == B_HANG ? clampf(B.st / B.dur, 0, 1) : (B.state == B_DROP ? 1 : 0);
        for (int k = 0; k < 24; k++) {
            float a0 = k * 2 * M_PI / 24, a1 = (k + 1) * 2 * M_PI / 24;
            thick_line(B.tx + cosf(a0) * 95, B.ty + sinf(a0) * 28, B.tx + cosf(a1) * 95, B.ty + sinf(a1) * 28, 4, col_alpha(0xFF2020FF, blink));
            float r = 95 * (1 - u) + 12, rr = r * 28 / 95;
            thick_line(B.tx + cosf(a0) * r, B.ty + sinf(a0) * rr, B.tx + cosf(a1) * r, B.ty + sinf(a1) * rr, 2.5f, 0xFFE040E0);
        }
    }
    /* depth-sort obstacles, riders and the boss */
    Drawable d[NUM_OBS + MAX_RIDERS + 1];
    int n = 0;
    for (int i = 0; i < NUM_OBS; i++) d[n++] = (Drawable){OBS[i].y1, 0, i};
    for (int i = 0; i < MAX_RIDERS; i++) {
        Rider *r = &B.r[i];
        if (r->state == R_OFF) continue;
        int ob = obstacle_at(r->x, r->y);
        d[n++] = (Drawable){ob >= 0 ? OBS[ob].y1 + 0.5f : r->y, 1, i};
    }
    int airborne = B.state == B_LAUNCH || B.state == B_HANG || B.state == B_DROP || B.state == B_BAIL;
    d[n++] = (Drawable){airborne ? 999 : B.y, 2, 0};
    for (int i = 1; i < n; i++) { Drawable t = d[i]; int j = i - 1; while (j >= 0 && d[j].key > t.key) { d[j + 1] = d[j]; j--; } d[j + 1] = t; }
    for (int i = 0; i < n; i++) {
        if (d[i].kind == 0) draw_obstacle(&OBS[d[i].idx]);
        else if (d[i].kind == 1) draw_rider(g, &B.r[d[i].idx]);
        else draw_grindz(g);
    }
    /* throw target marker */
    if (B.state == B_THROW) {
        float u = clampf(B.st / B.dur, 0, 1), blink = 0.5f + 0.4f * (sinf(B.t * 16) > 0);
        ring(B.tx, B.ty, 50, col_alpha(0xFF3030FF, blink), 4);
        ring(B.tx, B.ty, 50 * (1 - u) + 10, 0xFFE040E0, 2);
        thick_line(B.tx - 60, B.ty, B.tx - 30, B.ty, 3, col_alpha(0xFF3030FF, blink));
        thick_line(B.tx + 30, B.ty, B.tx + 60, B.ty, 3, col_alpha(0xFF3030FF, blink));
    }
    if (B.state == B_LAUNCH || B.state == B_HANG) {
        float f = clampf(B.slam_dmg / (float)B.slam_need, 0, 1);
        text_c(B.tx, B.ty - 70, 0.7f, 0xFFE040FF, "BAIL HIM!");
        bar(B.tx - 60, B.ty - 44, 120, 10, f, 0x60FF60FF, 0x400000FF);
    }
}

/* -------------------------------------------------------- projectiles look */
static void grindz_draw_proj(Game *g, const Proj *p) {
    float r = p->cur_r;
    Pose q = mkpose(p->x, p->y, p->spin * 1.6f, r / 22, 1);
    switch (p->kind) {
    case PK_BOARD:
    case PK_BIGBOARD:
        pline(&q, -22, 0, 22, 0, p->kind == PK_BIGBOARD ? 9 : 7, p->color);
        pline(&q, -20, -2, 20, -2, 2.5f, 0x202020FF);
        pline(&q, 22, 0, 26, -4, 5, p->color); pline(&q, -22, 0, -26, -4, 5, p->color);
        for (int s = -1; s <= 1; s += 2) { pdisc(&q, s * 14, 6, 4, 0xF0E6B0FF); pdisc(&q, s * 14, 6, 1.5f, 0x808080FF); }
        if (p->kind == PK_BIGBOARD) { pline(&q, -10, 0, 0, 0, 2, 0xFF9020FF); pline(&q, 2, 0, 12, 0, 2, 0xFFD040FF); }
        if (p->hp > 1) for (int k = 0; k < p->hp; k++) disc(p->x - 12 + k * 8, p->y - r - 10, 3, 0xFFE040FF);
        break;
    case PK_WHEEL:
        pring(&q, 0, 0, 18, 0x1A1A1AFF, 4);
        for (int k = 0; k < 4; k++) { float a = k * M_PI / 4; pline(&q, -cosf(a) * 16, -sinf(a) * 16, cosf(a) * 16, sinf(a) * 16, 1, 0xC8CED6FF); }
        pdisc(&q, 0, 0, 3.5f, p->color);
        break;
    case PK_BAR:
        pline(&q, 0, -14, 0, 16, 4, 0xC8CED6FF);
        pline(&q, -13, -14, 13, -14, 5, 0x1A1A1AFF);
        pdisc(&q, 0, 17, 4, p->color);
        break;
    }
}

/* -------------------------------------------------------------- shooting */
static int near(float ax, float ay, float bx, float by, float rr) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < rr * rr; }

static int grindz_shoot(Game *g, int player, float x, float y, float r, int power) {
    int result = HIT_NONE;
    /* riders: front-most first */
    for (int pass = 0; pass < MAX_RIDERS; pass++) {
        int best = -1; float by = -1;
        for (int i = 0; i < MAX_RIDERS; i++) {
            Rider *rd = &B.r[i];
            if (rd->state != R_ROLL) continue;
            float cx, cy;
            rider_center(rd, &cx, &cy);
            float sc = rider_scale(rd);
            if (near(cx, cy, x, y, 30 * sc + 8 + r) && rd->y > by) { by = rd->y; best = i; }
        }
        if (best < 0) break;
        Rider *rd = &B.r[best];
        int air = rd->z > 6 && rd->vz != 0;
        rd->hp -= power;
        rd->hurt = 0.1f;
        game_damage_boss(g, player, RIDER_HIT_DMG, x, y);
        if (rd->hp <= 0 || air) knock_off(g, rd, player, air);
        result = HIT_WEAK;
        if (r < 20) return result;
    }
    if (B.state != B_DEAD) {
        float hx, hy, wx[2], wy[2];
        boss_weak(&hx, &hy, wx, wy);
        float sc = boss_scale();
        int mult = (B.state == B_LAUNCH || B.state == B_HANG) ? 2 : 1, dmg = 0;
        if (near(hx, hy, x, y, 9 * sc + 7 + r)) dmg += HEAD_DMG * power * mult;
        for (int w = 0; w < 2; w++) {
            if (B.wheel_hp[w] <= 0 || !near(wx[w], wy[w], x, y, 3.4f * sc + 9 + r)) continue;
            dmg += WHEEL_DMG * power * mult;
            B.wheel_hp[w] -= power;
            if (B.wheel_hp[w] <= 0) {
                B.wheel_regrow[w] = 7.0f;
                game_damage_boss(g, player, 10, wx[w], wy[w]);
                game_popup(g, wx[w], wy[w] - 30, 0xFFB040FF, "WOBBLE!");
                game_particles(g, wx[w], wy[w], 16, 0xF0E6B0FF, 220, 5, 300);
                if (B.state == B_CRUISE) set_state(B_STUN, 1.2f);
            }
        }
        if (dmg) {
            game_damage_boss(g, player, dmg, x, y);
            B.hurt = 0.1f;
            if (B.state == B_LAUNCH || B.state == B_HANG) B.slam_dmg += dmg;
            return HIT_WEAK;
        }
        if (result) return result;
        if (near(B.x, B.y - B.z - 35 * sc, x, y, 22 * sc)) return HIT_ARMOR;
    }
    return result;
}

static int grindz_demo_target(Game *g, int which, float *x, float *y) {
    if (which % 2 == 1) {   /* odd bots pop thrown items first */
        float bz = -1;
        for (int i = 0; i < MAX_PROJ; i++)
            if (g->proj[i].active && g->proj[i].z > bz) { bz = g->proj[i].z; *x = g->proj[i].x; *y = g->proj[i].y; }
        if (bz >= 0) return 1;
    }
    float hx, hy, wx[2], wy[2];
    boss_weak(&hx, &hy, wx, wy);
    if (B.state == B_LAUNCH || B.state == B_HANG) { *x = hx; *y = hy; return 1; }
    /* the rider closest to the front */
    float by = -1;
    for (int i = 0; i < MAX_RIDERS; i++) {
        Rider *r = &B.r[(i + which) % MAX_RIDERS];
        if (r->state != R_ROLL || r->x < 0 || r->x > SCREEN_W) continue;
        if (r->y > by) {
            by = r->y;
            rider_center(r, x, y);
            float dx = r->tx[r->wp] - r->x, dy = r->ty[r->wp] - r->y, d = sqrtf(dx * dx + dy * dy) + 0.01f;
            *x += dx / d * r->speed * 0.12f; *y += dy / d * r->speed * 0.12f;
        }
    }
    if (by >= 0 && (which % 2 == 1 || by > 380)) return 1;
    if (B.state != B_DEAD) {
        if (which % 2 == 0 || B.wheel_hp[0] + B.wheel_hp[1] == 0) { *x = hx + B.dir * B.speed * 0.15f; *y = hy; }
        else { int w = B.wheel_hp[0] > 0 ? 0 : 1; *x = wx[w] + B.dir * B.speed * 0.15f; *y = wy[w]; }
        return 1;
    }
    return by >= 0;
}

const BossDef BOSS_GRINDZ = {
    .name = "OLD MAN GRINDZ",
    .tagline = "Dead Wheels at the skatepark",
    .implemented = 1,
    .base_hp = 560,
    .hp_per_extra_player = 250,
    .init = grindz_init,
    .update = grindz_update,
    .draw_back = grindz_draw_back,
    .draw_boss = grindz_draw_boss,
    .draw_front = grindz_draw_front,
    .shoot = grindz_shoot,
    .demo_target = grindz_demo_target,
    .draw_proj = grindz_draw_proj,
};
