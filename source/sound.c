#include <asndlib.h>
#include <gccore.h>
#include <ogc/dsp.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "sound.h"
#include "title_pcm.h"
#include "kraken_pcm.h"
#include "megajaw_pcm.h"
#include "grindz_pcm.h"
#include "robot_pcm.h"
#include "park_pcm.h"
#include "bakery_pcm.h"
#include "deli_pcm.h"
#include "produce_pcm.h"
#include "gfx.h"

/* Studio-shaped procedural arcade SFX synthesized once at startup into
 * 32-byte aligned buffers, paired with a priority voice-stealing mixer.
 * Music loops live in the .pcm files in data/ (tools/render_music.py). */
#define RATE 32000
#define CAPACITY 24576
#define TAU 6.2831853f
static s16 samples[SFX_COUNT][CAPACITY] __attribute__((aligned(32)));

static const struct { int length, volume, priority, max_poly; } defs[SFX_COUNT] = {
    [SFX_RIFLE]         = { 2560,  86, 1, 3},
    [SFX_SCATTER]       = { 7168, 134, 2, 3},
    [SFX_LAUNCH]        = { 5120, 118, 1, 3},
    [SFX_BLAST]         = { 9216, 140, 2, 3},
    [SFX_PLASMA]        = { 7680, 118, 2, 3},
    [SFX_SPIN]          = { 1792,  68, 1, 2},
    [SFX_VENT]          = { 8704, 102, 1, 2},
    [SFX_SHOT]          = { 2048,  82, 1, 3},
    [SFX_CHARGE]        = { 7680, 138, 2, 3},
    [SFX_DAMAGE]        = { 6144, 152, 3, 2},
    [SFX_BREACH]        = { 7168, 150, 2, 2},
    [SFX_BITE]          = { 4096, 154, 2, 2},
    [SFX_GEYSER]        = { 8192, 140, 2, 2},
    [SFX_POP]           = { 1536, 104, 1, 3},
    [SFX_HIT]           = { 1024,  66, 1, 3},
    [SFX_TINK]          = { 2048,  78, 1, 2},
    [SFX_BLOCK]         = { 5632, 146, 2, 3},
    [SFX_WARN]          = { 6656, 116, 3, 1},
    [SFX_ROAR]          = {10240, 160, 3, 2},
    [SFX_SLAM]          = { 5632, 162, 2, 2},
    [SFX_RELOAD]        = { 4608, 108, 1, 2},
    [SFX_ERROR]         = { 6656, 126, 2, 2},
    [SFX_MENU]          = { 2560,  86, 1, 2},
    [SFX_JOIN]          = { 5120, 114, 2, 2},
    [SFX_START]         = {10240, 124, 2, 1},
    [SFX_PAUSE]         = { 3584,  96, 2, 1},
    [SFX_MEGA]          = {11264, 164, 3, 2},
    [SFX_VICTORY]       = {24576, 140, 3, 1},
    [SFX_GAMEOVER]      = {22528, 134, 3, 1},
    [SFX_CROSSFIRE]     = { 7168, 126, 2, 2},
    [SFX_HEADSHOT]      = { 3584, 120, 2, 3},
    [SFX_DISARM]        = { 5632, 128, 2, 2},
    [SFX_RESCUE]        = {10752, 134, 2, 2},
    [SFX_ACTIVE_RELOAD] = { 5120, 128, 2, 2},
    [SFX_SHIELD_BREAK]  = { 6656, 138, 2, 2},
    [SFX_EXPLODE]       = {10752, 154, 2, 3},
    [SFX_CHAIN_UP]      = { 3584, 110, 2, 2},
    [SFX_OVERDRIVE]     = {14336, 144, 3, 1},
};

/* Deterministic noise so SFX sound consistent every boot without touching rand(). */
static u32 sfx_seed;
static float noise01(void) {
    sfx_seed = sfx_seed * 1664525u + 1013904223u;
    return ((s32)(sfx_seed >> 8) / 8388608.0f) - 1.0f;
}

static float soft_sqr(float ph) { return tanhf(sinf(ph) * 2.6f); }
static float tri(float ph) {
    float f = ph / TAU;
    float p = f - floorf(f);
    return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
}
static float soft_saw(float ph) {
    float f = ph / TAU;
    float r = 2.0f * (f - floorf(f + 0.5f));
    return 0.78f * r + 0.22f * sinf(ph);
}

/* 2-pole Chamberlin state-variable filter for clean resonant sweeps & shaping. */
typedef struct { float lp, bp; } Svf;
static void svf_step(Svf *s, float in, float cutoff_hz, float q) {
    float f = 2.0f * sinf(3.14159265f * fminf(cutoff_hz, RATE * 0.28f) / RATE);
    float hp = in - s->lp - q * s->bp;
    s->bp += f * hp;
    s->lp += f * s->bp;
}

