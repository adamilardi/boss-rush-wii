/* GX sprite renderer for the generated atlases (see art.h). */
#include <grrlib.h>
#include <math.h>
#include <malloc.h>
#include "art.h"
#include "atlas_common_png.h"
#include "atlas_kraken_png.h"
#include "atlas_megajaw_png.h"
#include "atlas_grindz_png.h"
#include "bg_kraken_jpg.h"
#include "bg_megajaw_jpg.h"
#include "bg_grindz_jpg.h"

static GRRLIB_texImg *atlas[ATLAS_COUNT];
static GRRLIB_texImg *bg[ART_BG_COUNT];
static int boss_loaded = -1;

static const u8 *const ATLAS_DATA[ATLAS_COUNT] = {
    [ATLAS_COMMON] = atlas_common_png, [ATLAS_KRAKEN] = atlas_kraken_png,
    [ATLAS_MEGAJAW] = atlas_megajaw_png, [ATLAS_GRINDZ] = atlas_grindz_png,
};
static const u8 *const BG_DATA[ART_BG_COUNT] = {bg_kraken_jpg, bg_megajaw_jpg, bg_grindz_jpg};

static unsigned tex_size(const GRRLIB_texImg *t) { return t ? t->w * t->h * 4 : 0; }

unsigned art_tex_bytes(void) {
    unsigned n = 0;
    for (int i = 0; i < ATLAS_COUNT; i++) n += tex_size(atlas[i]);
    for (int i = 0; i < ART_BG_COUNT; i++) n += tex_size(bg[i]);
    return n;
}

void art_init(void) {
    atlas[ATLAS_COMMON] = GRRLIB_LoadTexture(ATLAS_DATA[ATLAS_COMMON]);
    bg[ART_BG_KRAKEN] = GRRLIB_LoadTexture(BG_DATA[ART_BG_KRAKEN]);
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
    if (!atlas[A[which]]) atlas[A[which]] = GRRLIB_LoadTexture(ATLAS_DATA[A[which]]);
    if (!bg[BG[which]]) bg[BG[which]] = GRRLIB_LoadTexture(BG_DATA[BG[which]]);
    boss_loaded = which;
}

static int bind(const GRRLIB_texImg *t, int sil) {
    if (!t || !t->data) return 0;
    GXTexObj obj;
    GX_InitTexObj(&obj, t->data, t->w, t->h, t->format, GX_CLAMP, GX_CLAMP, GX_FALSE);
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

static void unbind(void) {
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
}

/* Quad with corners from local sprite px offsets via a 2x2 matrix. */
static void quad(int id, float x, float y, float m00, float m01, float m10, float m11, u32 color, int sil) {
    const SpriteDef *s = &SPRITES[id];
    const GRRLIB_texImg *t = atlas[s->atlas];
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

static void pose_quad(int id, float x, float y, float scale, float dir, float ang, u32 color, int sil) {
    float k = scale / SPRITES[id].ppu, c = cosf(ang), s = sinf(ang);
    quad(id, x, y, dir * k * c, -dir * k * s, k * s, k * c, color, sil);
}

void spr(int id, float x, float y, float scale, float dir, float ang, u32 color) { pose_quad(id, x, y, scale, dir, ang, color, 0); }
void spr_sil(int id, float x, float y, float scale, float dir, float ang, u32 color) { pose_quad(id, x, y, scale, dir, ang, color, 1); }

void spr_xy(int id, float x, float y, float sx, float sy, float ang, u32 color) {
    float p = SPRITES[id].ppu, c = cosf(ang), s = sinf(ang);
    quad(id, x, y, sx / p * c, -sy / p * s, sx / p * s, sy / p * c, color, 0);
}

void spr_box(int id, float x, float y, float w, float h, u32 color) {
    const SpriteDef *s = &SPRITES[id];
    quad(id, x + s->ax * w / s->w, y + s->ay * h / s->h, w / s->w, 0, 0, h / s->h, color, 0);
}

void spr_ribbon(int id, const float *px, const float *py, int n, float halfw, u32 color, int sil) {
    const SpriteDef *s = &SPRITES[id];
    const GRRLIB_texImg *t = atlas[s->atlas];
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

void art_bg(int which, float dy, u32 tint) {
    GRRLIB_texImg *t = bg[which];
    if (!t) return;
    if (!bind(t, 0)) return;
    float x0 = -16, y0 = dy - 12, x1 = 656, y1 = 492 + dy; /* overscan so screen shake never shows an edge */
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position3f32(x0, y0, 0); GX_Color1u32(tint); GX_TexCoord2f32(0, 0);
    GX_Position3f32(x1, y0, 0); GX_Color1u32(tint); GX_TexCoord2f32(1, 0);
    GX_Position3f32(x1, y1, 0); GX_Color1u32(tint); GX_TexCoord2f32(1, 1);
    GX_Position3f32(x0, y1, 0); GX_Color1u32(tint); GX_TexCoord2f32(0, 1);
    GX_End();
    unbind();
}
