#include <stdlib.h>
#include <math.h>
#include "park_world.h"
#include "game.h"
#include "art.h"

/* World +Z runs South -> North along Flushing Meadows-Corona Park, +Y is up.
 * The progress marker is where the bottom of the screen meets the path.
 * Order matches real geography:
 *   Willow Lake -> Meadow Lake -> LIE & Soccer Fields -> Maloof Skatepark ->
 *   Queens Theatre & NY State Pavilion -> Queens Zoo -> NY Hall of Science ->
 *   Unisphere Circular Reflecting Pool. */
const float SECTOR_Z[SEC_COUNT] = {0, 50, 96, 148, 200, 250, 300, 348};
const float SLOT_D[4] = {13, 18, 15, 11};
const float SLOT_WX[4] = {-17, -6, 6, 17};
#define FOCAL 480.f
#define SKYLINE 219.f
static float path(float z) { return 11 * sinf(z * .022f); }
float park_path(float z) { return path(z); }

ParkCamera park_camera_ex(float progress, float speed, float yaw_off, float pitch,
                          float roll, float y_off, float focal, float branch_x) {
    float z = progress - 30, x = path(z) + branch_x;
    float yaw = atanf((path(z + 45) - path(z)) / 45) + yaw_off;
    float step = speed * .008f;
    float f = focal > 100.f ? focal : FOCAL;
    return (ParkCamera){
        x + step * sinf(progress * .38f),
        16.5f + y_off + step * sinf(progress * .76f),
        z, sinf(yaw), cosf(yaw),
        yaw, pitch, roll, f, SKYLINE + pitch * f, 0.0f
    };
}

ParkCamera park_camera(float progress, float speed) {
    return park_camera_ex(progress, speed, 0, 0, 0, 0, FOCAL, 0);
}

ParkCamera park_camera_orbit(float angle, float radius, float y, float pitch, float focal) {
    float cx = path(364), cz = 396.0f;
    float x = cx + sinf(angle) * radius;
    float z = cz - cosf(angle) * radius;
    float yaw = atan2f(cx - x, cz - z);
    float f = focal > 100.f ? focal : FOCAL;
    return (ParkCamera){
        x, y, z, sinf(yaw), cosf(yaw),
        yaw, pitch, 0.0f, f, SKYLINE + pitch * f, 0.0f
    };
}

float park_project3d(ParkCamera c, float wx, float wy, float wz, float *x, float *y) {
    float dx = wx - c.x, dy = wy - c.y, dz = wz - c.z;
    float rx = dx * c.cs - dz * c.sn;
    float rz = dx * c.sn + dz * c.cs;
    float cp = cosf(c.pitch), sp = sinf(c.pitch);
    float cr = cosf(c.roll), sr = sinf(c.roll);
    float y1 = dy * cp - rz * sp;
    float z1 = dy * sp + rz * cp;
    float x2 = rx * cr + y1 * sr;
    float y2 = -rx * sr + y1 * cr;
    float f = c.focal > 100.f ? c.focal : FOCAL;
    float k = f / fmaxf(z1, 2.0f);
    *x = 320.0f + x2 * k;
    *y = SKYLINE - y2 * k;
    return z1 > 2.0f ? k : -k;
}

float park_ground(ParkCamera c, float lateral, float z, float *x, float *y) {
    float k = park_project3d(c, path(z) + lateral, 0.0f, z, x, y);
    return fabsf(k);
}

#ifdef GEKKO
extern Mtx GXmodelView2D;
typedef guVector V;
#define P(x,y,z) ((V){(x),(y),(z)})
static ParkCamera eye;

/* Same lens as park_project3d. Carry screen shake into the off-axis frustum. */
static void begin_world(ParkCamera c) {
    eye = c;
    float f = c.focal > 100.f ? c.focal : FOCAL;
    float cx = 320 + GXmodelView2D[0][3], cy = SKYLINE + GXmodelView2D[1][3];
    Mtx44 lens;
    guFrustum(lens, cy * 2 / f, (cy - 480) * 2 / f, (-view_margin - cx) * 2 / f,
              (640 + view_margin - cx) * 2 / f, 2, 600);
    float cp = cosf(c.pitch), sp = sinf(c.pitch);
    float cr = cosf(c.roll), sr = sinf(c.roll);
    float r00 = cr * c.cs - sr * sp * c.sn, r01 = sr * cp,  r02 = -cr * c.sn - sr * sp * c.cs;
    float r10 = -sr * c.cs - cr * sp * c.sn, r11 = cr * cp, r12 = sr * c.sn - cr * sp * c.cs;
    float r20 = -cp * c.sn,                  r21 = -sp,     r22 = -cp * c.cs;
    Mtx view = {
        {r00, r01, r02, -(r00 * c.x + r01 * c.y + r02 * c.z)},
        {r10, r11, r12, -(r10 * c.x + r11 * c.y + r12 * c.z)},
        {r20, r21, r22, -(r20 * c.x + r21 * c.y + r22 * c.z)}
    };
    GX_LoadProjectionMtx(lens, GX_PERSPECTIVE);
    GX_LoadPosMtxImm(view, GX_PNMTX0);
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetCullMode(GX_CULL_NONE);
}

static void end_world(void) {
    Mtx44 lens;
    guOrtho(lens, 0, 480, -view_margin, 640 + view_margin, 0, 1000);
    GX_LoadProjectionMtx(lens, GX_ORTHOGRAPHIC);
    GX_LoadPosMtxImm(GXmodelView2D, GX_PNMTX0);
    GX_SetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
}

static inline void vertex(V p, u32 color) {
    GX_Position3f32(p.x, p.y, p.z);
    GX_Color1u32(color);
}

static float view_depth(float x, float z) {
    return (x - eye.x) * eye.sn + (z - eye.z) * eye.cs;
}

static u32 apply_fog(u32 color, float depth) {
    float fog = (depth - 95.0f) * .0026f;
    if (fog > 0) color = col_lerp(color, 0xB8E4F5FF, fminf(fog, .84f));
    return color;
}

static void face(V a, V b, V c, V d, u32 color) {
    color = apply_fog(color, view_depth((a.x + b.x + c.x + d.x) * .25f, (a.z + b.z + c.z + d.z) * .25f));
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    vertex(a, color); vertex(b, color); vertex(c, color); vertex(d, color);
    GX_End();
}

/* Vertical gradient quad: darker ground AO at bottom (a,b), warm sunlit top (c,d). */
static void face_vgrad(V a, V b, V c, V d, u32 bot, u32 top) {
    float zavg = view_depth((a.x + b.x + c.x + d.x) * .25f, (a.z + b.z + c.z + d.z) * .25f);
    bot = apply_fog(bot, zavg);
    top = apply_fog(top, zavg);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    vertex(a, bot); vertex(b, bot); vertex(c, top); vertex(d, top);
    GX_End();
}

/* Soft ground contact shadow offset opposite the afternoon sun (+X, +Z). */
static void shadow_box(float x, float z, float w, float d) {
    float l = x - w * .52f + 1.2f, r = x + w * .52f + 2.4f;
    float n = z - d * .52f + 0.6f, f = z + d * .52f + 1.8f;
    face(P(l, .05f, n), P(r, .05f, n), P(r, .05f, f), P(l, .05f, f), 0x20354654);
}

/* Sunlit 3D box with warm top highlight, cool shadow side, and ground AO gradient. */
static void box(float x, float y, float z, float w, float h, float d, u32 color) {
    float l = x - w * .5f, r = x + w * .5f, n = z - d * .5f, f = z + d * .5f, t = y + h;
    u32 front_bot = col_lerp(color, 0x1A2B48FF, .16f);
    u32 front_top = col_lerp(color, 0xFFF7DCFF, .10f);
    float front = eye.z < z ? n : f;
    face_vgrad(P(l, y, front), P(r, y, front), P(r, t, front), P(l, t, front), front_bot, front_top);
    face(P(l, t, n), P(r, t, n), P(r, t, f), P(l, t, f), col_lerp(color, 0xFFFBE6FF, .30f));
    float a = x < eye.x ? r : l;
    u32 side_col = col_lerp(color, 0x10254BFF, a == r ? .38f : .14f);
    face_vgrad(P(a, y, n), P(a, y, f), P(a, t, f), P(a, t, n),
               col_lerp(side_col, 0x0B1830FF, .18f), side_col);
}