static void put_norm(int s, const float *buf, int n, int fast_attack) {
    /* Anti-click fade-in and fade-out + DC block + gentle warm saturation. */
    int fade_in = fast_attack ? 14 : 48;     /* 0.44 ms or 1.5 ms */
    int fade_out = n > 640 ? 192 : n / 4;    /* up to 6 ms smooth release */
    float hp = 0.0f, prev = 0.0f, peak = 0.001f;
    static float tmp[CAPACITY];
    for (int i = 0; i < n; i++) {
        float x = buf[i];
        hp = 0.995f * (hp + x - prev);
        prev = x;
        float env = 1.0f;
        if (i < fade_in) env *= (float)i / fade_in;
        if (i > n - 1 - fade_out) env *= (float)(n - 1 - i) / fade_out;
        tmp[i] = hp * env;
        float a = fabsf(tmp[i]);
        if (a > peak) peak = a;
    }
    /* Normalize to punchy level while preserving natural dynamic range. */
    float gain = peak > 0.95f ? (0.95f / peak) : (peak < 0.55f ? (0.72f / peak) : 1.0f);
    for (int i = 0; i < n; i++) {
        float y = tanhf(tmp[i] * gain * 1.15f) / tanhf(1.15f);
        samples[s][i] = (s16)(y * 30500.0f);
    }
}

