#ifndef SIM_GRRLIB_H
#define SIM_GRRLIB_H
#include <gccore.h>
typedef struct { int tilew; int tilestart; } GRRLIB_texImg;
static inline void GRRLIB_NGoneFilled(const guVector *v, const u32 *c, int n) { (void)v; (void)c; (void)n; }
static inline void GRRLIB_Rectangle(float x, float y, float w, float h, u32 c, int f) { (void)x;(void)y;(void)w;(void)h;(void)c;(void)f; }
static inline void GRRLIB_Circle(float x, float y, float r, u32 c, int f) { (void)x;(void)y;(void)r;(void)c;(void)f; }
static inline void GRRLIB_Ellipse(float x, float y, float rx, float ry, u32 c, int f) { (void)x;(void)y;(void)rx;(void)ry;(void)c;(void)f; }
static inline GRRLIB_texImg *GRRLIB_LoadTexture(const u8 *d) { (void)d; return 0; }
static inline void GRRLIB_InitTileSet(GRRLIB_texImg *t, int w, int h, int s) { (void)t;(void)w;(void)h;(void)s; }
static inline void GRRLIB_Printf(float x, float y, const GRRLIB_texImg *t, u32 c, float z, const char *f, ...) { (void)x;(void)y;(void)t;(void)c;(void)z;(void)f; }
#endif