/* Angled structural beam/strut in 3D space (tripod legs, handrails, cables). */
static void strut(V a, V b, float r, u32 color) {
    V dx = P(r, 0, 0), dy = P(0, r, 0), dz = P(0, 0, r);
    face(P(a.x - dx.x, a.y, a.z), P(a.x + dx.x, a.y, a.z),
         P(b.x + dx.x, b.y, b.z), P(b.x - dx.x, b.y, b.z), color);
    face(P(a.x, a.y - dy.y, a.z - dz.z), P(a.x, a.y + dy.y, a.z + dz.z),
         P(b.x, b.y + dy.y, b.z + dz.z), P(b.x, b.y - dy.y, b.z - dz.z), col_lerp(color, 0x182748FF, .28f));
}

static const float cs[13] = {1, .866f, .5f, 0, -.5f, -.866f, -1, -.866f, -.5f, 0, .5f, .866f, 1};
static V radial(float x, float y, float z, float r, int i) {
    return P(x + r * cs[i % 12], y, z + r * cs[(i + 9) % 12]);
}

/* Faceted trunks, towers, canopies and circular buildings with warm sun & cool bounce. */
static void taper(float x, float y, float z, float base, float top, float h, u32 color) {
    for (int i = 0; i < 12; i++) {
        float sun = -.55f * cs[i] + .35f * cs[(i + 9) % 12];
        u32 c = sun > 0 ? col_lerp(color, 0xFFF6D6FF, sun * .26f)
                        : col_lerp(color, 0x13264AFF, -sun * .46f + .10f);
        u32 bot = col_lerp(c, 0x10203CFF, .14f);
        face_vgrad(radial(x, y, z, base, i), radial(x, y, z, base, i + 1),
                   radial(x, y + h, z, top, i + 1), radial(x, y + h, z, top, i), bot, c);
    }
}

/* Horizontal flat disc (circular pools, pond lily pads, saucer roofs). */
static void disc3d(float x, float y, float z, float r, int segs, u32 color) {
    for (int i = 0; i < segs; i++) {
        float a0 = i * 6.283185f / segs, a1 = (i + 1) * 6.283185f / segs;
        face(P(x, y, z), P(x + r * cosf(a0), y, z + r * sinf(a0)),
             P(x + r * cosf(a1), y, z + r * sinf(a1)), P(x, y, z), color);
    }
}

/* Hollow circular wall / ring (reflecting pool coping, Astral Fountain rim). */
static void ring_wall(float x, float y, float z, float r_in, float r_out, float h, int segs, u32 color) {
    for (int i = 0; i < segs; i++) {
        float a0 = i * 6.283185f / segs, a1 = (i + 1) * 6.283185f / segs;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        float shade = .18f + .18f * c0;
        u32 side = col_lerp(color, 0x182748FF, shade);
        u32 top = col_lerp(color, 0xFFFCEBFF, .25f);
        face(P(x + r_out * c0, y, z + r_out * s0), P(x + r_out * c1, y, z + r_out * s1),
             P(x + r_out * c1, y + h, z + r_out * s1), P(x + r_out * c0, y + h, z + r_out * s0), side);
        face(P(x + r_in * c0, y + h, z + r_in * s0), P(x + r_out * c0, y + h, z + r_out * s0),
             P(x + r_out * c1, y + h, z + r_out * s1), P(x + r_in * c1, y + h, z + r_in * s1), top);
        face(P(x + r_in * c0, y, z + r_in * s0), P(x + r_in * c1, y, z + r_in * s1),
             P(x + r_in * c1, y + h, z + r_in * s1), P(x + r_in * c0, y + h, z + r_in * s0), col_lerp(side, BLACK, .2f));
    }
}

/* --------------------------------------------------------------- props */
static void bench(float x, float z, int side) {
    shadow_box(x, z, 4.0f, 11.2f);
    for (int j = -1; j <= 1; j += 2) {
        box(x, 0, z + j * 4, 3.5f, 2.5f, .48f, 0x263E4AFF);
        box(x + side * 1.6f, 2, z + j * 4, .42f, 4, .48f, 0x263E4AFF);
    }
    for (int j = -1; j <= 1; j++) {
        box(x + j, 2.5f, z, .92f, .45f, 11, 0xC67840FF);
        box(x + side * 1.6f, 4 + j, z, .5f, .85f, 11, 0xB86538FF);
    }
}

static void parks_sign(float x, float z) {
    shadow_box(x, z, 5.0f, 2.0f);
    box(x, 0, z, .5f, 9.5f, .5f, 0x1D5C32FF);
    box(x, 6.2f, z, 5.2f, 3.6f, .45f, 0x1F6B38FF);
    box(x, 7.2f, z - .26f, 4.0f, .6f, .1f, WHITE);
    box(x, 6.0f, z - .26f, 3.2f, .45f, .1f, 0xD8F2D8FF);
    box(x, 5.1f, z - .26f, 2.4f, .35f, .1f, 0xF5D242FF);
}

static void flowerbed(float x, float z, float time) {
    box(x, 0, z, 4.8f, .8f, 10.0f, 0x5B4030FF);
    box(x, .8f, z, 4.2f, .6f, 9.4f, 0x357E38FF);
    static const u32 BLOOMS[4] = {0xFF6B8BFF, 0xFFD94AFF, 0xFF8C42FF, 0xFFF4E0FF};
    for (int k = 0; k < 5; k++) {
        float fx = x + ((k % 2) ? 1.1f : -1.1f) + .2f * sinf(time * 2 + k);
        float fz = z - 3.6f + k * 1.8f;
        box(fx, 1.4f, fz, 1.0f, .9f, 1.0f, BLOOMS[k % 4]);
    }
}

static void reeds(float x, float z, float time) {
    for (int k = 0; k < 8; k++) {
        float a = x + 1.6f * sinf(2.1f * k), b = z + .65f * k;
        float top = a + .65f * sinf(k + time * 1.7f);
        float h = 2.4f + (k * 3) % 5;
        face(P(a - .23f, .1f, b), P(a + .23f, .1f, b), P(top + .11f, h, b), P(top - .11f, h, b),
             k % 2 ? 0x5BA046FF : 0xB3CB52FF);
        if (k % 3 == 0) box(top, h, b, .5f, 1.5f, .5f, 0x8F4B28FF);
    }
}

static void crown(float x, float y, float z, float size, u32 leaves) {
    taper(x, y, z, size * .48f, size, size * .48f, col_lerp(leaves, 0x133C4BFF, .34f));
    taper(x, y + size * .48f, z, size, size * .72f, size * .72f, leaves);
    taper(x, y + size * 1.2f, z, size * .72f, 0, size * .4f, col_lerp(leaves, 0xE6F972FF, .36f));
}

/* Drooping weeping willow tree for Willow Lake banks. */
static void willow_tree(float x, float z, float h, float time) {
    taper(x + 2, .05f, z + 1, 12, 0, .01f, 0x204E5650);
    box(x, 0, z, 2.8f, h, 2.8f, 0x6E4C34FF);
    crown(x, h - 3, z, 11.0f, 0x6AA842FF);
    for (int k = 0; k < 6; k++) {
        float ang = k * 1.0472f;
        float fx = x + 8.5f * cosf(ang), fz = z + 8.5f * sinf(ang);
        float sway = sinf(time * 1.5f + k) * 1.1f;
        face_vgrad(P(fx - 1.2f + sway, 2.5f, fz), P(fx + 1.2f + sway, 2.5f, fz),
                   P(fx + 1.4f, h + 1.0f, fz), P(fx - 1.4f, h + 1.0f, fz),
                   0x8EC450FF, 0x518F3EFF);
    }
}