static void gen_sfx(int s) {
    static float buf[CAPACITY];
    int n = defs[s].length;
    sfx_seed = 0x5EED1234u ^ (u32)(s * 2654435761u);
    float ph = 0, ph2 = 0, ph3 = 0, lp = 0;
    Svf f1 = {0, 0}, f2 = {0, 0};
    int fast_atk = 0;

    for (int i = 0; i < n; i++) {
        float u = n > 1 ? (float)i / (n - 1) : 0.0f;
        float tt = i / (float)RATE;
        float x = 0.0f;
        float wn = noise01();

        switch (s) {
        case SFX_SHOT: { /* Crisp arcade dual-pistol crack + warm punch + short tail */
            fast_atk = 1;
            ph += TAU * (140.0f + 780.0f * expf(-tt * 95.0f)) / RATE;
            svf_step(&f1, wn, 2600.0f - 1800.0f * u, 0.7f);
            float crack = f1.bp * 1.15f * expf(-tt * 140.0f);
            float body = sinf(ph) * 0.72f * expf(-tt * 55.0f);
            float click = (i < 60) ? wn * 0.65f * (1.0f - i / 60.0f) : 0.0f;
            x = crack + body + click;
            break;
        }
        case SFX_RIFLE: { /* Tight tactical carbine snap + bolt clack */
            fast_atk = 1;
            ph += TAU * (120.0f + 560.0f * expf(-tt * 80.0f)) / RATE;
            svf_step(&f1, wn, 3200.0f - 2100.0f * u, 0.65f);
            float snap = (f1.bp * 1.1f + soft_saw(ph) * 0.35f) * expf(-tt * 72.0f);
            float punch = sinf(ph * 0.5f) * 0.55f * expf(-tt * 48.0f);
            float bolt_t = tt - 0.022f;
            float bolt = bolt_t > 0 ? sinf(bolt_t * TAU * 2200.0f) * 0.18f * expf(-bolt_t * 180.0f) : 0.0f;
            x = snap + punch + bolt;
            break;
        }
        case SFX_SCATTER: { /* Heavy shotgun chest-boom + wide blast + subtle rack */
            fast_atk = 1;
            ph += TAU * (48.0f + 220.0f * expf(-tt * 28.0f)) / RATE;
            svf_step(&f1, wn, 1900.0f * (1.0f - 0.78f * u) + 260.0f, 0.6f);
            float boom = sinf(ph) * 0.90f * expf(-tt * 16.0f);
            float blast = (f1.lp * 1.35f + f1.bp * 0.65f) * expf(-tt * 15.0f);
            float rack_t = tt - 0.13f;
            float rack = (rack_t > 0 && rack_t < 0.035f)
                       ? wn * 0.30f * sinf(rack_t / 0.035f * 3.14159f) : 0.0f;
            x = boom + blast + rack;
            break;
        }
        case SFX_LAUNCH: { /* Iconic hollow M79 grenade launcher "THOOMP!" */
            fast_atk = 1;
            ph += TAU * (78.0f + 290.0f * expf(-tt * 26.0f)) / RATE;
            svf_step(&f1, wn, 720.0f * (1.0f - 0.5f * u), 0.35f);
            x = (sinf(ph) * 0.85f + f1.bp * 0.80f) * expf(-tt * 18.0f);
            break;
        }
        case SFX_BLAST: { /* Layered grenade explosion: sub-drop + fiery roar + debris */
            fast_atk = 1;
            ph += TAU * (36.0f + 130.0f * expf(-tt * 18.0f)) / RATE;
            svf_step(&f1, wn, 1500.0f * expf(-tt * 7.5f) + 180.0f, 0.7f);
            svf_step(&f2, wn, 3600.0f, 0.9f);
            float sub = sinf(ph) * 0.95f * expf(-tt * 11.0f);
            float roar = f1.lp * 1.65f * powf(1.0f - u, 1.55f);
            float sizzle = f2.bp * 0.40f * expf(-tt * 16.0f);
            x = sub + roar + sizzle;
            break;
        }
        case SFX_PLASMA: { /* Sweeping resonant sci-fi plasma cannon discharge */
            fast_atk = 1;
            float f = 140.0f + 1850.0f * expf(-tt * 19.0f);
            ph += TAU * f / RATE;
            ph2 += TAU * (f * 1.498f) / RATE;
            svf_step(&f1, soft_saw(ph) * 0.7f + wn * 0.25f, 380.0f + 2800.0f * expf(-tt * 14.0f), 0.38f);
            x = (f1.lp * 0.75f + sinf(ph2) * 0.35f + sinf(ph * 0.5f) * 0.45f) * powf(1.0f - u, 0.95f);
            break;
        }
        case SFX_SPIN: { /* Tight non-fatiguing rotary minigun crack */
            fast_atk = 1;
            ph += TAU * (210.0f + 620.0f * expf(-tt * 95.0f)) / RATE;
            svf_step(&f1, wn, 2400.0f - 1100.0f * u, 0.6f);
            x = (f1.bp * 0.95f + soft_sqr(ph) * 0.35f) * expf(-tt * 75.0f);
            break;
        }
        case SFX_VENT: { /* Pressurized steam hiss cooling sweep */
            svf_step(&f1, wn, 3600.0f - 2400.0f * u, 0.35f);
            float env = sinf(u * 3.14159f) * (1.0f - 0.25f * u);
            x = (f1.bp * 1.1f + (wn - f1.lp) * 0.35f) * env;
            break;
        }
        case SFX_CHARGE: { /* Massive charged-B energy blast: harmonic sweep + punch */
            fast_atk = 1;
            float f = 920.0f * powf(52.0f / 920.0f, powf(u, 0.75f));
            ph += TAU * f / RATE;
            ph2 += TAU * (f * 1.5f) / RATE;
            svf_step(&f1, wn, 2200.0f * (1.0f - 0.7f * u), 0.5f);
            x = (soft_saw(ph) * 0.65f + sinf(ph2) * 0.40f + f1.lp * 0.75f) * powf(1.0f - u, 1.15f);
            break;
        }
        case SFX_DAMAGE: { /* Unmistakable team-hit crunch + warning sub-thump */
            fast_atk = 1;
            ph += TAU * (135.0f - 78.0f * u) / RATE;
            ph2 += TAU * (205.0f - 95.0f * u) / RATE;
            svf_step(&f1, wn, 1100.0f * (1.0f - 0.65f * u), 0.55f);
            x = (sinf(ph) * 0.85f + soft_sqr(ph2) * 0.28f + f1.lp * 0.95f) * powf(1.0f - u, 1.35f);
            break;
        }
        case SFX_BREACH: { /* Water surge + rising monster brass lunge */
            ph += TAU * (220.0f + 380.0f * u + sinf(tt * 36.0f) * 16.0f) / RATE;
            svf_step(&f1, wn, 500.0f + 2200.0f * sinf(u * 3.14159f), 0.45f);
            float env = sinf(u * 3.14159f * 0.88f + 0.12f);
            x = (soft_saw(ph) * 0.55f + f1.bp * 0.85f) * env;
            break;
        }
        case SFX_BITE: { /* Ferocious double-jaw bone-snap crunch */
            fast_atk = 1;
            float seg = tt < 0.052f ? tt : (tt - 0.052f);
            float env = (tt < 0.048f) ? expf(-seg * 52.0f)
                      : (tt >= 0.052f ? expf(-seg * 46.0f) * 1.15f : 0.15f);
            ph += TAU * (480.0f * expf(-seg * 38.0f) + 65.0f) / RATE;
            svf_step(&f1, wn, 1800.0f * expf(-seg * 25.0f) + 320.0f, 0.5f);
            x = (soft_sqr(ph) * 0.45f + f1.bp * 1.10f) * env;
            break;
        }
        case SFX_GEYSER: { /* Surging pressurized water-column roar + bubbly spray */
            svf_step(&f1, wn, 420.0f + 1600.0f * sinf(u * 3.14159f), 0.42f);
            svf_step(&f2, wn, 2900.0f + 900.0f * u, 0.55f);
            float bubble = 0.72f + 0.28f * sinf(tt * TAU * (14.0f + 12.0f * u));
            float env = powf(sinf(u * 3.14159f), 0.65f);
            x = (f1.lp * 1.35f + f2.bp * 0.55f * bubble) * env;
            break;
        }
        case SFX_POP: { /* Juicy upward bubble/projectile pop */
            fast_atk = 1;
            ph += TAU * (380.0f + 1280.0f * powf(u, 0.75f)) / RATE;
            float snap = (i < 110) ? wn * 0.55f * (1.0f - i / 110.0f) : 0.0f;
            x = sinf(ph) * 0.85f * expf(-tt * 72.0f) + snap;
            break;
        }
        case SFX_HIT: { /* Crisp, pleasant arcade hit-marker tick */
            fast_atk = 1;
            ph += TAU * (1350.0f - 480.0f * u) / RATE;
            svf_step(&f1, wn, 2600.0f, 0.45f);
            x = (tri(ph) * 0.65f + f1.bp * 0.55f) * expf(-tt * 115.0f);
            break;
        }
        case SFX_TINK: { /* Realistic metallic armor ricochet ping */
            fast_atk = 1;
            float p1 = sinf(tt * TAU * 2380.0f) * 0.55f;
            float p2 = sinf(tt * TAU * 3690.0f) * 0.35f;
            float p3 = sinf(tt * TAU * 5420.0f) * 0.20f * expf(-tt * 90.0f);
            svf_step(&f1, wn, 4200.0f, 0.4f);
            x = (p1 + p2 + p3) * expf(-tt * 65.0f) + f1.bp * 0.45f * expf(-tt * 160.0f);
            break;
        }
        case SFX_BLOCK: { /* Heroic metallic parry anvil clang + bright ring */
            fast_atk = 1;
            static const float partials[5] = {330.0f, 523.25f, 784.0f, 1318.5f, 2093.0f};
            float clang = 0.0f;
            for (int k = 0; k < 5; k++)
                clang += sinf(tt * TAU * partials[k]) * (0.38f - k * 0.055f) * expf(-tt * (14.0f + k * 4.5f));
            svf_step(&f1, wn, 2800.0f, 0.45f);
            x = clang * 1.15f + f1.bp * 0.70f * expf(-tt * 75.0f);
            break;
        }
        case SFX_WARN: { /* Musical urgent two-tone arcade danger klaxon */
            int seg = i / 1664;
            int local = i % 1664;
            float f = (seg % 2 == 0) ? 932.33f : 698.46f; /* Bb5 / F5 tritone-adjacent urgency */
            ph += TAU * f / RATE;
            float a_in = fminf(local / 96.0f, 1.0f);
            float a_out = fminf((1663 - local) / 120.0f, 1.0f);
            float env = a_in * a_out * (1.0f - 0.25f * u);
            x = (soft_sqr(ph) * 0.38f + sinf(ph * 2.0f) * 0.16f + tri(ph) * 0.28f) * env;
            break;
        }
        case SFX_ROAR: { /* Ferocious layered monster roar: FM growl + formant noise */
            float f = u < 0.32f ? (78.0f + 260.0f * (u / 0.32f))
                                : (180.0f - 125.0f * ((u - 0.32f) / 0.68f));
            float fm = sinf(tt * TAU * 27.0f) * 18.0f;
            ph += TAU * (f + fm) / RATE;
            svf_step(&f1, wn, 480.0f + 920.0f * sinf(u * 3.14159f), 0.38f);
            float growl = 0.60f + 0.40f * sinf(tt * TAU * 22.0f);
            float env = sinf(fminf(u * 1.18f, 1.0f) * 1.5708f) * powf(1.0f - u * 0.85f, 0.55f);
            x = (soft_saw(ph) * 0.65f + f1.bp * 1.15f) * growl * env;
            break;
        }
        case SFX_SLAM: { /* Earth-shaking sub-impact + rubble crackle */
            fast_atk = 1;
            ph += TAU * (34.0f + 150.0f * expf(-tt * 17.0f)) / RATE;
            svf_step(&f1, wn, 900.0f * expf(-tt * 9.0f) + 160.0f, 0.65f);
            x = sinf(ph) * 1.05f * expf(-tt * 12.0f) + f1.lp * 1.35f * expf(-tt * 22.0f);
            break;
        }
        case SFX_RELOAD: { /* Crisp magazine click -> metal slide CLACK */
            fast_atk = 1;
            float c1 = expf(-tt * 220.0f);
            float t2 = tt - 0.056f;
            float c2 = t2 > 0 ? expf(-t2 * 160.0f) : 0.0f;
            svf_step(&f1, wn, t2 > 0 ? 3200.0f : 2100.0f, 0.40f);
            x = f1.bp * (c1 * 0.9f + c2 * 1.15f)
              + sinf(tt * TAU * 1450.0f) * 0.32f * c1
              + (t2 > 0 ? sinf(t2 * TAU * 2250.0f) * 0.40f * c2 : 0.0f);
            break;
        }
        case SFX_ERROR: { /* Classic friendly game-show buzzer */
            ph += TAU * 138.59f / RATE;
            ph2 += TAU * 196.00f / RATE;
            float env = u < 0.72f ? 1.0f : (1.0f - u) / 0.28f;
            x = (soft_saw(ph) * 0.52f + soft_sqr(ph2) * 0.24f) * env;
            break;
        }
        case SFX_MENU: { /* Clean glossy Wii-style marimba/bell UI blip */
            ph += TAU * (740.0f + 370.0f * powf(u, 0.6f)) / RATE;
            x = (sinf(ph) * 0.65f + tri(ph * 2.0f) * 0.22f * expf(-tt * 50.0f)) * expf(-tt * 34.0f);
            break;
        }
        case SFX_JOIN: { /* Cheerful Wii-Remote-style ascending major chime (C5 -> G5) */
            int second = u >= 0.36f;
            float st = second ? (tt - 0.36f * (n / (float)RATE)) : tt;
            float f = second ? 783.99f : 523.25f;
            ph += TAU * f / RATE;
            float env = expf(-st * (second ? 16.0f : 24.0f));
            x = (sinf(ph) * 0.58f + sinf(ph * 2.0f) * 0.24f + tri(ph * 3.0f) * 0.12f * expf(-st * 45.0f)) * env;
            break;
        }
        case SFX_START: { /* Energetic arcade C5-E5-G5-C6 brassy synth fanfare */
            static const float notes[4] = {523.25f, 659.25f, 783.99f, 1046.50f};
            int seg = tt < 0.068f ? 0 : tt < 0.136f ? 1 : tt < 0.204f ? 2 : 3;
            float st = tt - seg * 0.068f;
            ph += TAU * notes[seg] / RATE;
            ph2 += TAU * (notes[seg] * 0.5f) / RATE;
            float env = expf(-st * (seg == 3 ? 9.0f : 16.0f)) * fminf(st / 0.005f, 1.0f);
            float chord = seg == 3 ? (sinf(tt * TAU * 523.25f) * 0.22f + sinf(tt * TAU * 659.25f) * 0.20f) : 0.0f;
            x = (soft_saw(ph) * 0.36f + sinf(ph) * 0.34f + tri(ph2) * 0.22f + chord) * env;
            break;
        }
        case SFX_PAUSE: { /* Soft glassy descending Wii-style chime (G5 -> D5) */
            int second = u >= 0.44f;
            float st = second ? (tt - 0.44f * (n / (float)RATE)) : tt;
            float f = second ? 587.33f : 783.99f;
            ph += TAU * f / RATE;
            x = (sinf(ph) * 0.62f + sinf(ph * 2.0f) * 0.22f * expf(-st * 45.0f)) * expf(-st * 22.0f);
            break;
        }
        case SFX_MEGA: { /* Monumental BFG laser: harmonic charge zap + huge sub shockwave */
            fast_atk = 1;
            float f = 1750.0f * powf(72.0f / 1750.0f, powf(u, 0.72f));
            ph += TAU * f / RATE;
            ph2 += TAU * (f * 1.503f) / RATE;
            ph3 += TAU * (54.0f - 18.0f * u) / RATE;
            svf_step(&f1, wn, 2400.0f * (1.0f - 0.72f * u) + 250.0f, 0.5f);
            float zap = (soft_saw(ph) * 0.48f + sinf(ph2) * 0.30f) * expf(-tt * 8.5f);
            float boom = (sinf(ph3) * 0.85f + f1.lp * 1.15f) * powf(1.0f - u, 1.05f);
            x = zap + boom;
            break;
        }
        case SFX_VICTORY: { /* Rich triumphant C5-E5-G5-C6 + warm major-9th chord shimmer */
            static const float notes[5] = {523.25f, 659.25f, 783.99f, 1046.50f, 1046.50f};
            int seg = tt < 0.10f ? 0 : tt < 0.20f ? 1 : tt < 0.30f ? 2 : tt < 0.40f ? 3 : 4;
            float st = tt - seg * 0.10f;
            ph += TAU * notes[seg] / RATE;
            float env = (seg == 4 ? expf(-st * 3.8f) : expf(-st * 11.5f)) * fminf(st / 0.006f, 1.0f);
            float lead = (soft_saw(ph) * 0.28f + sinf(ph) * 0.38f + sinf(ph * 2.0f) * 0.14f);
            float chord = 0.0f;
            if (seg == 4) {
                float shim = 0.85f + 0.15f * sinf(st * TAU * 6.5f);
                chord = (sinf(tt * TAU * 261.63f) * 0.24f
                       + sinf(tt * TAU * 523.25f) * 0.24f
                       + sinf(tt * TAU * 659.25f) * 0.22f
                       + sinf(tt * TAU * 783.99f) * 0.22f
                       + sinf(tt * TAU * 1174.66f) * 0.12f * expf(-st * 5.0f)) * shim;
            }
            x = (lead + chord) * env;
            break;
        }
        case SFX_GAMEOVER: { /* Expressive arcade descending minor cadence w/ warm bass */
            static const float notes[4] = {311.13f, 293.66f, 277.18f, 261.63f};
            static const float bass[4]  = {155.56f, 146.83f, 138.59f, 130.81f};
            int seg = tt < 0.15f ? 0 : tt < 0.30f ? 1 : tt < 0.45f ? 2 : 3;
            float st = tt - seg * 0.15f;
            float vib = seg == 3 ? (1.0f + 0.014f * sinf(st * 34.0f)) : 1.0f;
            ph += TAU * notes[seg] * vib / RATE;
            ph2 += TAU * bass[seg] / RATE;
            float env = (seg == 3 ? expf(-st * 4.5f) : expf(-st * 7.0f)) * fminf(st / 0.008f, 1.0f);
            svf_step(&f1, soft_saw(ph) * 0.55f + tri(ph2) * 0.45f, 1400.0f - 500.0f * u, 0.7f);
            x = (f1.lp + sinf(ph2) * 0.30f) * env;
            break;
        }
        case SFX_CROSSFIRE: { /* Sparkling stereo co-op twin-chime power chord */
            int second = u >= 0.32f;
            float st = second ? (tt - 0.32f * (n / (float)RATE)) : tt;
            float f = second ? 1318.51f : 880.0f;
            ph += TAU * f / RATE;
            x = (sinf(ph) * 0.52f + sinf(ph * 1.5f) * 0.30f + sinf(ph * 2.0f) * 0.18f) * expf(-st * 14.0f);
            break;
        }
        case SFX_HEADSHOT: { /* Sparkling crystalline twin-bell crit ding (C7 + G7) */
            fast_atk = 1;
            float b1 = sinf(tt * TAU * 2093.0f) * 0.58f * expf(-tt * 28.0f);
            float t2 = tt - 0.018f;
            float b2 = t2 > 0 ? sinf(t2 * TAU * 3135.96f) * 0.52f * expf(-t2 * 24.0f) : 0.0f;
            float glint = sinf(tt * TAU * 4186.0f) * 0.22f * expf(-tt * 55.0f);
            x = b1 + b2 + glint;
            break;
        }
        case SFX_DISARM: { /* Classic Virtua Cop metallic ricochet whip + bright chime */
            fast_atk = 1;
            float f = u < 0.42f ? (2200.0f - 1400.0f * (u / 0.42f)) : 1567.98f;
            ph += TAU * f / RATE;
            svf_step(&f1, wn, 3600.0f, 0.4f);
            float chime = u >= 0.42f ? sinf(tt * TAU * 2349.32f) * 0.32f : 0.0f;
            x = (sinf(ph) * 0.55f + tri(ph * 2.0f) * 0.22f + chime + f1.bp * 0.45f * expf(-tt * 80.0f)) * powf(1.0f - u, 0.85f);
            break;
        }
        case SFX_RESCUE: { /* Warm heroic D-major fanfare triad (D5-F#5-A5-D6) */
            static const float rn[4] = {587.33f, 739.99f, 880.0f, 1174.66f};
            int seg = u < 0.22f ? 0 : u < 0.44f ? 1 : u < 0.66f ? 2 : 3;
            float st = tt - seg * 0.074f;
            ph += TAU * rn[seg] / RATE;
            float env = expf(-st * (seg == 3 ? 9.0f : 18.0f)) * fminf(st / 0.005f, 1.0f);
            x = (sinf(ph) * 0.55f + soft_saw(ph) * 0.22f + sinf(ph * 2.0f) * 0.18f) * env;
            break;
        }
        case SFX_ACTIVE_RELOAD: { /* Snappy click-CLACK + golden harmonic DING! */
            fast_atk = 1;
            float c1 = expf(-tt * 240.0f);
            float t2 = tt - 0.036f;
            float c2 = t2 > 0 ? expf(-t2 * 18.0f) : 0.0f;
            svf_step(&f1, wn, 3400.0f, 0.45f);
            float ding = t2 > 0 ? (sinf(t2 * TAU * 1760.0f) * 0.60f
                                 + sinf(t2 * TAU * 2637.02f) * 0.34f * expf(-t2 * 24.0f)) * c2 : 0.0f;
            x = f1.bp * c1 * 0.85f + sinf(tt * TAU * 1200.0f) * 0.30f * c1 + ding;
            break;
        }
        case SFX_SHIELD_BREAK: { /* Metallic shatter + resonant power-down */
            fast_atk = 1;
            ph += TAU * (1080.0f * expf(-tt * 14.0f) + 180.0f) / RATE;
            svf_step(&f1, wn, 3400.0f - 2200.0f * u, 0.38f);
            float shards = (sinf(tt * TAU * 2790.0f) + sinf(tt * TAU * 4120.0f)) * 0.25f * expf(-tt * 28.0f);
            x = (f1.bp * 1.15f + soft_saw(ph) * 0.45f + shards) * expf(-tt * 12.0f);
            break;
        }
        case SFX_EXPLODE: { /* Big cinematic propane/barrel boom w/ fiery crackle */
            fast_atk = 1;
            ph += TAU * (30.0f + 125.0f * expf(-tt * 13.0f)) / RATE;
            svf_step(&f1, wn, 1200.0f * expf(-tt * 6.0f) + 140.0f, 0.65f);
            svf_step(&f2, wn, 2800.0f, 0.8f);
            float crackle = (fabsf(wn) > 0.72f ? wn : 0.0f) * 0.45f * powf(1.0f - u, 1.4f);
            x = sinf(ph) * 1.00f * expf(-tt * 9.0f) + f1.lp * 1.65f * powf(1.0f - u, 1.35f) + f2.bp * 0.30f * expf(-tt * 15.0f) + crackle;
            break;
        }
        case SFX_CHAIN_UP: { /* Bright rising arcade combo sparkle */
            ph += TAU * (1046.50f + 620.0f * powf(u, 0.7f)) / RATE;
            x = (sinf(ph) * 0.58f + sinf(ph * 2.0f) * 0.26f + tri(ph * 1.5f) * 0.16f) * expf(-tt * 22.0f);
            break;
        }
        case SFX_OVERDRIVE: { /* Electrifying surging power-up chord + shimmer */
            float f = 392.0f * powf(2.0f, u);
            ph += TAU * f / RATE;
            ph2 += TAU * (f * 1.25f) / RATE;
            ph3 += TAU * (f * 1.50f) / RATE;
            float env = sinf(u * 3.14159f) * (0.45f + 0.55f * u);
            float shimmer = 0.85f + 0.15f * sinf(tt * TAU * 18.0f);
            x = (soft_saw(ph) * 0.36f + sinf(ph2) * 0.30f + sinf(ph3) * 0.28f + sinf(ph * 2.0f) * 0.18f) * env * shimmer;
            break;
        }
        default:
            x = sinf(ph += TAU * 400.0f / RATE) * (1.0f - u);
            break;
        }
        (void)lp;
        buf[i] = x;
    }
    put_norm(s, buf, n, fast_atk);
}

