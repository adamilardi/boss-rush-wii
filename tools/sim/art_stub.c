/* No-op sprite renderer for the native balance sim. */
#include "art.h"
int art_frame(int base, float progress) { (void)progress; return base; }
void art_shadow(int id, float x, float y, float h, float s, float d) {}
void art_init(void) {}
void art_load_boss(int which) { (void)which; }
void art_load_bg(int which) { (void)which; }
unsigned art_tex_bytes(void) { return 0; }
void spr(int id, float x, float y, float scale, float dir, float ang, u32 color) { (void)id;(void)x;(void)y;(void)scale;(void)dir;(void)ang;(void)color; }
void spr_xy(int id, float x, float y, float sx, float sy, float ang, u32 color) { (void)id;(void)x;(void)y;(void)sx;(void)sy;(void)ang;(void)color; }
void spr_sil(int id, float x, float y, float scale, float dir, float ang, u32 color) { (void)id;(void)x;(void)y;(void)scale;(void)dir;(void)ang;(void)color; }
void spr_box(int id, float x, float y, float w, float h, u32 color) { (void)id;(void)x;(void)y;(void)w;(void)h;(void)color; }
void spr_ribbon(int id, const float *px, const float *py, int n, float halfw, u32 color, int sil) { (void)id;(void)px;(void)py;(void)n;(void)halfw;(void)color;(void)sil; }
void art_bg(int which, float dy, u32 tint) { (void)which;(void)dy;(void)tint; }
void art_bg_pan(int which, float pan, u32 tint) { (void)which;(void)pan;(void)tint; }
void spr_wave(int id, float x, float y, float sx, float sy, float dir, float ang, u32 color, int sil,
              int axis, float amp, float freq, float phase, float from, float to) {}
void art_globe(float cx, float cy, float R, float rot, float tilt, int pass) {}
void spr_sil_xy(int id, float x, float y, float sx, float sy, float ang, u32 color) {}

#include "sound.h"
void sound_play(Sound sound) { (void)sound; }
void sound_play_at(Sound sound, float x) { (void)sound; (void)x; }
void sound_play_pitched(Sound sound, float x, float pitch) { (void)sound; (void)x; (void)pitch; }