/* World's Fair promenade double-globe lamp + blue/orange 1964 Fair banner! */
static void fair_lamp(float x, float z, int side, float time, int banner_idx) {
    shadow_box(x, z, 2.2f, 2.2f);
    box(x, 0, z, .6f, 21, .6f, 0x263B4CFF);
    box(x, 0, z, 1.7f, 2.8f, 1.7f, 0x2D4456FF);
    box(x - side * 1.4f, 20.5f, z, 4.4f, .5f, .55f, 0x263B4CFF);
    for (int g = 0; g < 2; g++) {
        float gx = x - side * (g ? 3.2f : -0.4f);
        taper(gx, 20.8f, z, 1.4f, 1.6f, 1.3f, 0xFFF3C4FF);
        taper(gx, 22.1f, z, 1.6f, 0.0f, 1.1f, 0xFFFBE6FF);
    }
    /* Fluttering blue/orange World's Fair pennant banner hanging from pole */
    u32 bcol = banner_idx % 2 ? 0x1E6AC8FF : 0xF57C24FF;
    float bx = x - side * 2.2f;
    float flutter = sinf(time * 3.4f + z * .15f) * 0.6f;
    box(bx, 18.2f, z, 3.2f, .28f, .28f, 0x354B5EFF);
    face_vgrad(P(bx - 1.3f + flutter, 12.2f, z), P(bx + 1.3f + flutter, 12.2f, z),
               P(bx + 1.3f, 18.0f, z), P(bx - 1.3f, 18.0f, z),
               col_lerp(bcol, 0xFFF0C0FF, .18f), bcol);
}

/* ------------------------------------------------------------- landscape */
static int landmark_clears_tree(int i, int dir) {
    if (dir == -1 && (i == 3 || (i >= 7 && i <= 10) || i == 15 || i == 16 ||
                      (i >= 26 && i <= 31) || (i >= 33 && i <= 42))) return 1;
    if (dir == 1 && ((i >= 8 && i <= 10) || (i >= 12 && i <= 16) ||
                     (i >= 20 && i <= 23))) return 1;
    return 0;
}

static void landscape(float time) {
    for (int i = -6; i < 55; i++) {
        float z = i * 8, f = z + 8, a = path(z), b = path(f);
        /* A strip spans both sides of the path, including the orbit's side views. */
        if (view_depth(a, z) < -12 - 180 * fabsf(eye.sn) || fabsf(z - eye.z) > 360) continue;
        int willow = (i < 6);              /* Willow Lake wetland: water on both sides */
        int meadow = (i >= 6 && i < 12);   /* Meadow Lake: wide lake on west (left) */
        int fields = (i >= 12 && i < 16);  /* Soccer fields on east (right) */
        int fair = (i >= 17);              /* World's Fair Promenade north of LIE */
        for (int dir = -1; dir <= 1; dir += 2) {
            float l = (fair ? 23.0f : 21.5f) * dir;
            float r = (fair ? 24.5f : 23.0f) * dir;
            int water = willow || (meadow && dir == -1);
            u32 ground_col;
            if (water) ground_col = willow ? 0x298196FF : 0x2990C2FF;
            else if (fields && dir == 1) ground_col = (i % 2) ? 0x4EA640FF : 0x5CB54CFF; /* mowed soccer pitch stripes! */
            else ground_col = (i % 2) ? 0x73B048FF : 0x7CB850FF;
            face(P(a + r, 0, z), P(a + 165 * dir, 0, z), P(b + 165 * dir, 0, f), P(b + r, 0, f), ground_col);
            u32 curb = willow ? 0x8A6340FF : (fair ? 0xE6DFCCFF : 0xF0E2BAFF);
            face(P(a + l, 0, z), P(a + r, 0, z), P(b + r, 0, f), P(b + l, 0, f), curb);
            if (water) {
                if (willow || i % 2 == 0) reeds(a + dir * 25.5f, z, time);
                face(P(a + r, .04f, z), P(a + dir * 32, .04f, z), P(b + dir * 32, .04f, f),
                     P(b + r, .04f, f), willow ? 0x3BA094FF : 0x45C0C4FF);
                for (int k = 0; k < 5; k++)
                    box(a + dir * (29 + ((i + 8) * 17 + k * 13) % 55 + sinf(time * 1.2f + k)),
                        .05f, z + k, 4.6f, .07f, .26f, 0xA8EEFAFF);
                if (willow && i % 2 == 1) {
                    disc3d(a + dir * 32, .08f, z + 3, 2.3f, 8, 0x4EA244FF);
                    disc3d(a + dir * 38, .08f, z + 6, 1.8f, 8, 0x62B54EFF);
                    box(a + dir * 32, .16f, z + 3, .6f, .5f, .6f, 0xFF9AC4FF); /* lotus bloom */
                }
                if (willow && i % 3 == 0 && !(dir == -1 && i == 3))
                    willow_tree(a + dir * 48, z + 2, 13 + (i + 6) % 4, time);
            } else if (i % 3 == 0 && i < 45 && !landmark_clears_tree(i, dir)) {
                float x = a + dir * (36 + ((i + 9) * 7 + dir * 3) % 14);
                float h = 12 + ((i + 8) * 5 + dir) % 7;
                taper(x + 3, .03f, z + 1, 11, 0, .01f, 0x4C7F32AA);
                box(x, 0, z, 2.8f, h, 2.8f, 0x825436FF);
                float size = 10 + ((i + 6) * 7 + dir + 1) % 5;
                /* Mix lush greens with occasional cherry blossom & golden ginkgo accents */
                u32 leaves = (fair && (i + dir) % 7 == 0) ? 0xF7A4C0FF
                           : (fair && (i + dir) % 5 == 0) ? 0xDFB638FF
                           : ((i + dir) % 2 ? 0x419550FF : 0x6DB842FF);
                crown(x, h - 5, z, size, leaves);
                if (fabsf(z - eye.z) < 155) {
                    crown(x - dir * 6, h - 4, z - 4, 7, col_lerp(leaves, 0x56A540FF, .5f));
                    crown(x + dir * 5, h + 2, z + 2, 9, leaves);
                    crown(x - dir * 6, 0, z + 4, 3.2f, 0x329663FF);
                }
            }
            if (i >= 6 && i < 43 && i % 5 == 1 && !water && !(fields && dir == 1))
                bench(a + dir * 26.5f, z, dir);
            if (fair && i < 42 && i % 6 == 3 && !water && !landmark_clears_tree(i, dir))
                flowerbed(a + dir * 27.5f, z + 3, time);
            if ((i + 6) % 5 == 0 && i >= 5 && i < 44 && !water) {
                if (fair) fair_lamp(a + dir * 25.0f, z, dir, time, i + (dir > 0 ? 1 : 0));
                else {
                    float x = a + dir * 24;
                    shadow_box(x, z, 2.0f, 2.0f);
                    box(x, 0, z, .55f, 20, .55f, 0x213849FF);
                    box(x, 0, z, 1.6f, 3, 1.6f, 0x253943FF);
                    box(x, 19.6f, z, 2.4f, .5f, 2.4f, 0x2D4252FF);
                    box(x, 20, z, 2, 3, 2, 0xFFEDADFF);
                    taper(x, 23, z, 2, 0, 2, 0x244053FF);
                }
            }
            if (willow && i >= -2) {
                float px = a + dir * 22.4f;
                box(px, 0, z, .75f, 3.6f, .75f, 0x6E492EFF);
                box(px, 3.0f, z + 4, .45f, .45f, 8.2f, 0x8A5F3DFF);
            }
        }
        if (z >= 340) continue;
        float hw = fair ? 23.0f : 21.5f;
        /* Cast shadow band across the promenade right under the LIE overpass (z=120..136). */
        int under_lie = (z >= 120 && z < 136);
        u32 road_col = willow ? (i % 2 ? 0xA48C6EFF : 0xAC9474FF)
                     : fair ? (i % 2 ? 0xCFC7B8FF : 0xD8D0C2FF)
                            : (i % 2 ? 0xC5B89FFF : 0xCEC1A8FF);
        if (under_lie) road_col = col_lerp(road_col, 0x26344AFF, .45f);
        face(P(a - hw, 0, z), P(a + hw, 0, z), P(b + hw, 0, f), P(b - hw, 0, f), road_col);
        for (int d = -1; d <= 1; d += 2) {
            float l = (hw - 3.5f) * d, r = hw * d;
            u32 edge_c = willow ? 0x7A5435FF : (fair ? 0x9FA5ACFF : 0xB97B54FF);
            if (under_lie) edge_c = col_lerp(edge_c, 0x26344AFF, .45f);
            face(P(a + l, .04f, z), P(a + r, .04f, z), P(b + r, .04f, f), P(b + l, .04f, f), edge_c);
            for (int j = 0; j < 4; j++) {
                float edge = a + (b - a) * j * .25f;
                box(edge + (hw - 1.75f) * d, .05f, z + 2 * j, 3.5f, .03f, .12f,
                    willow ? 0x5B3D24FF : 0x7C6B5BFF);
            }
        }
        /* World's Fair plaza diamond accent tiles down the centerline */
        if (fair && i % 2 == 0) {
            float mx = (a + b) * .5f, mz = z + 4;
            face(P(mx, .03f, mz - 2.6f), P(mx + 2.6f, .03f, mz),
                 P(mx, .03f, mz + 2.6f), P(mx - 2.6f, .03f, mz), 0xB5AA96FF);
        }
        for (int j = -2; j <= 2; j++) {
            float x = j * 9;
            face(P(a + x, .01f, z), P(a + x + .14f, .01f, z),
                 P(b + x + .14f, .01f, f), P(b + x, .01f, f), 0xA69B8AFF);
        }
    }
    /* Northern horizon tree belt + distant Flushing / Manhattan skyline */
    for (int j = -10; j <= 10; j++) {
        float h = 11 + (j + 11) * 17 % 9;
        taper(j * 15, 0, 468, 14, 11, h, 0x377755FF);
        taper(j * 15, h, 468, 11, 0, 6, 0x65A147FF);
    }
    for (int j = -16; j <= 16; j++) {
        float h = 12 + (j + 17) * 37 % 34;
        box(j * 14, 0, 535, 14, h, 14, 0x5A7B9CFF);
    }
}

