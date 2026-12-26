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
#include "sound.h"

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
    float sq;                    /* landing squash (animation only) */
} Rider;

enum { B_CRUISE, B_THROW, B_LAUNCH, B_HANG, B_DROP, B_RECOVER, B_RETURN, B_BAIL, B_STUN, B_SUMMON, B_DEAD };

static struct {
    float t;
    int phase, state;
    float st, dur, atk_timer, roar;
    float x, y, z, dir, speed;
    float fx, fy;               /* lerp from */
    int target_pl;
    float tx, ty;               /* target (slam landing / throw aim) */
    int wheel_hp[2];
    float wheel_regrow[2], hurt, spin;
    int slam_dmg, slam_need, last_slam_pl, throws_left;
    float rider_timer;
    float squash, sway, vdir;    /* animation only */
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
static Pose mkpose(float x, float y, float ang, float sc, float dir) { return (Pose){x, y, cosf(ang), sinf(ang), sc, dir}; }

/* ------------------------------------------------------------- drawing kit */
static float deck_height(int v) {
    switch (v) { case V_BMX: return 12; case V_MOBILITY: return 9; case V_LONGBOARD: return 8; case V_SCOOTER: return 5; default: return 6; }
}

/* rider sprites, same order as TYPES: cruise, push, air, wipeout frames */
static const int RIDER_SPR[] = {SPR_R_GRANDPA, SPR_R_GRANDMA, SPR_R_CARDIGAN, SPR_R_BMX_MAN,
                                SPR_R_SKATE_WOMAN, SPR_R_BMX_WOMAN, SPR_R_KID_CAP, SPR_R_KID_PIGTAILS};
static const int RIDER_AIR[] = {SPR_RP_GRANDPA_AIR, SPR_RP_GRANDMA_AIR, SPR_RP_CARDIGAN_AIR, SPR_RP_BMX_MAN_AIR,
                                SPR_RP_SKATE_WOMAN_AIR, SPR_RP_BMX_WOMAN_AIR, SPR_RP_KID_CAP_AIR, SPR_RP_KID_PIGTAILS_AIR};
static const int RIDER_FALL[] = {SPR_RP_GRANDPA_TUMBLE, SPR_RP_GRANDMA_TUMBLE, SPR_RP_CARDIGAN_TUMBLE, SPR_RP_BMX_MAN_TUMBLE,
                                 SPR_RP_SKATE_WOMAN_TUMBLE, SPR_RP_BMX_WOMAN_TUMBLE, SPR_RP_KID_CAP_TUMBLE, SPR_RP_KID_PIGTAILS_TUMBLE};
#define WHEEL_LX 20.0f   /* board wheels in the painted deck sprite */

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
    if (player >= 0) {
        sound_play_at(air ? SFX_HEADSHOT : SFX_POP, r->x);
        game_add_score(g, player, air ? 350 : 120, r->x, r->y - r->z - 50, NULL);
        game_add_overdrive(g, air ? 8.0f : 3.0f);
    }
    static const char *const MSG[] = {"WIPEOUT!", "BAIL!", "FACEPLANT!", "OOF!"};
    game_popup(g, r->x, r->y - r->z - 70 * persp(r->y), air ? 0xFFE040FF : 0x60FF60FF, air ? "AIR KO!" : MSG[rand() % 4]);
    game_particles(g, r->x, r->y - r->z - 30 * persp(r->y), 6, 0xFFF080FF, 160, 4, 200);
    game_particles_k(g, r->x, r->y - r->z - 30 * persp(r->y), 6, 0xFFF080FF, 300, 3, 300, PK_STAR);
    if (air) { game_hitstop(g, 0.04f); game_spark(g, r->x, r->y - r->z - 40 * persp(r->y), 40); }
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
        if (r->sq > 0) r->sq -= dt * 4;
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
            if (r->vz < -60) { /* landed from a jump or a drop-in: squash + dust (looks only) */
                r->sq = clampf(-r->vz / 300, 0.4f, 1);
                game_fx(g, SPR_SPLAT_DUST, r->x, r->y - support + 4, 22 * persp(r->y), 0.35f);
            }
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
    (void)g;
    float sc = rider_scale(r);
    int id = RIDER_SPR[r->type];
    art_shadow(id,r->x,r->y+1,r->z,sc,r->dir);
    if (r->state == R_TUMBLE) { /* wipeout frame, spinning a bit less since the pose already sells the fall */
        id = RIDER_FALL[r->type];
        float cx = r->x, cy = r->y - r->z - 40 * sc, a = r->tum_rot * 0.55f * -r->dir, sn = sinf(a), cs = cosf(a);
        float ax = cx - r->dir * 40 * sc * sn, ay = cy + 40 * sc * cs;
        float fade = r->t > 1.1f ? (1.4f - r->t) / 0.3f : 1;
        spr(id, ax, ay, sc, r->dir, a, col_alpha(WHITE, clampf(fade, 0, 1)));
        if (r->t < 1.0f)
            for (int k = 0; k < 3; k++) {
                float an = B.t * 6 + k * 2.1f;
                spr(SPR_SPARK, r->x + cosf(an) * 18 * sc, r->y - r->z - 86 * sc + sinf(an) * 5 * sc, 5 * sc, 1, an, 0xFFE040FF);
            }
        return;
    }
    int air = r->z > 6 && r->vz != 0;
    float tilt = r->z > 4 ? -0.22f * (r->vz > 0 ? 1 : -0.6f) : 0;
    /* push cycle: every ~1.2 s the rider kicks/pumps (push frame) then cruises */
    float cyc = fmodf(B.t * 0.85f + r->wob, 1.0f);
    int push = !air && cyc < 0.32f;
    if (air) id = RIDER_AIR[r->type];
    else id = art_frame(id,.5f+.5f*cosf(2*M_PI*cyc));
    float bob = 0.025f * sinf(B.t * 7 + r->wob);
    float sq = r->sq > 0 ? r->sq : 0, st = air ? 0.06f * clampf(r->vz / 300, -1, 1) : 0;  /* stretch up, squash on landing */
    float sx = sc * (1 + 0.22f * sq - st), sy = sc * (1 + bob - 0.25f * sq + st);
    /* upper body bobs/leans over the rigid ride (mesh rows, cutout-style secondary motion) */
    float lean = push ? 2.5f : 1.2f;
    spr_wave(id, r->x, r->y - r->z, sx, sy, r->dir, tilt, WHITE, 0, 1, lean, 0, B.t * 7 + r->wob + 1.57f, -24, -84);
    if (r->hurt > 0) spr_wave(id, r->x, r->y - r->z, sx, sy, r->dir, tilt, 0xFFFFFFB0, 1, 1, lean, 0, B.t * 7 + r->wob + 1.57f, -24, -84);
    if (r->z > 6) { /* airborne = 1-hit vulnerable */
        float cx, cy;
        rider_center(r, &cx, &cy);
        ring(cx, cy, 40 * sc + 4 * sinf(B.t * 14), 0xFFE040C0, 2);
        text_c(cx, cy - 34 * sc, 0.44f, 0xFFE848FF, "AIR!");
    }
}

