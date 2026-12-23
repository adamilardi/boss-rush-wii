#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "gfx.h"
#include "font_png.h"

static GRRLIB_texImg *font_tex;
float view_margin;

void glow(float x, float y, float radius, u32 color) {
#ifdef GEKKO
    /* A local bloom halo in one additive fan. Preserve alpha blending for
     * the HUD, dark ink and translucent water drawn after this pass. */
    static const float circle[13][2] = {{1,0},{.866f,.5f},{.5f,.866f},{0,1},
        {-.5f,.866f},{-.866f,.5f},{-1,0},{-.866f,-.5f},{-.5f,-.866f},
        {0,-1},{.5f,-.866f},{.866f,-.5f},{1,0}};
    GX_SetBlendMode(GX_BM_BLEND,GX_BL_SRCALPHA,GX_BL_ONE,GX_LO_CLEAR);
    GX_Begin(GX_TRIANGLEFAN,GX_VTXFMT0,14);
    GX_Position3f32(x,y,0); GX_Color1u32(color);
    for (int i=0;i<13;i++) {
        GX_Position3f32(x+radius*circle[i][0], y+radius*circle[i][1],0);
        GX_Color1u32(color & 0xFFFFFF00);
    }
    GX_End();
    GX_SetBlendMode(GX_BM_BLEND,GX_BL_SRCALPHA,GX_BL_INVSRCALPHA,GX_LO_CLEAR);
#else
    (void)x; (void)y; (void)radius; (void)color;
#endif
}

void gfx_init(void) {
    font_tex = GRRLIB_LoadTexture(font_png);
    GRRLIB_InitTileSet(font_tex, 20, 32, 32);
}

u32 col_alpha(u32 c, float a) {
    if (a < 0) a = 0;
    if (a > 1) a = 1;
    return (c & 0xFFFFFF00) | (u32)((c & 0xFF) * a);
}

u32 col_lerp(u32 a, u32 b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    u32 out = 0;
    for (int s = 0; s < 32; s += 8) {
        float ca = (a >> s) & 0xFF, cb = (b >> s) & 0xFF;
        out |= ((u32)(ca + (cb - ca) * t) & 0xFF) << s;
    }
    return out;
}

float text_width(const char *s, float zoom) { return strlen(s) * 20.0f * zoom; }

static void text_raw(float x, float y, float zoom, u32 color, const char *buf) {
    u32 shadow = col_alpha(BLACK, (color & 0xFF) / 255.0f * 0.85f);
    float o = 2.0f * zoom;
    if (o < 1.5f) o = 1.5f;
    GRRLIB_Printf(x + o, y + o, font_tex, shadow, zoom, "%s", buf);
    GRRLIB_Printf(x, y, font_tex, color, zoom, "%s", buf);
}

void text(float x, float y, float zoom, u32 color, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    text_raw(x, y, zoom, color, buf);
}

void text_c(float cx, float y, float zoom, u32 color, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    text_raw(cx - text_width(buf, zoom) / 2, y, zoom, color, buf);
}

void rect(float x, float y, float w, float h, u32 c) { GRRLIB_Rectangle(x, y, w, h, c, true); }

void rect_outline(float x, float y, float w, float h, u32 c, int thick) {
    rect(x, y, w, thick, c);
    rect(x, y + h - thick, w, thick, c);
    rect(x, y, thick, h, c);
    rect(x + w - thick, y, thick, h, c);
}

void grad_rect(float x, float y, float w, float h, u32 top, u32 bottom) {
    guVector v[4] = {{x, y, 0}, {x + w, y, 0}, {x + w, y + h, 0}, {x, y + h, 0}};
    u32 c[4] = {top, top, bottom, bottom};
    GRRLIB_NGoneFilled(v, c, 4);
}

void disc(float x, float y, float r, u32 c) { GRRLIB_Circle(x, y, r, c, true); }

void ring(float x, float y, float r, u32 c, int thick) {
    for (int i = 0; i < thick; i++) GRRLIB_Circle(x, y, r - i * 0.8f, c, false);
}

void ellipse(float x, float y, float rx, float ry, u32 c) { GRRLIB_Ellipse(x, y, rx, ry, c, true); }

void thick_line(float x1, float y1, float x2, float y2, float w, u32 c) {
    float dx = x2 - x1, dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;
    guVector v[4] = {{x1 + nx, y1 + ny, 0}, {x2 + nx, y2 + ny, 0}, {x2 - nx, y2 - ny, 0}, {x1 - nx, y1 - ny, 0}};
    u32 cc[4] = {c, c, c, c};
    GRRLIB_NGoneFilled(v, cc, 4);
}

void arc_ring(float x, float y, float r, float frac, u32 c, float w) {
    int segs = (int)(32 * frac);
    for (int i = 0; i < segs; i++) {
        float a0 = -M_PI / 2 + (2 * M_PI) * i / 32.0f, a1 = -M_PI / 2 + (2 * M_PI) * (i + 1) / 32.0f;
        thick_line(x + cosf(a0) * r, y + sinf(a0) * r, x + cosf(a1) * r, y + sinf(a1) * r, w, c);
    }
}

void bar(float x, float y, float w, float h, float frac, u32 fg, u32 bg) {
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    rect(x - 2, y - 2, w + 4, h + 4, BLACK);
    rect(x, y, w, h, bg);
    if (frac > 0) {
        rect(x, y, w * frac, h, fg);
        rect(x, y, w * frac, h / 3, col_alpha(WHITE, 0.25f));
    }
}

void magazine(float x,float y,float w,int rounds,int capacity,float reload,u32 color) {
    if (reload>0) {
        rect(x,y,w,6,0x49242BFF);
        rect(x,y,w*(1-reload),6,0xFFAB48FF);
        return;
    }
    float step=w/capacity;
    for (int i=0;i<capacity;i++)
        rect(x+i*step,y,step-(step<4?1:2),5,i>=rounds ? 0x354664FF : capacity>3 && rounds<=3 ? 0xFFAB48FF : color);
}