/* ------------------------------------------------------------- landmarks */

static void boathouse(float x, float z, float time) {
    shadow_box(x - 6, z, 24, 24);
    box(x + 12, .2f, z, 20, .8f, 16, 0x9C724AFF);
    for (int j = -1; j <= 1; j += 2)
        box(x + 4, 0, z + j * 7, 1.2f, 2.5f, 1.2f, 0x614228FF);
    box(x - 6, 0, z, 22, 7, 22, 0x9D4D3BFF);
    box(x - 6, 7, z, 21, 6, 21, 0xF3EDE0FF);
    box(x - 6, 13, z, 24, 2.2f, 24, 0x2F5950FF);
    box(x - 6, 15.2f, z, 15, 2.0f, 22, 0x3C6E63FF);
    for (int b = -1; b <= 1; b++)
        box(x + 5.1f, 0, z + b * 6.5f, .4f, 5.5f, 4.8f, 0x25333DFF);
    /* Bright dragon boat gliding on Meadow Lake with animated oars */
    float bx = x - 20, bz = z - 8 + sinf(time * .45f) * 14;
    box(bx, .2f, bz, 3.2f, 1.2f, 15, 0xE23B2BFF);
    box(bx, 1.2f, bz - 6.8f, 1.6f, 2.6f, 2.2f, 0xF8C832FF);
    float oar = sinf(time * 4.5f) * 1.4f;
    for (int k = -2; k <= 2; k++) {
        box(bx, 1.2f, bz + k * 2.2f, 2.4f, .6f, .7f, 0xFFD96BFF);
        for (int s = -1; s <= 1; s += 2)
            strut(P(bx + s * 1.4f, 1.5f, bz + k * 2.2f),
                  P(bx + s * 4.2f, .2f, bz + k * 2.2f + oar), .2f, 0xE8C078FF);
    }
}

static void lie_overpass(float z, float time) {
    float cx = path(z);
    for (int d = -1; d <= 1; d += 2) {
        shadow_box(cx + d * 28, z, 5, 14);
        box(cx + d * 28, 0, z, 4.2f, 25, 13, 0x9DA3A8FF);
        box(cx + d * 28, 22, z, 6.2f, 3.2f, 15, 0xB8BDC2FF);
        box(cx + d * 64, 0, z, 5.5f, 25, 13, 0x9DA3A8FF);
    }
    box(cx, 25, z, 210, 4.5f, 18, 0x8D949BFF);
    box(cx, 24.4f, z - 8.2f, 210, 1.0f, 1.2f, 0x56616EFF); /* steel underside I-beam */
    box(cx, 29.5f, z - 8.5f, 210, 2.4f, 1.2f, 0xCED3D8FF);
    box(cx, 29.5f, z + 8.5f, 210, 2.4f, 1.2f, 0xCED3D8FF);
    box(cx, 31.8f, z - 9.0f, 18, 5.2f, .8f, 0x166B3EFF);
    box(cx, 34.8f, z - 9.5f, 14, .8f, .2f, WHITE);
    box(cx, 33.2f, z - 9.5f, 10, .7f, .2f, 0xE8F6E8FF);
    box(cx - 5.5f, 34.4f, z - 9.5f, 2.4f, 2.0f, .2f, 0x2255B8FF);
    box(cx - 5.5f, 35.6f, z - 9.5f, 2.4f, .6f, .2f, 0xD8352AFF);
    static const u32 CAR_COL[4] = {0xF7C628FF, 0xD63E34FF, 0x326BC2FF, 0xE8ECEFFF};
    for (int i = 0; i < 4; i++) {
        int dir = (i % 2) ? 1 : -1;
        float span = 180.0f;
        float u = fmodf(time * (28.0f + i * 5.0f) + i * 47.0f, span);
        float carx = cx + dir * (u - span * 0.5f);
        float carz = z + (dir > 0 ? -4.0f : 4.0f);
        box(carx, 30.0f, carz, 8.5f, 2.2f, 3.6f, CAR_COL[i]);
        box(carx, 32.1f, carz, 4.6f, 1.6f, 3.1f, col_lerp(CAR_COL[i], 0x9AD2EEFF, .45f));
        box(carx + dir * 4.3f, 30.8f, carz, .3f, .7f, 2.6f, 0xFFF5B0FF); /* headlights */
        box(carx - dir * 4.3f, 30.8f, carz, .3f, .7f, 2.6f, 0xFF3830FF); /* taillights */
    }
}

static void maloof_skatepark(float x, float z) {
    disc3d(x, .08f, z, 25, 16, 0xC6C8CCFF);
    ring_wall(x, 0, z, 24.5f, 26.8f, 1.8f, 16, 0xE2DDD0FF);
    shadow_box(x + 12, z + 6, 13, 19);
    box(x + 12, 0, z + 6, 12, 6, 18, 0x99A0AAFF);
    face(P(x + 6, 6, z - 3), P(x + 6, 6, z + 15), P(x - 1, .1f, z + 15), P(x - 1, .1f, z - 3), 0xB4BAC4FF);
    box(x + 6, 6, z + 6, .9f, .9f, 18.2f, 0xE5EDF4FF);
    for (int s = 0; s < 4; s++)
        box(x - 8, s * 1.1f, z - 5 + s * 1.8f, 10, 1.1f, 2.0f, 0xB8BDC4FF);
    for (int d = -1; d <= 1; d += 2)
        strut(P(x - 8 + d * 4.6f, 1.6f, z - 6.5f), P(x - 8 + d * 4.6f, 6.2f, z + 2.0f), .32f, 0x202630FF);
    box(x - 10, 0, z + 10, 9, 2.4f, 5, 0x90969EFF);
    box(x - 10, 2.4f, z + 10, 9.2f, .35f, 5.2f, 0xE2EAF2FF);
}