/* One looping hardware-mixer voice leaves the other voices free for effects.
 * stage < 0 stops music (for victory / game over stings). */
void music_update(int stage, int paused) {
    static int playing = -2, was_paused;
    static const u8 *const tracks[] = {
        title_pcm, kraken_pcm, megajaw_pcm, grindz_pcm, robot_pcm, park_pcm, bakery_pcm, deli_pcm, produce_pcm
    };
    const u32 sizes[] = {
        title_pcm_size, kraken_pcm_size, megajaw_pcm_size, grindz_pcm_size,
        robot_pcm_size, park_pcm_size, bakery_pcm_size, deli_pcm_size, produce_pcm_size
    };
    const int ntracks = (int)(sizeof(tracks) / sizeof(tracks[0]));
    if (stage < 0) {
        if (playing >= 0) ASND_StopVoice(0);
        playing = -1;
        was_paused = 0;
        return;
    }
    if (stage >= ntracks) stage = 0;
    if (playing != stage) {
        if (playing >= 0) ASND_StopVoice(0);
        /* ASND reads whole cache lines. Never round past an embedded asset. */
        static u8 loop[1024 * 1024] __attribute__((aligned(32)));
        playing = -1;
        u32 size = sizes[stage], padded = (size + 31u) & ~31u;
        if (!size || size > sizeof loop) return;
        memcpy(loop, tracks[stage], size);
        memset(loop + size, 0, padded - size);
        DCFlushRange(loop, padded);
        if (ASND_SetInfiniteVoice(0, VOICE_MONO_16BIT, 22050, 0, loop,
                                  padded, 102, 102) != SND_OK) return;
        playing = stage;
        was_paused = 0;
    }
    if (paused != was_paused) {
        ASND_PauseVoice(0, paused);
        was_paused = paused;
    }
}