/* -------------------------------------------------------------------- boss */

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
    pp(&fp, 2.0f, -62, hx, hy);   /* the painted head */
    pp(&p, -WHEEL_LX, -1.5f, &wx[0], &wy[0]);
    pp(&p, WHEEL_LX, -1.5f, &wx[1], &wy[1]);
}

static void grindz_init(Game *g) {
    art_load_boss(ART_BOSS_GRINDZ);
    for (int i = 0; i < MAX_RIDERS; i++) B.r[i].state = R_OFF;
    B.t = 0; B.phase = 1; B.roar = 0; B.squash = 0; B.vdir = 1;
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
        sound_play(SFX_WARN);
        game_popup(g, B.x, B.y - 190, 0xFFE040FF, "SKATE SESH!");
    } else if (roll < sesh + slam) {
        float px, py;
        int who = game_nearest_player(g, 320, 300, &px, &py);
        B.tx = who >= 0 ? clampf(px + frand(-60, 60), 110, 530) : frand(120, 520);
        B.ty = frand(374, 394);
        B.fx = B.x; B.fy = B.y;
        B.slam_dmg = 0;
        B.last_slam_pl = -1;
        game_warn(g);
        B.slam_need = SLAM_NEED_BASE + SLAM_NEED_PER_PLAYER * (nplayers(g) - 1);
        set_state(B_LAUNCH, 0.8f);
    } else {
        B.throws_left = B.phase == 3 ? 2 : 1;
        float px, py;
        int who = game_nearest_player(g, 320, 300, &px, &py);
        B.target_pl = who;
        B.tx = who >= 0 ? clampf(px + frand(-40, 40), 90, 550) : frand(120, 520);
        B.ty = who >= 0 ? clampf(py + frand(-30, 30), 200, 420) : frand(260, 400);
        game_warn(g);
        set_state(B_THROW, THROW_T[B.phase]);
    }
}