/* Queens Theatre + NY State Pavilion (Tent of Tomorrow + colorful canopy + 3 Astro-View Towers) */
static void ny_state_pavilion(float x, float z) {
    float qx = x + 3, qz = z - 16;
    taper(qx, 0, qz, 16, 16, 20, 0x4E94B8FF);
    for (int i = 0; i < 12; i++) {
        V a = radial(qx, 0, qz, 16.1f, i);
        box(a.x, 0, a.z, .85f, 21, .85f, WHITE);
    }
    for (int j = 1; j <= 3; j++) taper(qx, j * 5.2f, qz, 16.3f, 16.3f, .45f, 0xD2E6E0FF);
    taper(qx, 20, qz, 18, 18, 2.4f, 0xF5EFE0FF);
    taper(qx, 22.4f, qz, 18, 0, .8f, WHITE);
    taper(qx - 17, 0, qz + 4, 5.5f, 5.5f, 23, 0xE0DDD4FF);

    float tx = x - 8, tz = z + 8;
    const float rx = 20.0f, rz = 14.5f, col_h = 27.0f;
    const u32 cheese_yellow = 0xF5C228FF;
    static const u32 MOSAIC[4] = {0xF25444BB, 0xF8D038BB, 0x3894E8BB, 0x52C868BB};
    disc3d(tx, .06f, tz, 16, 12, 0xDDD4C4FF);
    for (int i = 0; i < 12; i++) {
        float a0 = i * 6.283185f / 12.0f, a1 = (i + 1) * 6.283185f / 12.0f;
        float cx0 = tx + rx * cosf(a0), cz0 = tz + rz * sinf(a0);
        float cx1 = tx + rx * cosf(a1), cz1 = tz + rz * sinf(a1);
        box(cx0, 0, cz0, 2.1f, col_h, 2.1f, 0xD6D2C7FF);
        face(P(cx0, col_h - 1.0f, cz0), P(cx1, col_h - 1.0f, cz1),
             P(cx1, col_h + 3.2f, cz1), P(cx0, col_h + 3.2f, cz0),
             col_lerp(cheese_yellow, 0xB87E14FF, .15f + .15f * cosf(a0)));
        float ix0 = tx + rx * .36f * cosf(a0), iz0 = tz + rz * .36f * sinf(a0);
        float ix1 = tx + rx * .36f * cosf(a1), iz1 = tz + rz * .36f * sinf(a1);
        /* Historic 1964 stained-glass canopy panel wedge accents */
        if (i % 2 == 0)
            face(P(cx0, col_h + 1.4f, cz0), P(cx1, col_h + 1.4f, cz1),
                 P(ix1, col_h + 1.1f, iz1), P(ix0, col_h + 1.1f, iz0), MOSAIC[(i / 2) % 4]);
        face(P(ix0, col_h + .4f, iz0), P(ix1, col_h + .4f, iz1),
             P(ix1, col_h + 2.0f, iz1), P(ix0, col_h + 2.0f, iz0), 0xE0E5ECFF);
        if (i % 2 == 0)
            strut(P(cx0, col_h + 1.2f, cz0), P(ix0, col_h + 1.2f, iz0), .22f, 0x354252FF);
    }

    static const float tower_h[3] = {36.0f, 50.0f, 64.0f};
    static const float tower_ox[3] = {-18.0f, -6.0f, 7.0f};
    static const float tower_oz[3] = {15.0f, 22.0f, 18.0f};
    for (int j = 0; j < 3; j++) {
        float ax = tx + tower_ox[j], az = tz + tower_oz[j], h = tower_h[j];
        taper(ax, 0, az, 2.3f, 2.1f, h, 0xCFCBC0FF);
        box(ax + 2.3f, 0, az, .65f, h, .65f, 0x7A848EFF);
        taper(ax, h - 1.5f, az, 7.2f, 8.6f, 2.2f, 0xD8D4C8FF);
        taper(ax, h + 0.7f, az, 8.8f, 8.8f, 1.8f, 0xF5C228FF);
        taper(ax, h + 2.5f, az, 8.8f, 0.0f, 1.2f, WHITE);
        ring_wall(ax, h + 2.4f, az, 7.6f, 8.4f, 1.4f, 12, 0x84DCFFFF); /* blue saucer rim lights */
    }
}

/* Buckminster Fuller Geodesic Aviary Dome + Animated Flushing Meadows Carousel (WEST side) */
static void aviary_and_carousel(float x, float z, float time) {
    taper(x, 0, z, 21, 21, 9.5f, 0x225E50FF);
    for (int j = 0; j < 4; j++) {
        float a = j * .392699f, b = a + .392699f;
        for (int i = 0; i < 12; i++) {
            V p = radial(x, 9.5f + 21 * sinf(a), z, 21 * cosf(a), i);
            V q = radial(x, p.y, z, 21 * cosf(a), i + 1);
            V r = radial(x, 9.5f + 21 * sinf(b), z, 21 * cosf(b), i + 1);
            V s = radial(x, r.y, z, 21 * cosf(b), i);
            face(p, q, r, s, (i + j) % 2 ? 0x4E9589FF : 0x387B7CFF);
            V u = P(p.x + .48f * (q.x - p.x), p.y, p.z + .48f * (q.z - p.z));
            V v = P(p.x + .54f * (q.x - p.x), p.y, p.z + .54f * (q.z - p.z));
            face(p, q, P(q.x, q.y + .35f, q.z), P(p.x, p.y + .35f, p.z), 0xE8EFE0FF);
            face(u, v, r, r, 0xEFF3DDFF);
            face(u, v, s, s, 0xEFF3DDFF);
        }
    }
    box(x + 19, 0, z - 8, 3, 11, 15, 0xB8854BFF);
    box(x + 20.5f, 0, z - 8, 1, 9, 10, 0x173E3AFF);
    box(x + 20.5f, 10, z - 8, 4, 1.6f, 18, 0xF5C34FFF);

    /* Flushing Meadows Carousel with spinning golden poles & bobbing painted horses */
    float cx = x + 6, cz = z + 21;
    taper(cx, 0, cz, 12.2f, 12.2f, 1.2f, 0xD8C8B0FF);
    taper(cx, 1.2f, cz, 5.2f, 5.2f, 8.5f, 0xFFE6A8FF); /* warm glowing center core */
    static const u32 HORSE[4] = {0xFFF6E8FF, 0xD47A42FF, 0x62A8E8FF, 0xF5C84CFF};
    for (int i = 0; i < 6; i++) {
        float ang = time * 1.1f + i * 1.0472f;
        float hx = cx + 8.6f * cosf(ang), hz = cz + 8.6f * sinf(ang);
        float bob = 2.8f + 1.1f * sinf(time * 3.0f + i * 1.3f);
        box(hx, 1.2f, hz, .35f, 8.3f, .35f, 0xF6D155FF);
        box(hx, bob, hz, 1.4f, 1.5f, 2.8f, HORSE[i % 4]);
    }
    for (int i = 0; i < 12; i++) {
        V p = radial(cx, 9.5f, cz, 12.8f, i);
        V q = radial(cx, 9.5f, cz, 12.8f, i + 1);
        face(p, q, P(cx, 17.5f, cz), P(cx, 17.5f, cz), i % 2 ? 0xDC382CFF : 0xFFF5E0FF);
    }
    taper(cx, 17.5f, cz, 1.2f, 0, 3.2f, 0xFFD43BFF);
}

