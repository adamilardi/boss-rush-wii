#include <asndlib.h>
#include <gccore.h>
#include <ogc/dsp.h>
#include <math.h>
#include <stdlib.h>
#include "sound.h"
#include "title_pcm.h"
#include "kraken_pcm.h"
#include "megajaw_pcm.h"
#include "grindz_pcm.h"
#include "robot_pcm.h"
#include "park_pcm.h"
#include "bakery_pcm.h"
#include "gfx.h"

/* Short synthesized effects, generated once at startup. Each sound is a
 * small recipe (oscillator sweeps + shaped noise) rather than a plain sine
 * sweep, so shots, pops, clangs and alarms read apart on the Wii Remote
 * speaker and on TV audio. Music loops live in the .pcm files in data/ (render_music.py). */
#define RATE 32000
#define CAPACITY 24576
static s16 samples[SFX_COUNT][CAPACITY] __attribute__((aligned(32)));

static const struct { int length, volume; } defs[SFX_COUNT] = {
    [SFX_RIFLE] = {2048,74}, [SFX_SCATTER] = {6656,126},
    [SFX_LAUNCH] = {4608,110}, [SFX_BLAST] = {8192,126},
    [SFX_PLASMA] = {7168,110}, [SFX_SPIN] = {1536,58}, [SFX_VENT] = {8192,95},
    [SFX_SHOT]   = {1536, 70},
    [SFX_CHARGE] = {6144, 130},
    [SFX_DAMAGE] = {5120, 145},
    [SFX_BREACH] = {6144, 150},
    [SFX_BITE]   = {3072, 150},
    [SFX_GEYSER] = {7168, 140},
    [SFX_POP]    = {1024, 95},
    [SFX_HIT]    = {768, 55},
    [SFX_TINK]   = {1536, 70},
    [SFX_BLOCK]  = {4096, 140},
    [SFX_WARN]   = {6144, 110},
    [SFX_ROAR]   = {8192, 160},
    [SFX_SLAM]   = {4096, 160},
    [SFX_RELOAD] = {4096, 100},
    [SFX_ERROR]  = {6144, 120},
    [SFX_MENU]   = {2048, 80},
    [SFX_JOIN]   = {4096, 105},
    [SFX_START]  = {8192, 115},
    [SFX_PAUSE]     = {3072, 90},
    [SFX_MEGA]      = {8192, 155},
    [SFX_VICTORY]   = {24576, 130},
    [SFX_GAMEOVER]  = {20480, 125},
    [SFX_CROSSFIRE] = {6144, 118},
    [SFX_HEADSHOT]      = {2560, 112},
    [SFX_DISARM]        = {4608, 122},
    [SFX_RESCUE]        = {9216, 128},
    [SFX_ACTIVE_RELOAD] = {3584, 120},
    [SFX_SHIELD_BREAK]  = {5632, 134},
    [SFX_EXPLODE]       = {9216, 148},
    [SFX_CHAIN_UP]      = {2560, 102},
    [SFX_OVERDRIVE]     = {12288, 138},
};

static float noise01(void) { return (rand() / (float)RAND_MAX) * 2.0f - 1.0f; }
static float sqr(float ph) { return sinf(ph) >= 0 ? 1.0f : -1.0f; }
static float saw(float ph) {
    float f = ph / 6.2831853f;
    return 2.0f * (f - floorf(f + 0.5f));
}
static void put(int s, int i, float x) {
    if (x > 0.95f) x = 0.95f;
    if (x < -0.95f) x = -0.95f;
    samples[s][i] = (s16)(x * 30000.0f);
}

