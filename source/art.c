/* GX sprite renderer for the generated atlases (see art.h). */
#include <grrlib.h>
#include <math.h>
#include <malloc.h>
#include "art.h"
#include "gfx.h"
#include "cycles_cmpr.h"
#include "atlas_common_png.h"
#include "atlas_kraken_png.h"
#include "atlas_megajaw_png.h"
#include "atlas_grindz_png.h"
#include "bg_kraken_jpg.h"
#include "bg_megajaw_jpg.h"
#include "bg_grindz_jpg.h"
#include "bg_park_meadow_jpg.h"
#include "bg_park_theatre_jpg.h"
#include "bg_park_soccer_jpg.h"
#include "bg_park_willow_jpg.h"
#include "globe_map_png.h"
#include <string.h>

static GRRLIB_texImg *atlas[ATLAS_COUNT];
static GRRLIB_texImg *bg[ART_BG_COUNT];
static GRRLIB_texImg *globe;     /* Megajaw only: wraps horizontally */
static int boss_loaded = -1;

static const u8 *const ATLAS_DATA[ATLAS_COUNT] = {
    [ATLAS_COMMON] = atlas_common_png, [ATLAS_KRAKEN] = atlas_kraken_png,
    [ATLAS_MEGAJAW] = atlas_megajaw_png, [ATLAS_GRINDZ] = atlas_grindz_png,
};
static const u8 *const BG_DATA[ART_BG_COUNT] = {bg_kraken_jpg, bg_megajaw_jpg, bg_grindz_jpg,
    bg_park_meadow_jpg, bg_park_theatre_jpg, bg_park_soccer_jpg, bg_park_willow_jpg};

static float clampf01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

static unsigned tex_size(const GRRLIB_texImg *t) {
    if (!t) return 0;
    return t->w * t->h * (t->format == GX_TF_RGBA8 ? 4 : 2);
}

/* GRRLIB decodes PNG/JPEG to RGBA8 (4 bytes/px). Repack to 16 bits/px:
 * RGB5A3 for sprites (5-bit color when opaque, 3-bit alpha edges) or RGB565
 * for opaque backgrounds. Halves texture memory; cartoon art survives fine. */