static void grindz_update(Game *g, float dt) {
    B.t += dt;
    B.squash = lerpf(B.squash, 0, clampf(dt * 7, 0, 1));
    B.vdir = lerpf(B.vdir, B.dir, clampf(dt * 12, 0, 1));  /* eased turnaround (drawn as a quick flip-squash) */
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
            game_hitstop(g, 0.1f);
            game_rumble(g, -1, 0.35f);
            game_banner(g, phase == 2 ? "GNARLY!" : "DEAD MAN'S SESSION!", 2.2f);
            sound_play(SFX_ROAR);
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
            Proj *p = game_spawn_proj(g, hx, hy - 30, B.tx, B.ty, ITEM_SPEED[B.phase] * 1.05f, 70, 52, 4 + (nplayers(g) > 2), DMG_BIGBOARD, 0x1E5FD0FF);
            if (p) { p->target_pl = B.target_pl; p->kind = PK_BIGBOARD; p->splat = 0xB0A89050; }
            game_popup(g, hx, hy - 60, 0xFF8040FF, "HEADS UP!");
            sound_play_at(SFX_BREACH, hx);
            if (--B.throws_left > 0) {
                B.target_pl = -1;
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
            game_damage_boss(g, B.last_slam_pl, 25, B.x, B.y - B.z - 120);
            game_add_score(g, B.last_slam_pl, 600, B.x, B.y - B.z - 140, NULL);
            game_add_overdrive(g, 16.0f);
            game_popup(g, B.x, B.y - B.z - 170, 0x60FF60FF, "HE BAILED!");
            sound_play_at(SFX_BLOCK, B.x);
            game_hitstop(g, 0.11f);
            game_rumble(g, -1, 0.25f);
            game_spark(g, B.x, B.y - B.z - 120, 70);
            set_state(B_BAIL, 1.0f); B.spin = 0;
        } else if (u >= 1) set_state(B_DROP, 0.22f);
        break;
    case B_DROP:
        B.z = lerpf(B.ty - 250, 0, u * u);
        if (u >= 1) {
            sound_play_at(SFX_SLAM, B.x);
            game_damage_team(g, DMG_SLAM, B.x, B.y - 20);
            game_popup(g, B.x, B.y - 80, 0xFF6060FF, "SLAM!");
            game_shake(g, 18);
            game_hitstop(g, 0.07f);
            B.squash = 1;
            game_particles(g, B.x, B.y, 18, 0xD8D8D0FF, 320, 7, 500);
            game_fx(g, SPR_SPLAT_DUST, B.x, B.y - 10, 110, 0.6f);
            set_state(B_RECOVER, 0.8f);
        }
        break;
    case B_BAIL:
        B.spin += dt * 9;
        B.z = (B.ty - 250) * (1 - u * u) + sinf(u * M_PI) * 40;
        if (u >= 1) {
            B.z = 0; B.spin = 0;
            game_particles(g, B.x, B.y, 14, 0xFFF080FF, 200, 5, 300);
            game_fx(g, SPR_SPLAT_DUST, B.x, B.y - 10, 80, 0.5f);
            B.squash = 0.8f;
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
static void draw_obstacle(const Obstacle *o) {
    float x0 = o->x0, x1 = o->x1, y0 = o->y0, y1 = o->y1, h = o->h * persp((y0 + y1) / 2), d = y1 - y0;
    switch (o->kind) {
    case OB_LEDGE:  spr_box(SPR_OB_LEDGE, x0 - 6, y0 - h - d * 0.9f, x1 - x0 + 12, y1 + 4 - (y0 - h - d * 0.9f), WHITE); break;
    case OB_MANUAL: spr_box(SPR_OB_MANUAL, x0 - 6, y0 - h - d * 0.9f, x1 - x0 + 12, y1 + 4 - (y0 - h - d * 0.9f), WHITE); break;
    case OB_STAIRS: spr_box(SPR_OB_STAIRS, x0 - 10, y0 - h - 40, x1 - x0 + 20, y1 + 4 - (y0 - h - 40), WHITE); break;
    case OB_KICKER: spr_box(SPR_OB_KICKER, x0 - 4, y1 - h - 22, x1 - x0 + 8, 26 + h, WHITE); break;
    }
}

static void grindz_draw_back(Game *g) {
    (void)g;
    art_bg(ART_BG_GRINDZ, B.t, B.phase >= 3 ? 0xFFB698FF : (B.phase == 2 ? 0xF7D7B8FF : WHITE));
}

static void grindz_draw_boss(Game *g) { (void)g; /* everything is depth-sorted in draw_front */ }

static void draw_board(const Pose *bp, int mask, u32 col) {
    float ang = atan2f(bp->s, bp->c);
    for (int w = 0; w < 2; w++) {
        if (!(mask & (1 << w))) continue;
        float wx, wy;
        pp(bp, w ? WHEEL_LX : -WHEEL_LX, -1.5f, &wx, &wy);
        spr(SPR_GRINDZ_WHEEL, wx, wy, bp->sc, bp->dir, ang + B.t * 8, col);
    }
    spr(SPR_GRINDZ_DECK, bp->x, bp->y, bp->sc, bp->dir, ang, col);
}

static float throw_lean(float u) {
    return u < .8f ? -.18f * (u / .8f) : -.18f + .5f * (u - .8f) / .2f;
}

static int held_board(Pose *board) {
    if (B.state != B_THROW || B.dur <= 0 || B.st >= B.dur * .97f) return 0;
    float lean = throw_lean(B.st / B.dur);
    Pose fp = boss_pose();
    float dh = deck_height(V_LONGBOARD);
    fp.y -= dh * fp.sc * fp.c;
    fp.x += fp.dir * dh * fp.sc * fp.s;
    *board = mkpose(0, 0, .08f * sinf(B.t * 10) + lean, fp.sc * 1.05f, B.dir);
    pp(&fp, 14 + 30 * sinf(lean), -80, &board->x, &board->y);
    return 1;
}

static void draw_grindz(Game *g) {
    (void)g;
    Pose p = boss_pose();
    float dh = deck_height(V_LONGBOARD);
    art_shadow(SPR_GRINDZ,B.x,B.y+2,B.z,p.sc,p.dir);
    if (B.state == B_DEAD) { /* flat on his back, board rolled away */
        Pose bp = mkpose(B.x + 80, B.y, 0, p.sc, 1);
        draw_board(&bp, 3, WHITE);
        spr(SPR_GRINDZ, B.x - 20, B.y - 6, p.sc, 1, -1.45f, WHITE);
        return;
    }
    int mask = (B.wheel_hp[0] > 0 ? 1 : 0) | (B.wheel_hp[1] > 0 ? 2 : 0);
    Pose bp = p;
    if (B.state == B_HANG) bp = mkpose(B.x, B.y - B.z, 0.25f * sinf(B.t * 7), p.sc, B.dir);
    float ang = atan2f(p.s, p.c);
    Pose fp = p; fp.y -= dh * p.sc * p.c; fp.x += p.dir * dh * p.sc * p.s;
    /* frames: cruise body, throw wind-up (arms overhead), launch/air pose */
    int air = B.state == B_LAUNCH || B.state == B_HANG || B.state == B_DROP || B.state == B_BAIL;
    float u = B.dur > 0 ? clampf(B.st / B.dur, 0, 1) : 0;
    int id = SPR_GRINDZ;
    if (B.state == B_THROW) id = art_frame(SPR_GRINDZ_THROW,fminf(u*4,(1-u)*12));
    else if (air) id = art_frame(SPR_GRINDZ_LAUNCH,B.state == B_LAUNCH ? (u-.18f)*4 : 1);
    float sq = B.squash;
    if (B.state == B_LAUNCH && u < 0.35f) sq += 0.6f * sinf(u / 0.35f * 3.14159f);   /* crouch: anticipation before the launch */
    float turn = clampf(fabsf(B.vdir), 0.25f, 1);
    float sx = p.sc * (1 + 0.12f * sq) * turn, sy = p.sc * (1 - 0.14f * sq);
    float lean = 0;
    if (B.state == B_THROW) lean = throw_lean(u);  /* rear back, then whip forward */
    /* beard / cardigan / hair: rows above the hips sway (secondary motion) */
    float sway = B.state == B_CRUISE ? 2.2f : (air ? 3.5f : 1.5f);
    spr_wave(id, fp.x, fp.y, sx, sy, p.dir, ang + lean, WHITE, 0, 1, sway, 0.03f, B.t * 6, -25, -80);
    if (B.hurt > 0) spr_wave(id, fp.x, fp.y, sx, sy, p.dir, ang + lean, 0xFFFFFF90, 1, 1, sway, 0.03f, B.t * 6, -25, -80);
    if (B.roar > 0) spr_wave(id, fp.x, fp.y, sx, sy, p.dir, ang + lean, col_alpha(0xFF3020FF, 0.2f + 0.2f * sinf(B.t * 30)), 1, 1, sway, 0.03f, B.t * 6, -25, -80);
    draw_board(&bp, mask, WHITE);
    Pose ob;
    if (held_board(&ob)) {
        ring(ob.x, ob.y, 26, 0xFFE444FF, 3);
        draw_board(&ob, 3, 0xFFD0D0FF);
    }
    if (B.state == B_SUMMON) text_c(B.x, B.y - 180, 0.8f, WHITE, "TWEEET!");
    float hx, hy, wx[2], wy[2];
    boss_weak(&hx, &hy, wx, wy);
    if (B.state == B_STUN) for (int k = 0; k < 4; k++) {
        float a = B.t * 5 + k * 1.57f;
        spr(SPR_SPARK, hx + cosf(a) * 30, hy - 30 + sinf(a) * 8, 7, 1, a, 0xFFE040FF);
    }
    /* weak point markers */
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
        float u = clampf(B.st / B.dur, 0, 1), blink = 0.45f + 0.4f * u + 0.3f * (sinf(B.t * (10 + 22 * u)) > 0);
        ring(B.tx, B.ty, 50, col_alpha(0xFF3030FF, blink), 4);
        ring(B.tx, B.ty, 50 * (1 - u) + 10, 0xFFE040E0, 2);
        thick_line(B.tx - 60, B.ty, B.tx - 30, B.ty, 3, col_alpha(0xFF3030FF, blink));
        thick_line(B.tx + 30, B.ty, B.tx + 60, B.ty, 3, col_alpha(0xFF3030FF, blink));
    }
    if (B.state == B_LAUNCH || B.state == B_HANG) {
        float f = clampf(B.slam_dmg / (float)B.slam_need, 0, 1);
        float px = clampf(B.tx, 140, 500);
        text_c(px, B.ty - 70, 0.7f, 0xFFE040FF, "HIT HEAD OR WHEELS!");
        bar(px - 60, B.ty - 44, 120, 10, f, 0x60FF60FF, 0x400000FF);
    }
}

/* -------------------------------------------------------- projectiles look */
static void grindz_draw_proj(Game *g, const Proj *p) {
    (void)g;
    float r = p->cur_r, a = p->spin * 1.6f;
    ellipse(p->x + r * 0.2f, p->y + r * 0.4f, r * 0.9f, r * 0.5f, 0x00000040);
    switch (p->kind) {
    case PK_BOARD: spr(SPR_BOARD, p->x, p->y, r * 1.35f, 1, a, WHITE); break;
    case PK_WHEEL: spr(SPR_WHEEL, p->x, p->y, r * 1.1f, 1, a, WHITE); break;
    case PK_BAR:   spr(SPR_BAR, p->x, p->y, r * 1.2f, 1, a, WHITE); break;
    case PK_BIGBOARD: {
        Pose bp = mkpose(p->x, p->y + r * 0.1f, a, r * 2.2f / 56.0f * 1.25f, 1);
        draw_board(&bp, 3, WHITE);
        if (p->hp > 1) for (int k = 0; k < p->hp; k++) disc(p->x - 12 + k * 8, p->y - r - 10, 3, 0xFFE040FF);
        break;
    }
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
        result = HIT_SIDE_TARGET;
        if (r < 20) return result;
    }
    if (B.state != B_DEAD) {
        /* Skill shot: blast the giant spare board out of Grindz's hands during B_THROW! */
        Pose ob;
        if (held_board(&ob)) {
            float ox = ob.x, oy = ob.y;
            if (near(ox, oy, x, y, 26 + r)) {
                game_damage_boss(g, player, 12 + 2 * power, ox, oy);
                game_add_score(g, player, 450, ox, oy - 30, "DROPPED!");
                game_add_overdrive(g, 12.0f);
                sound_play_at(SFX_BLOCK, ox);
                game_hitstop(g, 0.06f);
                game_rumble(g, player, 0.14f);
                game_particles(g, ox, oy, 16, 0xFFE060FF, 240, 5, 220);
                set_state(B_STUN, 1.0f);
                return HIT_WEAK;
            }
        }
        float hx, hy, wx[2], wy[2];
        boss_weak(&hx, &hy, wx, wy);
        float sc = boss_scale();
        int mult = (B.state == B_LAUNCH || B.state == B_HANG || B.state == B_BAIL || B.state == B_STUN) ? 2 : 1;
        /* Pick single best/closest weak spot so wide blasts don't triple-dip head + both wheels */
        int hit_head = near(hx, hy, x, y, 9 * sc + 7 + r);
        int hit_w = -1;
        float best_wd2 = 1e12f;
        for (int w = 0; w < 2; w++) {
            if (B.wheel_hp[w] <= 0) continue;
            float rr = 3.4f * sc + 9 + r;
            float d2 = (wx[w] - x) * (wx[w] - x) + (wy[w] - y) * (wy[w] - y);
            if (d2 < rr * rr && d2 < best_wd2) { best_wd2 = d2; hit_w = w; }
        }
        if (hit_head && (hit_w < 0 || ((hx - x) * (hx - x) + (hy - y) * (hy - y)) <= best_wd2)) {
            int dmg = HEAD_DMG * power * mult;
            game_damage_boss(g, player, dmg, hx, hy);
            B.hurt = 0.1f;
            if (B.state == B_LAUNCH || B.state == B_HANG) { B.slam_dmg += dmg; B.last_slam_pl = player; }
            return HIT_WEAK;
        }
        if (hit_w >= 0) {
            int w = hit_w;
            int dmg = WHEEL_DMG * power * mult;
            game_damage_boss(g, player, dmg, wx[w], wy[w]);
            B.wheel_hp[w] -= power;
            B.hurt = 0.1f;
            if (B.state == B_LAUNCH || B.state == B_HANG) { B.slam_dmg += dmg; B.last_slam_pl = player; }
            if (B.wheel_hp[w] <= 0) {
                B.wheel_regrow[w] = 7.0f;
                game_damage_boss(g, player, 10, wx[w], wy[w]);
                game_add_score(g, player, 350, wx[w], wy[w] - 20, NULL);
                game_add_overdrive(g, 12.0f);
                game_popup(g, wx[w], wy[w] - 30, 0xFFB040FF, "WOBBLE!");
                sound_play_at(SFX_BLOCK, wx[w]);
                game_particles(g, wx[w], wy[w], 10, 0xF0E6B0FF, 220, 5, 300);
                game_particles_k(g, wx[w], wy[w], 8, 0xFFD040FF, 360, 3, 300, PK_STREAK);
                game_spark(g, wx[w], wy[w], 46);
                game_hitstop(g, 0.06f);
                game_rumble(g, player, 0.15f);
                if (B.state == B_CRUISE || B.state == B_THROW || B.state == B_SUMMON) set_state(B_STUN, 1.2f);
            }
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
    .base_hp = 420,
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