static void gen_sfx(int s) {
    int n = defs[s].length;
    float ph = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float u = n > 1 ? (float)i / (n - 1) : 0;   /* 0..1 through the sound */
        float tt = i / (float)RATE;                 /* seconds */
        float x = 0;
        switch (s) {
        case SFX_RIFLE:
            ph+=6.2831853f*(620-510*u)/RATE;
            x=(noise01()*.63f+saw(ph)*.56f)*expf(-tt*53);
            break;
        case SFX_SCATTER:
        case SFX_BLAST:
            lp+=(s==SFX_BLAST?.14f:.43f)*(noise01()-lp);
            ph+=6.2831853f*(s==SFX_BLAST?92:163)*(1-.75f*u)/RATE;
            x=(lp*1.55f+.55f*sinf(ph))*expf(-u*3.4f);
            break;
        case SFX_LAUNCH:
            ph+=6.2831853f*(92+360*expf(-u*10))/RATE;
            x=(sinf(ph)+noise01()*.15f)*(1-u)*(1-u);
            break;
        case SFX_PLASMA:
            ph+=6.2831853f*(150+1750*expf(-u*5))/RATE;
            x=(.6f*sinf(ph)+.3f*sinf(ph*1.52f))*(1-u);
            break;
        case SFX_SPIN:
            x=(.55f*noise01()+.43f*sqr(tt*1870))*expf(-u*4);
            break;
        case SFX_VENT:
            lp+=.22f*(noise01()-lp);
            x=(noise01()-lp)*sinf(u*3.14159f)*.66f;
            break;
        case SFX_SHOT:
            ph += 6.2831853f * (900.0f - 600.0f * u) / RATE;
            x = sqr(ph) * 0.55f * expf(-tt * 90) + noise01() * 0.5f * expf(-tt * 180);
            break;
        case SFX_CHARGE:
            ph += 6.2831853f * (680.0f * powf(60.0f / 680.0f, u)) / RATE;
            x = (saw(ph) * 0.7f + noise01() * 0.45f) * powf(1 - u, 1.3f);
            break;
        case SFX_DAMAGE:
            ph += 6.2831853f * (140.0f - 85.0f * u) / RATE;
            lp += 0.3f * (noise01() - lp);
            x = (sinf(ph) * 0.85f + lp * 0.6f) * (1 - u) * (1 - u);
            break;
        case SFX_BREACH:
            ph += 6.2831853f * (280.0f + 360.0f * u + sinf(tt * 40) * 18) / RATE;
            x = (saw(ph) * 0.55f + noise01() * 0.3f * sinf(u * 3.14159f)) * (0.3f + 0.7f * u);
            break;
        case SFX_BITE: { /* double chomp: snap at 0 and at 40% */
            float seg = tt < 0.04f ? tt : (tt - 0.04f);
            float on = (tt < 0.035f || (tt > 0.04f && tt < 0.075f)) ? 1.0f : 0.25f;
            ph += 6.2831853f * (520.0f * expf(-seg * 40)) / RATE;
            x = (sqr(ph) * 0.5f + noise01() * 0.7f) * expf(-seg * 55) * on;
            break;
        }
        case SFX_GEYSER:
            lp += (0.12f + 0.25f * u) * (noise01() - lp);
            ph += 6.2831853f * (480.0f + 440.0f * u) / RATE;
            x = lp * 2.2f * powf(sinf(u * 3.14159f), 0.7f) + sinf(ph) * 0.10f * sinf(u * 3.14159f);
            break;
        case SFX_POP:
            ph += 6.2831853f * (480.0f + 1020.0f * u) / RATE;
            x = sinf(ph) * 0.8f * expf(-tt * 110) + (i < 140 ? noise01() * 0.5f * expf(-tt * 160) : 0);
            break;
        case SFX_HIT:
            ph += 6.2831853f * (1500.0f - 550.0f * u) / RATE;
            x = sqr(ph) * 0.5f * expf(-tt * 130);
            break;
        case SFX_TINK:
            lp += 0.05f * (noise01() - lp);
            x = (sinf(tt * 6.2831853f * 2350) * 0.5f + sinf(tt * 6.2831853f * 3480) * 0.3f)
                * expf(-tt * 85) + lp * 0.4f * expf(-tt * 120);
            break;
        case SFX_BLOCK: {
            static const float partials[4] = {296, 523, 784, 1244};
            float clang = 0;
            for (int k = 0; k < 4; k++)
                clang += sinf(tt * 6.2831853f * partials[k]) * (0.42f - k * 0.07f);
            x = clang * expf(-tt * 24) + noise01() * 0.5f * expf(-tt * 65);
            break;
        }
        case SFX_WARN: { /* two-tone alarm: 880 / 659 alternating every 48 ms */
            int seg = i / 1536;
            float f = (seg % 2 == 0) ? 880.0f : 659.0f;
            ph += 6.2831853f * f / RATE;
            float env = fminf(i % 1536 / 48.0f, 1.0f) * fminf((1535 - i % 1536) / 48.0f, 1.0f);
            x = sqr(ph) * 0.42f * env * (i > n - 2200 ? (n - i) / 2200.0f : 1.0f);
            break;
        }
        case SFX_ROAR: {
            float f = u < 0.4f ? 70.0f + 300.0f * u : 190.0f - 225.0f * (u - 0.4f) / 0.6f;
            ph += 6.2831853f * f / RATE;
            lp += 0.18f * (noise01() - lp);
            float growl = 0.55f + 0.45f * sinf(tt * 6.2831853f * 21);
            x = (saw(ph) * 0.75f + lp * 0.9f) * growl * sinf(fminf(u * 1.15f, 1.0f) * 1.5708f);
            break;
        }
        case SFX_SLAM:
            ph += 6.2831853f * (150.0f * expf(-tt * 14) + 32.0f) / RATE;
            lp += 0.25f * (noise01() - lp);
            x = sinf(ph) * expf(-tt * 16) + lp * 1.1f * expf(-tt * 38);
            break;
        case SFX_RELOAD: { /* click ... clack */
            float c1 = expf(-tt * 260);
            float t2 = tt - 0.045f;
            float c2 = t2 > 0 ? expf(-t2 * 220) : 0;
            if (i < 200) x += noise01() * c1 * 0.9f;
            if (t2 > 0 && t2 < 0.006f) x += noise01() * c2 * 0.9f;
            ph += 6.2831853f * 1800.0f / RATE;
            x += sqr(ph) * 0.25f * (c1 + c2 * 0.8f);
            break;
        }
        case SFX_ERROR:
            ph += 6.2831853f * 132.0f / RATE;
            x = (sqr(ph) * 0.5f + sinf(ph * 3) * 0.22f) * (u < 0.7f ? 1.0f : (1.0f - u) / 0.3f);
            break;
        case SFX_MENU: { /* short rising blip: menu tick, also the charge-ready ding */
            ph += 6.2831853f * (700.0f + 500.0f * u) / RATE;
            x = sqr(ph) * 0.45f * (1 - u) * (1 - u) + sinf(ph) * 0.3f * expf(-tt * 22);
            break;
        }
        case SFX_JOIN: { /* two-note chirp up, like a remote pairing cheer */
            float f = u < 0.4f ? 523.0f : 784.0f;
            ph += 6.2831853f * f * (1.0f + 0.06f * sinf(tt * 55)) / RATE;
            x = (sqr(ph) * 0.4f + sinf(ph * 2) * 0.18f) * powf(1 - u, 0.8f);
            break;
        }
        case SFX_START: { /* C-E-G-C fanfare arpeggio, square + saw stack */
            static const float notes[4] = {523.25f, 659.25f, 783.99f, 1046.5f};
            int seg = (int)(u * 4.0f);
            if (seg > 3) seg = 3;
            ph += 6.2831853f * notes[seg] / RATE;
            float env = expf(-tt * 7) * (u < 0.05f ? u / 0.05f : 1.0f);
            x = (sqr(ph) * 0.42f + saw(ph) * 0.22f + sinf(ph * 2) * 0.12f) * env;
            break;
        }
        case SFX_PAUSE: { /* falling two-tone blip */
            float f = u < 0.45f ? 720.0f : 430.0f;
            ph += 6.2831853f * f / RATE;
            x = sqr(ph) * 0.42f * sinf(u * 3.14159f);
            break;
        }
        case SFX_MEGA: { /* beam zap sweeping down over a low boom */
            float f = 1500.0f * powf(90.0f / 1500.0f, u);
            ph += 6.2831853f * f / RATE;
            lp += 0.22f * (noise01() - lp);
            float zap = (saw(ph) * 0.55f + sqr(ph) * 0.3f) * expf(-tt * 20);
            float boom = (sinf(tt * 6.2831853f * 55) * 0.8f + lp * 1.5f) * expf(-tt * 13);
            x = zap + boom * (u < 0.6f ? 1.0f : (1 - u) / 0.4f);
            break;
        }
        case SFX_VICTORY: { /* bright arcade victory fanfare: C5-E5-G5-C6 + triumphant hold */
            static const float notes[5] = {523.25f, 659.25f, 783.99f, 1046.50f, 1046.50f};
            int seg = tt < 0.11f ? 0 : tt < 0.22f ? 1 : tt < 0.33f ? 2 : tt < 0.44f ? 3 : 4;
            float st = seg == 0 ? tt : seg == 1 ? tt - 0.11f : seg == 2 ? tt - 0.22f : seg == 3 ? tt - 0.33f : tt - 0.44f;
            float f = notes[seg];
            ph += 6.2831853f * f / RATE;
            float env = seg == 4 ? expf(-st * 4.2f) : expf(-st * 11.0f);
            float chord = seg == 4 ? (sinf(tt * 6.2831853f * 523.25f) * 0.25f + sinf(tt * 6.2831853f * 659.25f) * 0.22f + sinf(tt * 6.2831853f * 783.99f) * 0.22f) : 0;
            x = (sqr(ph) * 0.36f + saw(ph) * 0.22f + sinf(ph * 2) * 0.14f + chord) * env * (st < 0.008f ? st / 0.008f : 1.0f);
            break;
        }
        case SFX_GAMEOVER: { /* classic descending minor cadence: Eb4-D4-Db4-C4 */
            static const float notes[4] = {311.13f, 293.66f, 277.18f, 261.63f};
            int seg = tt < 0.14f ? 0 : tt < 0.28f ? 1 : tt < 0.42f ? 2 : 3;
            float st = seg * 0.14f;
            float dt_seg = tt - st;
            float vib = seg == 3 ? 1.0f + 0.015f * sinf(dt_seg * 38.0f) : 1.0f;
            ph += 6.2831853f * notes[seg] * vib / RATE;
            float env = seg == 3 ? expf(-dt_seg * 5.0f) : expf(-dt_seg * 7.5f);
            x = (saw(ph) * 0.45f + sinf(ph * 0.5f) * 0.35f) * env * (dt_seg < 0.01f ? dt_seg / 0.01f : 1.0f);
            break;
        }
        case SFX_CROSSFIRE: { /* sparkling co-op power-chord chime */
            float f = u < 0.35f ? 880.0f : 1318.5f;
            ph += 6.2831853f * f / RATE;
            x = (sinf(ph) * 0.5f + sinf(ph * 1.5f) * 0.3f + sqr(ph) * 0.15f) * powf(1 - u, 1.1f);
            break;
        }
        case SFX_HEADSHOT: { /* crisp glass-bell crit ding */
            ph += 6.2831853f * (2100.0f + 420.0f * (1 - u)) / RATE;
            x = (sinf(ph) * 0.65f + sinf(ph * 2.02f) * 0.35f) * expf(-tt * 38);
            break;
        }
        case SFX_DISARM: { /* Virtua Cop ricochet whip + bright chime */
            float f = u < 0.45f ? 1900.0f - 1100.0f * u : 1568.0f;
            ph += 6.2831853f * f / RATE;
            x = (sinf(ph) * 0.6f + saw(ph) * 0.25f + (u < 0.2f ? noise01() * 0.4f : 0)) * powf(1 - u, 1.0f);
            break;
        }
        case SFX_RESCUE: { /* ascending major triad hero fanfare */
            static const float rn[3] = {587.33f, 739.99f, 880.0f};
            int seg = u < 0.33f ? 0 : u < 0.66f ? 1 : 2;
            ph += 6.2831853f * rn[seg] / RATE;
            x = (sinf(ph) * 0.55f + sqr(ph) * 0.25f + sinf(ph * 2) * 0.18f) * powf(1 - u * 0.7f, 1.1f);
            break;
        }
        case SFX_ACTIVE_RELOAD: { /* snappy double-click + golden ping */
            float c1 = expf(-tt * 280);
            float t2 = tt - 0.036f;
            float c2 = t2 > 0 ? expf(-t2 * 95) : 0;
            ph += 6.2831853f * (t2 > 0 ? 1760.0f : 1200.0f) / RATE;
            x = (i < 160 ? noise01() * c1 * 0.8f : 0) + sinf(ph) * (0.4f * c1 + 0.75f * c2);
            break;
        }
        case SFX_SHIELD_BREAK: { /* metallic shatter + clang */
            lp += 0.28f * (noise01() - lp);
            ph += 6.2831853f * (980.0f - 620.0f * u) / RATE;
            x = (lp * 1.1f + sinf(ph) * 0.5f + sqr(ph * 1.41f) * 0.35f) * expf(-tt * 18);
            break;
        }
        case SFX_EXPLODE: { /* punchy propane/crate boom */
            lp += 0.14f * (noise01() - lp);
            ph += 6.2831853f * (110.0f * expf(-tt * 12) + 34.0f) / RATE;
            x = (sinf(ph) * 0.85f + lp * 1.75f) * powf(1 - u, 1.6f);
            break;
        }
        case SFX_CHAIN_UP: { /* bright rising arcade combo ping */
            ph += 6.2831853f * (1046.5f + 520.0f * u) / RATE;
            x = (sinf(ph) * 0.6f + sinf(ph * 2) * 0.25f) * expf(-tt * 28);
            break;
        }
        case SFX_OVERDRIVE: { /* triumphant surging overdrive chord */
            float f = 440.0f + 440.0f * u;
            ph += 6.2831853f * f / RATE;
            x = (saw(ph) * 0.45f + sinf(ph * 1.5f) * 0.35f + sqr(ph * 0.5f) * 0.25f) * sinf(u * 3.14159f);
            break;
        }
        default:
            x = sinf(ph += 6.2831853f * 400.0f / RATE) * (1 - u);
            break;
        }
        put(s, i, x);
    }
}

