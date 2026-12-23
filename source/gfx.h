#ifndef GFX_H
#define GFX_H
#include <grrlib.h>

#define SCREEN_W 640
#define SCREEN_H 480

#define WHITE 0xFFFFFFFF
#define BLACK 0x000000FF

void gfx_init(void);
extern float view_margin; /* extra game units visible on each side in 16:9 */
void glow(float x, float y, float radius, u32 color);
u32 col_alpha(u32 c, float a);           /* multiply alpha */
u32 col_lerp(u32 a, u32 b, float t);

/* Text: monospace tile font, 20x32 px per glyph at zoom 1. */
float text_width(const char *s, float zoom);
void text(float x, float y, float zoom, u32 color, const char *fmt, ...);
void text_c(float cx, float y, float zoom, u32 color, const char *fmt, ...); /* centered */

/* Shapes */
void rect(float x, float y, float w, float h, u32 c);
void rect_outline(float x, float y, float w, float h, u32 c, int thick);
void grad_rect(float x, float y, float w, float h, u32 top, u32 bottom);
void disc(float x, float y, float r, u32 c);
void ring(float x, float y, float r, u32 c, int thick);
void ellipse(float x, float y, float rx, float ry, u32 c);
void thick_line(float x1, float y1, float x2, float y2, float w, u32 c);
void arc_ring(float x, float y, float r, float frac, u32 c, float w); /* progress ring */
void magazine(float x,float y,float w,int rounds,int capacity,float reload,u32 color);
void bar(float x, float y, float w, float h, float frac, u32 fg, u32 bg);

#endif