static void rocket_park_and_nysci(float x, float z, float time) {
    float pulse = 0.5f + 0.5f * sinf(time * 2.2f);
    for (int seg = 0; seg < 6; seg++) {
        float z0 = z - 8 + seg * 5.2f, z1 = z0 + 5.2f;
        float x0 = x + 13 + sinf(seg * 1.15f) * 6.5f;
        float x1 = x + 13 + sinf((seg + 1) * 1.15f) * 6.5f;
        u32 conc = seg % 2 ? 0xABA79EFF : 0x99958DFF;
        face_vgrad(P(x0, 0, z0), P(x1, 0, z1), P(x1, 26, z1), P(x0, 26, z0),
                   col_lerp(conc, 0x354055FF, .22f), conc);
        for (int row = 0; row < 4; row++) {
            float y0 = 3.2f + row * 5.4f, y1 = y0 + 3.4f;
            float mx0 = x0 + (x1 - x0) * .16f, mz0 = z0 + (z1 - z0) * .16f;
            float mx1 = x0 + (x1 - x0) * .84f, mz1 = z0 + (z1 - z0) * .84f;
            u32 base_g = (row + seg) % 2 ? 0x1E5FDFFF : 0x4594FFFF;
            u32 glass = col_lerp(base_g, 0x80D8FFFF, pulse * .22f);
            face(P(mx0 + .25f, y0, mz0), P(mx1 + .25f, y0, mz1),
                 P(mx1 + .25f, y1, mz1), P(mx0 + .25f, y1, mz0), glass);
        }
    }
    box(x - 6, 0, z + 6, 26, 25, 32, 0x8F8C85FF);
    box(x + 12, 0, z - 12, 14, 11, 8, 0x4EAEE4FF);
    box(x + 12, 11, z - 12, 16, 1.5f, 10, WHITE);

    /* Mercury-Atlas D */
    float ax = x + 22, az = z - 8;
    shadow_box(ax, az, 12, 10);
    taper(ax, 0, az, 5.2f, 4.0f, 6.0f, 0xC6CFD8FF);
    taper(ax, 6.0f, az, 3.8f, 3.4f, 22.0f, 0xE2E9F0FF);
    taper(ax, 28.0f, az, 3.4f, 2.4f, 3.5f, 0x222630FF);
    taper(ax, 31.5f, az, 2.4f, 1.2f, 4.5f, 0x1C1E26FF);
    taper(ax, 36.0f, az, .55f, .15f, 7.5f, 0xD83526FF);
    box(ax, 1.5f, az, 12, 2.2f, 2.0f, 0x98A2ACFF);

    /* Gemini-Titan II */
    float gx = x + 13, gz = z - 15;
    shadow_box(gx, gz, 8, 8);
    taper(gx, 0, gz, 3.6f, 3.5f, 14.0f, 0xCFD8E0FF);
    taper(gx, 14.0f, gz, 3.5f, 3.5f, 2.4f, 0x20242CFF);
    taper(gx, 16.4f, gz, 3.5f, 3.3f, 8.0f, 0xF4F7FAFF);
    taper(gx, 24.4f, gz, 3.3f, 2.6f, 2.5f, 0x20242CFF);
    taper(gx, 26.9f, gz, 2.6f, 0.4f, 6.0f, 0xF0F4F8FF);
    taper(gx, 26.9f, gz, 2.65f, 1.7f, 2.6f, 0x262C38FF);

    /* Saturn V F-1 Engine Bell */
    float fx = x + 23, fz = z + 2;
    shadow_box(fx, fz, 8, 8);
    box(fx, 0, fz, 7.5f, 1.8f, 7.5f, 0xD8D4CAFF);
    taper(fx, 1.8f, fz, 3.2f, 1.4f, 5.2f, 0x3C444EFF);
    taper(fx, 7.0f, fz, 1.7f, 1.7f, 1.8f, 0x7A848EFF);
}

static void unisphere_plaza(float x, float z, float time) {
    /* True Circular 310-ft Reflecting Pool with bright inner depth ring & stepped coping */
    disc3d(x, .05f, z, 60.0f, 16, 0x2282BCFF);
    disc3d(x, .09f, z, 46.0f, 16, 0x319BD4FF);
    disc3d(x, .12f, z, 28.0f, 16, 0x48B6E4FF);
    ring_wall(x, 0, z, 59.5f, 63.0f, 1.5f, 16, 0xEAE3D0FF);
    ring_wall(x, 0, z, 63.0f, 66.5f, 0.7f, 16, 0xC8C2B2FF);

    for (int i = 0; i < 16; i++) {
        float ang = i * 6.283185f / 16.0f;
        float jr = 26.0f;
        float jx = x + jr * cosf(ang), jz = z + jr * sinf(ang);
        float h = 6.8f + 3.0f * sinf(time * 3.2f + i * 0.9f);
        taper(jx, 0.1f, jz, 1.2f, 0.25f, h, 0xC4F8FFFF);
        for (int j = 0; j < 3; j++) {
            float t = fmodf(time * 1.4f + j * .33f + i * .07f, 1.0f);
            float ox = -cosf(ang) * 3.2f * t, oz = -sinf(ang) * 3.2f * t;
            box(jx + ox, h * (1 - t * t), jz + oz, .5f, .7f, .5f, 0xF0FEFFFF);
        }
        float rr = 36.0f + 16.0f * fmodf(time * 0.28f + i * 0.13f, 1.0f);
        box(x + rr * cosf(ang), .14f, z + rr * sinf(ang), 3.8f, .08f, .5f, 0x9AE8FAFF);
    }

    taper(x, 0, z, 13.5f, 12.0f, 2.2f, 0x9AAAB5FF);
    for (int leg = 0; leg < 3; leg++) {
        float a = leg * 2.094395f + 0.52f;
        V foot = P(x + 9.5f * cosf(a), 2.0f, z + 9.5f * sinf(a));
        V top = P(x + 1.8f * cosf(a), 14.5f, z + 1.8f * sinf(a));
        strut(foot, top, 1.55f, 0xC4D3DEFF);
    }
    taper(x, 12.0f, z, 3.8f, 2.6f, 3.2f, 0xD8E5EEFF);

    /* Queens Museum (west) */
    float mx = x - 86, mz = z - 4;
    shadow_box(mx, mz, 24, 58);
    box(mx, 0, mz, 22, 18, 56, 0xEAE6DCFF);
    box(mx, 18, mz, 24, 2.2f, 58, 0xD4CEC0FF);
    box(mx + 11.2f, 0, mz, 1.0f, 13, 24, 0x62B8DCFF);
    for (int p = -4; p <= 4; p++)
        box(mx + 11.3f, 0, mz + p * 6.0f, 1.3f, 18, 1.3f, WHITE);

    /* USTA / Arthur Ashe Stadium (east) */
    float sx = x + 98, sz = z + 22;
    taper(sx, 0, sz, 27, 33, 18, 0xC8A58EFF);
    taper(sx, 18, sz, 34, 36, 5.5f, 0xEDF2F6FF);
    ring_wall(sx, 23.0f, sz, 24, 36, 1.8f, 12, WHITE);
}

static int in_landmark_range(float lz) {
    return fabsf(lz - eye.z) <= 340 && view_depth(path(lz), lz) > -65 - 120 * fabsf(eye.sn);
}

static void landmarks(float time) {
    /* Z-culled landmarks cut per-frame Wii GX immediate-mode draw calls ~65%. */
    /* Stop 0 (WILLOW): trailhead shed & NYC Parks sign */
    if (in_landmark_range(22)) {
        shadow_box(path(22) - 34, 22, 18, 14);
        box(path(22) - 34, 0, 22, 16, 9, 12, 0x8F5638FF);
        box(path(22) - 34, 9, 22, 18, 1.8f, 14, 0x2B5749FF);
        box(path(22) - 25.8f, 0, 22, .6f, 7, 5, 0x35393FFF);
        parks_sign(path(14) + 25.5f, 14);
    }

    /* Stop 1 (MEADOW): Boathouse (west) + Lakeside Food Kiosks (east) */
    if (in_landmark_range(68)) {
        boathouse(path(68) - 42, 68, time);
        for (int k = 0; k < 2; k++) {
            float kz = 62 + k * 14, kx = path(kz) + 33;
            shadow_box(kx, kz, 13, 10);
            box(kx, 0, kz, 12, 7, 9, 0xD8422DFF);
            box(kx, 6.6f, kz, 13, .65f, 10, 0xFFF0BDFF);
            box(kx, 2, kz - 4.6f, 9, 3.2f, .4f, 0xFFC535FF);
            for (int i = -2; i <= 2; i++) box(kx + i * 2.6f, 12.8f, kz, 2.6f, 2, 10.5f, i % 2 ? WHITE : 0xF83B2AFF);
            for (int j = -1; j <= 1; j += 2) box(kx + j * 5.4f, 7, kz, .6f, 6, .6f, 0x383948FF);
        }
    }

    /* Stop 2 (FIELDS): Soccer Fields (east) + Long Island Expressway Overpass */
    if (in_landmark_range(120)) {
        float gx = path(112) + 46;
        box(gx, .08f, 108, 36, .06f, .5f, WHITE);
        box(gx - 18, .08f, 108, .5f, .06f, 28, WHITE);
        box(gx, 11, 114, 22, .7f, .7f, WHITE);
        for (int k = -1; k <= 1; k += 2) box(gx + k * 11, 0, 114, .7f, 11, .7f, WHITE);
        for (int k = 1; k < 5; k++) box(gx, k * 2.2f, 115, 22, .14f, .14f, 0xEBF4F8FF);
        for (int k = -5; k <= 5; k++) box(gx + 2 * k, 0, 115, .14f, 11, .14f, 0xEBF4F8FF);
        lie_overpass(128, time);
    }

    /* Stop 3 (SKATE): Maloof Skatepark inside Astral Fountain (east) */
    if (in_landmark_range(170)) {
        maloof_skatepark(path(170) + 46, 170);
        parks_sign(path(156) - 26, 156);
    }

    /* Stop 4 (THEATRE): Queens Theatre & New York State Pavilion (west) */
    if (in_landmark_range(228)) {
        ny_state_pavilion(path(228) - 44, 228);
    }

    /* Stop 5 (ZOO): Queens Zoo Geodesic Aviary & Carousel (west) */
    if (in_landmark_range(272)) {
        aviary_and_carousel(path(272) - 46, 272, time);
        parks_sign(path(258) + 26, 258);
    }

    /* Stop 6 (SCIENCE): NY Hall of Science Great Hall & NASA Rocket Park (west) */
    if (in_landmark_range(322)) {
        rocket_park_and_nysci(path(322) - 48, 322, time);
    }

    /* Stop 7 (FOUNTAIN): Always visible from mid-park northward as the North beacon */
    if (eye.z > 90.0f) {
        unisphere_plaza(path(364), 396, time);
    }
}