static struct { int sound, priority; u32 seq; } voice_meta[MAX_SND_VOICES];
static u32 voice_seq;

void sound_init(void) {
    ASND_Init();
    memset(voice_meta, 0, sizeof voice_meta);
    voice_seq = 0;
    music_update(0, 0);
    for (int s = 0; s < SFX_COUNT; s++) {
        gen_sfx(s);
        DCFlushRange(samples[s], defs[s].length * sizeof(s16));
    }
    ASND_Pause(0);
}

static int alloc_voice(Sound s) {
    int prio = defs[s].priority;
    int cap = defs[s].max_poly > 0 ? defs[s].max_poly : 3;
    int same_count = 0, oldest_same = -1;
    int free_voice = -1, steal_voice = -1;

    for (int v = 1; v < MAX_SND_VOICES; v++) {
        if (ASND_StatusVoice(v) == SND_UNUSED) {
            if (free_voice < 0) free_voice = v;
            continue;
        }
        if (voice_meta[v].sound == (int)s) {
            same_count++;
            if (oldest_same < 0 || voice_meta[v].seq < voice_meta[oldest_same].seq)
                oldest_same = v;
        }
        if (voice_meta[v].priority <= prio) {
            if (steal_voice < 0 ||
                voice_meta[v].priority < voice_meta[steal_voice].priority ||
                (voice_meta[v].priority == voice_meta[steal_voice].priority &&
                 voice_meta[v].seq < voice_meta[steal_voice].seq)) {
                steal_voice = v;
            }
        }
    }
    /* Prevent rapid-fire flanging and voice starvation by recycling excess copies. */
    if (same_count >= cap && oldest_same > 0) {
        ASND_StopVoice(oldest_same);
        return oldest_same;
    }
    if (free_voice > 0) return free_voice;
    if (steal_voice > 0) {
        ASND_StopVoice(steal_voice);
        return steal_voice;
    }
    return -1;
}