static GRRLIB_texImg *to16(GRRLIB_texImg *t, int opaque) {
    if (!t || !t->data || (t->w & 3) || (t->h & 3)) return t;
    u16 *out = memalign(32, t->w * t->h * 2);
    if (!out) return t;
    const u8 *in = t->data;
    for (unsigned y = 0; y < t->h; y++)
        for (unsigned x = 0; x < t->w; x++) {
            u32 o = (((y >> 2) << 4) * t->w) + ((x >> 2) << 6) + ((((y & 3) << 2) + (x & 3)) << 1);
            u8 a = in[o], r = in[o + 1], g = in[o + 32], b = in[o + 33];
            u16 v;
            if (opaque) v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
            else if (a >= 0xE0) v = 0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
            else v = ((a >> 5) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
            out[((y >> 2) * (t->w >> 2) + (x >> 2)) * 16 + (y & 3) * 4 + (x & 3)] = v;
        }
    DCFlushRange(out, t->w * t->h * 2);
    free(t->data);
    t->data = out;
    t->format = opaque ? GX_TF_RGB565 : GX_TF_RGB5A3;
    return t;
}
static GRRLIB_texImg *load_spr(const u8 *d) { return to16(GRRLIB_LoadTexture(d), 0); }
static GRRLIB_texImg *load_bg(const u8 *d) { return to16(GRRLIB_LoadTexture(d), 1); }

unsigned art_tex_bytes(void) {
    unsigned n = 0;
    for (int i = 0; i < ATLAS_COUNT; i++) n += tex_size(atlas[i]);
    for (int i = 0; i < ART_BG_COUNT; i++) n += tex_size(bg[i]);
    return n + tex_size(globe) + cycles_cmpr_size;
}

void art_init(void) {
    atlas[ATLAS_COMMON] = load_spr(ATLAS_DATA[ATLAS_COMMON]);
    bg[ART_BG_KRAKEN] = load_bg(BG_DATA[ART_BG_KRAKEN]);
}

void art_load_bg(int which) {
    if (!bg[which]) bg[which] = load_bg(BG_DATA[which]);
}

void art_load_boss(int which) {
    if (which == boss_loaded) return;
    static const int A[3] = {ATLAS_KRAKEN, ATLAS_MEGAJAW, ATLAS_GRINDZ};
    static const int BG[3] = {ART_BG_KRAKEN, ART_BG_MEGAJAW, ART_BG_GRINDZ};
    GX_DrawDone(); /* nothing in flight may still reference a texture we free */
    for (int i = 0; i < 3; i++) {
        if (i == which) continue;
        if (atlas[A[i]]) { GRRLIB_FreeTexture(atlas[A[i]]); atlas[A[i]] = NULL; }
        if (BG[i] != ART_BG_KRAKEN && bg[BG[i]]) { GRRLIB_FreeTexture(bg[BG[i]]); bg[BG[i]] = NULL; }
    }
    if (which != ART_BOSS_MEGAJAW && globe) { GRRLIB_FreeTexture(globe); globe = NULL; }
    if (!atlas[A[which]]) atlas[A[which]] = load_spr(ATLAS_DATA[A[which]]);
    if (!bg[BG[which]]) bg[BG[which]] = load_bg(BG_DATA[BG[which]]);
    if (which == ART_BOSS_MEGAJAW && !globe) globe = load_spr(globe_map_png);
    boss_loaded = which;
}

static int bind_wrap(const GRRLIB_texImg *t, int sil, int wrap_s) {
    if (!t || !t->data) return 0;
    GXTexObj obj;
    GX_InitTexObj(&obj, t->data, t->w, t->h, t->format, wrap_s ? GX_REPEAT : GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjLOD(&obj, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_LoadTexObj(&obj, GX_TEXMAP0);
    if (sil) { /* color = vertex color, alpha = texture alpha * vertex alpha */
        GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
        GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    } else {
        GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    }
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    return 1;
}

static int bind(const GRRLIB_texImg *t, int sil) { return bind_wrap(t, sil, 0); }

static void unbind(void) {
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
}

/* Each frame is an independent, 32-byte-aligned CMPR texture. GX samples
 * the embedded data directly. There is no decode or frame upload. */
static const struct { unsigned offset; SpriteDef def; } cycles[SPR_COUNT] = {
#include "cycle_data.h"
};

int art_frame(int base, float progress) {
    return SPR_COUNT + 8*base + (int)(7*clampf01(progress)+.5f);
}

static const SpriteDef *sprite_def(int id) {
    return id < SPR_COUNT ? &SPRITES[id] : &cycles[(id-SPR_COUNT)/8].def;
}

static const GRRLIB_texImg *sprite_texture(int id) {
    if (id < SPR_COUNT) return atlas[SPRITES[id].atlas];
    unsigned frame = id-SPR_COUNT, track = frame/8;
    const SpriteDef *s = &cycles[track].def;
    static GRRLIB_texImg tex;
    tex.w = s->w; tex.h = s->h; tex.format = GX_TF_CMPR;
    tex.data = (void *)(cycles_cmpr + cycles[track].offset + (frame%8)*s->w*s->h/2);
    return &tex;
}

/* Quad with corners from local sprite px offsets via a 2x2 matrix. */
static void quad(int id, float x, float y, float m00, float m01, float m10, float m11, u32 color, int sil) {
    const SpriteDef *s = sprite_def(id);
    const GRRLIB_texImg *t = sprite_texture(id);
    if (!bind(t, sil)) return;
    float u0 = s->x / (float)t->w, v0 = s->y / (float)t->h;
    float u1 = (s->x + s->w) / (float)t->w, v1 = (s->y + s->h) / (float)t->h;
    float lx[4] = {-s->ax, s->w - s->ax, s->w - s->ax, -s->ax};
    float ly[4] = {-s->ay, -s->ay, s->h - s->ay, s->h - s->ay};
    float uu[4] = {u0, u1, u1, u0}, vv[4] = {v0, v0, v1, v1};
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    for (int k = 0; k < 4; k++) {
        GX_Position3f32(x + m00 * lx[k] + m01 * ly[k], y + m10 * lx[k] + m11 * ly[k], 0);
        GX_Color1u32(color);
        GX_TexCoord2f32(uu[k], vv[k]);
    }
    GX_End();
    unbind();
}

void art_shadow(int id, float x, float ground, float height, float scale, float dir) {
    float k = scale/sprite_def(id)->ppu;
    float h = clampf01(height/220);
    quad(id,x+height*.16f,ground,dir*k*(1-.16f*h),-.34f*k,0,.18f*k,
         col_alpha(0x14233EFF,.42f-.24f*h),1);
}

static void pose_quad(int id, float x, float y, float scale, float dir, float ang, u32 color, int sil) {
    float k = scale / sprite_def(id)->ppu, c = cosf(ang), s = sinf(ang);
    quad(id, x, y, dir * k * c, -dir * k * s, k * s, k * c, color, sil);
}

void spr(int id, float x, float y, float scale, float dir, float ang, u32 color) { pose_quad(id, x, y, scale, dir, ang, color, 0); }
void spr_sil(int id, float x, float y, float scale, float dir, float ang, u32 color) { pose_quad(id, x, y, scale, dir, ang, color, 1); }

void spr_xy(int id, float x, float y, float sx, float sy, float ang, u32 color) {
    float p = sprite_def(id)->ppu, c = cosf(ang), s = sinf(ang);
    quad(id, x, y, sx / p * c, -sy / p * s, sx / p * s, sy / p * c, color, 0);
}

void spr_sil_xy(int id, float x, float y, float sx, float sy, float ang, u32 color) {
    float p = sprite_def(id)->ppu, c = cosf(ang), s = sinf(ang);
    quad(id, x, y, sx / p * c, -sy / p * s, sx / p * s, sy / p * c, color, 1);
}

void spr_box(int id, float x, float y, float w, float h, u32 color) {
    const SpriteDef *s = sprite_def(id);
    quad(id, x + s->ax * w / s->w, y + s->ay * h / s->h, w / s->w, 0, 0, h / s->h, color, 0);
}

void spr_ribbon(int id, const float *px, const float *py, int n, float halfw, u32 color, int sil) {
    const SpriteDef *s = sprite_def(id);
    const GRRLIB_texImg *t = sprite_texture(id);
    if (n < 2 || !bind(t, sil)) return;
    float u0 = s->x / (float)t->w, u1 = (s->x + s->w) / (float)t->w;
    float v0 = s->y / (float)t->h, v1 = (s->y + s->h) / (float)t->h;
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, n * 2);
    for (int i = 0; i < n; i++) {
        int a = i > 0 ? i - 1 : 0, b = i < n - 1 ? i + 1 : n - 1;
        float tx = px[b] - px[a], ty = py[b] - py[a], l = sqrtf(tx * tx + ty * ty) + 1e-4f;
        float nx = -ty / l * halfw, ny = tx / l * halfw;
        float u = u0 + (u1 - u0) * i / (float)(n - 1);
        GX_Position3f32(px[i] + nx, py[i] + ny, 0); GX_Color1u32(color); GX_TexCoord2f32(u, v1);
        GX_Position3f32(px[i] - nx, py[i] - ny, 0); GX_Color1u32(color); GX_TexCoord2f32(u, v0);
    }
    GX_End();
    unbind();
}

void art_bg(int which, float time, u32 tint) {
    GRRLIB_texImg *t = bg[which];
    if (!t) return;
    if (!bind(t, 0)) return;
    /* Each horizontal layer samples its own part of the painting. The
     * horizon masks the join. The ground stays registered to gameplay. */
    static const float cuts[][2] = {{.50f,.76f},{.56f,.75f},{.49f,.66f},{.52f,.74f},{.54f,.72f},{.55f,.75f},{.50f,.73f}};
    float bounds[] = {0,cuts[which][0],cuts[which][1],1};
    static const float amplitude[] = {6,2,0};
    for (int i=0;i<3;i++) {
        float dx = amplitude[i]*sinf(time*.23f);
        float left = -22-view_margin+dx, right = 662+view_margin+dx;
        /* Feather each near layer over the previous one at the horizon. */
        float v[] = {bounds[i]-(i ? .035f : 0),bounds[i],bounds[i+1]};
        GX_Begin(GX_TRIANGLESTRIP,GX_VTXFMT0,6);
        for (int row=0;row<3;row++) {
            float y = -12+504*v[row];
            u32 color = i && row==0 ? tint & 0xFFFFFF00 : tint;
            GX_Position3f32(left,y,0); GX_Color1u32(color); GX_TexCoord2f32(0,v[row]);
            GX_Position3f32(right,y,0); GX_Color1u32(color); GX_TexCoord2f32(1,v[row]);
        }
        GX_End();
    }
    unbind();
}

/* Panning variant for the rail level: layers shift by pan*factor (ground
 * most, sky least) and each strip is overscanned 85 px per side so the
 * painting edge never enters the frame. Slight horizontal squeeze is the
 * price; keep |pan| <= 85. */
void art_bg_pan(int which, float pan, u32 tint) {
    GRRLIB_texImg *t = bg[which];
    if (!t) return;
    if (!bind(t, 0)) return;
    static const float cuts[][2] = {{.50f,.76f},{.56f,.75f},{.49f,.66f},{.52f,.74f},{.54f,.72f},{.55f,.75f},{.50f,.73f}};
    float bounds[] = {0,cuts[which][0],cuts[which][1],1};
    static const float factor[] = {0.10f,0.35f,0.70f};
    const float over = 85.0f;
    for (int i=0;i<3;i++) {
        float dx = pan*factor[i];
        float left = -22-view_margin-over+dx, right = 662+view_margin+over+dx;
        float v[] = {bounds[i]-(i ? .035f : 0),bounds[i],bounds[i+1]};
        GX_Begin(GX_TRIANGLESTRIP,GX_VTXFMT0,6);
        for (int row=0;row<3;row++) {
            float y = -12+504*v[row];
            u32 color = i && row==0 ? tint & 0xFFFFFF00 : tint;
            GX_Position3f32(left,y,0); GX_Color1u32(color); GX_TexCoord2f32(0,v[row]);
            GX_Position3f32(right,y,0); GX_Color1u32(color); GX_TexCoord2f32(1,v[row]);
        }
        GX_End();
    }
    unbind();
}

/* Mesh-bent sprite (cutout-style secondary motion without extra frames).
 * The sprite is cut into 8 strips along one axis; each strip edge is pushed
 * sideways by amp*w*sin(phase + freq*pos), with w ramping 0->1 between
 * local positions `from` and `to` (game units, same space as weak points). */
void spr_wave(int id, float x, float y, float sx, float sy, float dir, float ang, u32 color, int sil,
              int axis, float amp, float freq, float phase, float from, float to) {
    const SpriteDef *s = sprite_def(id);
    const GRRLIB_texImg *t = sprite_texture(id);
    if (!bind(t, sil)) return;
    const int N = 8;
    float kx = sx / s->ppu, ky = sy / s->ppu, c = cosf(ang), sn = sinf(ang);
    float u0 = s->x / (float)t->w, v0 = s->y / (float)t->h;
    float du = s->w / (float)t->w, dv = s->h / (float)t->h;
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (N + 1) * 2);
    for (int i = 0; i <= N; i++) {
        float f = i / (float)N;
        for (int e = 0; e < 2; e++) {
            /* axis 0: strips are columns (f along x), axis 1: rows (f along y) */
            float fx = axis == 0 ? f : (float)e, fy = axis == 0 ? (float)e : f;
            float lx = fx * s->w - s->ax, ly = fy * s->h - s->ay;      /* texture px from anchor */
            float pos = (axis == 0 ? lx : ly) / s->ppu;                 /* game units */
            float w = to != from ? clampf01((pos - from) / (to - from)) : 1;
            w = w * w * (3 - 2 * w);
            float off = amp * w * sinf(phase + freq * pos) * s->ppu;
            if (axis == 0) ly += off; else lx += off;
            GX_Position3f32(x + dir * (kx * lx * c - ky * ly * sn), y + (kx * lx * sn + ky * ly * c), 0);
            GX_Color1u32(color);
            GX_TexCoord2f32(u0 + fx * du, v0 + fy * dv);
        }
    }
    GX_End();
    unbind();
}

/* Spinning Unisphere: a lat/long mesh with the wrapped steel map. Faces whose
 * centers point away from the camera are drawn first (pass 0, darker, seen
 * through the open lattice), the near side after (pass 1, lit from the top-left). */
void art_globe(float cx, float cy, float R, float rot, float tilt, int pass) {
    if (!bind_wrap(globe, 0, 1)) return;
    enum { NLON = 24, NLAT = 12 };
    float ct = cosf(tilt), st = sinf(tilt);
    for (int j = 0; j < NLAT; j++) {
        for (int i = 0; i < NLON; i++) {
            float lat[4], lon[4];
            float la0 = -1.5708f + 3.14159f * j / NLAT, la1 = -1.5708f + 3.14159f * (j + 1) / NLAT;
            float lo0 = -3.14159f + 6.28318f * i / NLON, lo1 = -3.14159f + 6.28318f * (i + 1) / NLON;
            lat[0] = la1; lon[0] = lo0; lat[1] = la1; lon[1] = lo1; lat[2] = la0; lon[2] = lo1; lat[3] = la0; lon[3] = lo0;
            float mla = (la0 + la1) / 2, mlo = (lo0 + lo1) / 2;
            float zc = cosf(mla) * cosf(mlo), yc = sinf(mla);
            float zz = yc * st + zc * ct;
            if ((zz >= 0) != (pass == 1)) continue;
            GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
            for (int q = 0; q < 4; q++) {
                float X = cosf(lat[q]) * sinf(lon[q]), Y = sinf(lat[q]), Z = cosf(lat[q]) * cosf(lon[q]);
                float Y2 = Y * ct - Z * st, Z2 = Y * st + Z * ct;
                float l;
                if (pass == 1) { /* light from the upper left, toward the viewer */
                    float d = -0.45f * X + 0.55f * Y2 + 0.70f * Z2;
                    l = 0.55f + 0.5f * (d > 0 ? d : 0);
                } else l = 0.42f;
                if (l > 1) l = 1;
                u8 b = (u8)(l * 255);
                GX_Position3f32(cx + R * X, cy - R * Y2, 0);
                GX_Color4u8(b, b, (u8)(b * 1.02f > 255 ? 255 : b * 1.02f), 255);
                GX_TexCoord2f32((lon[q] + rot) / 6.28318f + 0.5f, 0.5f - lat[q] / 3.14159f);
            }
            GX_End();
        }
    }
    unbind();
}