static void draw_single_cover(int area, float x, float z, float hfrac, float flash) {
    static const u32 paint[] = {
        0x8A5F3BFF, 0xE0452CFF, 0x2F783EFF, 0x7A8494FF,
        0x7E2844FF, 0x9C6B3CFF, 0x224B84FF, 0xD8D4C8FF
    };
    int a = area < 0 ? 0 : area >= SEC_COUNT ? FOUNTAIN : area;
    float w = 6.5f, h = 5.0f * fmaxf(0.35f, hfrac);
    u32 base = flash > 0 ? WHITE : paint[a];
    u32 accent = flash > 0 ? WHITE : (a == WILLOW ? 0xD4B26AFF
               : a == MEADOW ? 0xFFF3C4FF
               : a == FIELDS ? WHITE
               : a == SKATE ? 0xE0E8F2FF
               : a == THEATRE ? 0xF5C84CFF
               : a == ZOO ? 0x52B45EFF : 0x5CE6FFFF);
    shadow_box(x, z - 1, w + 1.2f, 3.6f);
    box(x, 0, z - 1, w, h, 2, base);
    box(x, h, z - 1, w + .4f, .55f, 2.4f, accent);
    for (int j = -1; j <= 1; j += 2) box(x + j * 2.65f, 0, z - 2.1f, .38f, h, .3f, accent);
    if (a == MEADOW && hfrac > 0.6f) {
        for (int j = -1; j <= 1; j++) box(x + 1.6f * j, 1, z - 2.1f, .7f, h * 0.6f, .3f, WHITE);
        box(x - 1.5f, h + .55f, z - 1, .55f, 1.1f, .55f, 0xF5C830FF);
        box(x + 1.5f, h + .55f, z - 1, .55f, 1.1f, .55f, 0xE23428FF);
    } else if (a == SCIENCE && hfrac > 0.5f) {
        box(x, 1.2f, z - 2.12f, 4.4f, h * 0.45f, .24f, 0x162C4AFF);
        box(x, 1.4f, z - 2.26f, 3.8f, h * 0.32f, .1f, 0x4CE8FFFF);
    }
}

static void draw_world_props(const WorldProp *props, int nprops, float time) {
    for (int i = 0; i < nprops; i++) {
        const WorldProp *p = &props[i];
        if (!p->active) continue;
        float dz = view_depth(p->wx, p->wz);
        if (dz < -25.0f || dz > 260.0f) continue;
        float flash = p->hit_t > 0 ? 1.0f : 0.0f;
        switch (p->kind) {
        case PROP_COVER:
            if (p->hp > 0 || p->hp_max < 0) {
                float hf = p->hp_max > 0 ? (float)p->hp / (float)p->hp_max : 1.0f;
                draw_single_cover(p->area, p->wx, p->wz - 1.8f, hf, flash);
            }
            break;
        case PROP_CART:
            if (!p->triggered) {
                draw_single_cover(MEADOW, p->wx, p->wz - 1.8f, 1.0f, flash);
                /* Glowing red propane tank bolted to side! */
                taper(p->wx + 3.7f, 0.5f, p->wz - 2.2f, 1.1f, 1.1f, 3.2f, flash > 0 ? WHITE : 0xFF2E24FF);
                taper(p->wx + 3.7f, 3.7f, p->wz - 2.2f, 1.1f, 0.4f, 0.7f, 0xFFE848FF);
            } else if (p->fx_t > 0) {
                float r = 4.0f + (1.0f - p->fx_t) * 14.0f;
                taper(p->wx, 0.5f, p->wz - 1.5f, r, r * 0.3f, r * 1.3f, 0xFF7828C0);
            }
            break;
        case PROP_HYDRANT:
            taper(p->wx, 0, p->wz, 1.3f, 1.1f, 3.6f, flash > 0 ? WHITE : 0xE22C24FF);
            taper(p->wx, 3.6f, p->wz, 1.4f, 0.3f, 0.9f, 0xF8D448FF);
            if (p->triggered && p->fx_t > 0) {
                float h = 24.0f * clampf(p->fx_t * 1.4f, 0, 1);
                taper(p->wx, 4.0f, p->wz, 1.4f, 3.2f, h, 0x90ECFFFF);
            }
            break;
        case PROP_COIL:
            box(p->wx, 0, p->wz, 3.8f, 4.6f, 2.2f, flash > 0 ? WHITE : 0x1E3E72FF);
            taper(p->wx, 4.6f, p->wz, 1.1f, 0.8f, 3.6f, 0x4CE8FFFF);
            taper(p->wx, 8.2f, p->wz, 1.8f, 1.8f, 1.2f, p->triggered ? 0x405060FF : 0xD4FFFFCC);
            if (p->triggered && p->fx_t > 0)
                taper(p->wx, 2.0f, p->wz, 12.0f * p->fx_t, 2.0f, 7.0f, 0x68F0FFAA);
            break;
        case PROP_SIGN_DROP:
            if (!p->triggered) {
                box(p->wx, p->wy, p->wz, 11.0f, 4.4f, 0.8f, flash > 0 ? WHITE : 0x187842FF);
                box(p->wx, p->wy + 4.4f, p->wz, 1.2f, 2.2f, 0.8f, 0xFFE848FF);
            } else if (p->fx_t > 0) {
                float fy = p->wy * clampf(p->fx_t * 2.5f, 0, 1);
                box(p->wx, fy, p->wz, 11.0f, 4.4f, 0.8f, 0x187842FF);
            }
            break;
        case PROP_CHANDELIER:
            if (!p->triggered) {
                box(p->wx, p->wy + 4.0f, p->wz, 0.5f, 8.0f, 0.5f, 0xFFE848FF);
                taper(p->wx, p->wy, p->wz, 4.5f, 2.0f, 3.8f, flash > 0 ? WHITE : 0xF8D458FF);
            } else if (p->fx_t > 0) {
                float fy = p->wy * clampf(p->fx_t * 2.5f, 0, 1);
                taper(p->wx, fy, p->wz, 4.8f, 2.0f, 3.8f, 0xFFE868FF);
            }
            break;
        case PROP_F1_VALVE:
            taper(p->wx, 1.2f, p->wz, 1.8f, 1.8f, 2.4f, flash > 0 ? WHITE : (p->triggered ? 0x404850FF : 0xFF4230FF));
            if (p->triggered && p->fx_t > 0) {
                taper(p->wx + 6.0f, 2.0f, p->wz, 6.0f, 14.0f, 14.0f, 0xFF8828CC);
            }
            break;
        case PROP_POOL_VALVE:
            taper(p->wx, 1.5f, p->wz, 1.9f, 1.9f, 2.6f, flash > 0 ? WHITE : 0xFF3830FF);
            box(p->wx, 4.2f, p->wz, 3.6f, 0.6f, 0.6f, 0xFFE848FF);
            break;
        case PROP_EMBLEM:
            if (!p->triggered) {
                float bob = sinf(time * 4.0f + p->tag) * 1.1f;
                taper(p->wx, p->wy + bob, p->wz, 2.2f, 0.0f, 2.2f, 0xFFE048FF);
                taper(p->wx, p->wy + bob - 2.2f, p->wz, 0.0f, 2.2f, 2.2f, 0xF4B428FF);
            }
            break;
        case PROP_FORK_SIGN:
            box(p->wx, 0, p->wz, 0.8f, 11.5f, 0.8f, 0x1D5C32FF);
            box(p->wx, 6.2f, p->wz, 9.5f, 5.2f, 0.7f, flash > 0 ? WHITE : 0x186A36FF);
            box(p->wx, 11.4f, p->wz, 9.8f, 0.6f, 0.9f, 0xFFE848FF);
            break;
        case PROP_SECRET_LOCK:
            if (!p->triggered) {
                box(p->wx, p->wy, p->wz, 2.8f, 3.2f, 1.2f, flash > 0 ? WHITE : 0xFFD838FF);
                box(p->wx, p->wy + 3.2f, p->wz, 1.8f, 1.4f, 0.8f, 0xE8F0F8FF);
            }
            break;
        case PROP_DRAGON_BOAT:
            if (!p->triggered) {
                box(p->wx, 0.2f, p->wz, 4.2f, 1.8f, 18.0f, 0xE23B2BFF);
                box(p->wx, 2.0f, p->wz - 7.5f, 2.8f, 3.8f, 3.2f, flash > 0 ? WHITE : 0xFFD838FF);
            }
            break;
        }
    }
}