/* One looping hardware-mixer voice leaves the other voices free for effects.
 * stage < 0 stops music (for victory / game over stings). */
void music_update(int stage, int paused) {
    static int playing = -2, was_paused;
    static const u8 *const tracks[] = {
        title_pcm, kraken_pcm, megajaw_pcm, grindz_pcm, robot_pcm, park_pcm, bakery_pcm, robot_pcm
    };
    const u32 sizes[] = {
        title_pcm_size, kraken_pcm_size, megajaw_pcm_size, grindz_pcm_size,
        robot_pcm_size, park_pcm_size, bakery_pcm_size, robot_pcm_size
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
        ASND_SetInfiniteVoice(0, VOICE_MONO_16BIT, 22050, 0, (void *)tracks[stage],
                              sizes[stage], 108, 108);
        playing = stage;
        was_paused = 0;
    }
    if (paused != was_paused) {
        ASND_PauseVoice(0, paused);
        was_paused = paused;
    }
}

void sound_init(void) {
    ASND_Init();
    music_update(0, 0);
    for (int s = 0; s < SFX_COUNT; s++) {
        gen_sfx(s);
        DCFlushRange(samples[s], defs[s].length * sizeof(s16));
    }
    ASND_Pause(0);
}

static void play_panned_pitched(Sound s, float pan, float pitch) {
    if (pan < -0.65f) pan = -0.65f;
    if (pan > 0.65f) pan = 0.65f;
    if (pitch < 0.70f) pitch = 0.70f;
    if (pitch > 1.50f) pitch = 1.50f;
    int vol = defs[s].volume;
    int left = (int)(vol * (1.0f - pan * 0.55f));
    int right = (int)(vol * (1.0f + pan * 0.55f));
    if (left > 255) left = 255;
    if (right > 255) right = 255;
    int voice = ASND_GetFirstUnusedVoice();
    if (voice >= 0)
        ASND_SetVoice(voice, VOICE_MONO_16BIT, (int)(RATE * pitch), 0, samples[s],
                      defs[s].length * sizeof(s16), left, right, NULL);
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
        s == SFX_POP || s == SFX_HIT || s == SFX_TINK) {
        jitter = 0.96f + (rand() % 81) * 0.001f; /* +/-4% pitch jitter eliminates fatigue */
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