static void play_panned_pitched(Sound s, float pan, float pitch) {
    if (s < 0 || s >= SFX_COUNT) return;
    if (pan < -0.68f) pan = -0.68f;
    if (pan > 0.68f) pan = 0.68f;
    if (pitch < 0.70f) pitch = 0.70f;
    if (pitch > 1.50f) pitch = 1.50f;
    int vol = defs[s].volume;
    int left = (int)(vol * (1.0f - pan * 0.55f));
    int right = (int)(vol * (1.0f + pan * 0.55f));
    if (left > 255) left = 255;
    if (right > 255) right = 255;
    int voice = alloc_voice(s);
    if (voice > 0) {
        voice_meta[voice].sound = (int)s;
        voice_meta[voice].priority = defs[s].priority;
        voice_meta[voice].seq = ++voice_seq;
        ASND_SetVoice(voice, VOICE_MONO_16BIT, (int)(RATE * pitch), 0, samples[s],
                      defs[s].length * sizeof(s16), left, right, NULL);
    }
}

void sound_play(Sound s) { play_panned_pitched(s, 0.0f, 1.0f); }

void sound_play_pitched(Sound s, float x, float pitch) {
    float span = SCREEN_W * 0.5f + view_margin;
    float pan = span > 1.0f ? (x - SCREEN_W * 0.5f) / span : 0.0f;
    play_panned_pitched(s, pan, pitch);
}

void sound_play_at(Sound s, float x) {
    float jitter = 1.0f;
    if (s == SFX_SHOT || s == SFX_RIFLE || s == SFX_SPIN || s == SFX_SCATTER ||
        s == SFX_LAUNCH || s == SFX_BLAST || s == SFX_EXPLODE ||
        s == SFX_POP || s == SFX_HIT || s == SFX_TINK) {
        jitter = 0.965f + (rand() % 71) * 0.001f; /* +/-3.5% pitch jitter eliminates ear fatigue */
    }
    sound_play_pitched(s, x, jitter);
}

void sound_end(void) {
    /* The app is exiting. Stop DMA and reset the DSP instead of waiting
     * indefinitely for the ASND mixer to acknowledge its shutdown mail. */
    ASND_Pause(1);
    AUDIO_StopDMA();
    AUDIO_RegisterDMACallback(NULL);
    DSP_Halt();
    DSP_Reset();
}