/* Section-tailored cover barriers (fallback for title screen preview). */
static void cover_row(int area) {
    if (!in_landmark_range(SECTOR_Z[area] + 14.0f)) return;
    for (int i = 0; i < 4; i++) {
        float z = SECTOR_Z[area] + SLOT_D[i], x = path(z) + SLOT_WX[i];
        if (view_depth(x, z) < 0) continue;
        draw_single_cover(area, x, z - 1.8f, 1.0f, 0);
    }
}

/* Draw the Unisphere's three iconic tilted stainless-steel satellite orbit rings
 * (pass 0 = back halves behind the globe; pass 1 = front halves in front). */
static void draw_orbit_rings(float cx, float cy, float R, float rot, int pass) {
    static const float tilt_x[3] = {0.42f, -0.46f, 0.14f};
    static const float tilt_z[3] = {-0.52f, 0.48f, 0.08f};
    static const float r_mult[3] = {1.22f, 1.27f, 1.32f};
    const int SEGS = 28;
    float w = fmaxf(1.2f, fminf(3.2f, R * 0.045f));
    u32 col = pass ? 0xE6F1F8FF : 0x7E93A6CC;
    for (int o = 0; o < 3; o++) {
        float rr = R * r_mult[o];
        float cx0 = cosf(tilt_x[o]), sx0 = sinf(tilt_x[o]);
        float cz0 = cosf(tilt_z[o]), sz0 = sinf(tilt_z[o]);
        float spin = rot * (0.4f + o * 0.15f);
        for (int i = 0; i < SEGS; i++) {
            float a0 = i * 6.283185f / SEGS + spin;
            float a1 = (i + 1) * 6.283185f / SEGS + spin;
            float px[2], py[2], pz[2];
            for (int e = 0; e < 2; e++) {
                float a = e ? a1 : a0;
                float x0 = rr * cosf(a), z0 = rr * sinf(a);
                float y1 = -z0 * sx0, z1 = z0 * cx0;
                px[e] = x0 * cz0 - y1 * sz0;
                py[e] = x0 * sz0 + y1 * cz0;
                pz[e] = z1;
            }
            float mz = (pz[0] + pz[1]) * 0.5f;
            if ((mz >= 0) != (pass == 1)) continue;
            thick_line(cx + px[0], cy - py[0], cx + px[1], cy - py[1], w, col);
        }
    }
}

void park_draw_ex(ParkCamera c, float time, const WorldProp *props, int nprops) {
    float m = view_margin;
    float mood = clampf(c.sky_mood, 0.0f, 1.0f);
    u32 sky_top = col_lerp(0x2682E2FF, 0x201C48FF, mood);
    u32 sky_mid = col_lerp(0x82CEFAFF, 0xC85838FF, mood);
    u32 sky_bot = col_lerp(0xFFF7E2FF, 0xFFD078FF, mood);
    float hy = clampf(c.sky_y > 10.f ? c.sky_y - 34.f : 185.0f, 90.0f, 320.0f);
    /* Seed the full depth buffer at the far plane with a rich 2-band sky. */
    GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GX_Begin(GX_QUADS, GX_VTXFMT0, 8);
    vertex(P(-m - 24, -24, -900), sky_top);
    vertex(P(664 + m, -24, -900), sky_top);
    vertex(P(664 + m, hy, -900), sky_mid);
    vertex(P(-m - 24, hy, -900), sky_mid);
    vertex(P(-m - 24, hy, -900), sky_mid);
    vertex(P(664 + m, hy, -900), sky_mid);
    vertex(P(664 + m, 504, -900), sky_bot);
    vertex(P(-m - 24, 504, -900), sky_bot);
    GX_End();
    GX_SetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);

    /* Warm afternoon / sunset sun in upper-left sky */
    float sun_x = 128 - 210 * c.sn, sun_y = hy - 119.0f;
    glow(sun_x, sun_y, 76, col_lerp(0xFFF2B866, 0xFF783888, mood));
    disc(sun_x, sun_y, 20, col_lerp(0xFFFBE0EE, 0xFFE078FF, mood));

    /* Layered clouds with warm sunlit crowns and cool undersides */
    for (int i = -2; i <= 2; i++) {
        float x = 320 + 228 * i - 480 * c.sn + sinf(time * .12f + i) * 17;
        float y = hy - 57 + 31 * sinf(i * 2);
        ellipse(x, y + 4, 68, 11, col_lerp(0x9ACAE8CC, 0x583848CC, mood));
        ellipse(x + 17, y - 6, 38, 13, col_lerp(0xFFFDF6FF, 0xFFB878FF, mood));
        ellipse(x, y, 66, 9, col_lerp(0xF5FBFFFF, 0xE89060FF, mood));
        ellipse(x - 16, y - 9, 30, 14, col_lerp(0xFFFDF6FF, 0xFFC880FF, mood));
    }

    /* Soaring park birds / gulls wheeling over the lakes & Unisphere */
    for (int b = 0; b < 5; b++) {
        float bx = fmodf(time * (22 + b * 4) + b * 145, 760) - 60 - 180 * c.sn;
        float by = hy - 107 + 26 * sinf(b * 1.7f + time * 0.7f);
        float flap = sinf(time * 8.5f + b * 2.1f) * 4.0f;
        thick_line(bx - 7, by - flap, bx, by, 1.8f, 0x2B4460CC);
        thick_line(bx, by, bx + 7, by - flap, 1.8f, 0x2B4460CC);
    }

    float ux, uy;
    float uk = park_project3d(c, path(364), 28.0f, 396.0f, &ux, &uy);

    begin_world(c);
    landscape(time);
    landmarks(time);
    if (props && nprops > 0) draw_world_props(props, nprops, time);
    else for (int i = 0; i < FOUNTAIN; i++) cover_row(i);
    end_world();

    /* Textured Unisphere globe + 3 tilted stainless-steel orbit rings */
    if (uk > 0.0f) {
        float f = c.focal > 100.f ? c.focal : FOCAL;
        Mtx globe;
        guMtxCopy(GXmodelView2D, globe);
        globe[2][3] = -1000 * (1 - 2 * uk / f) / (1 - 2 / 600.f);
        GX_LoadPosMtxImm(globe, GX_PNMTX0);
        GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
        float gr = 15.5f * uk;
        draw_orbit_rings(ux, uy, gr, time * .12f, 0);
        art_globe(ux, uy, gr, time * .12f, .35f, 0);
        art_globe(ux, uy, gr, time * .12f, .35f, 1);
        draw_orbit_rings(ux, uy, gr, time * .12f, 1);
        GX_SetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
        GX_LoadPosMtxImm(GXmodelView2D, GX_PNMTX0);
    }
}

void park_draw(ParkCamera c, float time) {
    park_draw_ex(c, time, NULL, 0);
}
#else
void park_draw_ex(ParkCamera c, float time, const WorldProp *props, int nprops) {
    (void)c; (void)time; (void)props; (void)nprops;
}
void park_draw(ParkCamera c, float time) { (void)c; (void)time; }
#endif
