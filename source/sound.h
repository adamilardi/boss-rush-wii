#pragma once

typedef enum {
    SFX_SHOT, SFX_CHARGE, SFX_DAMAGE, SFX_BREACH, SFX_BITE, SFX_GEYSER,
    SFX_POP,      /* incoming projectile popped */
    SFX_HIT,      /* weak-point hit tick */
    SFX_TINK,     /* armour hit */
    SFX_BLOCK,    /* attack blocked / cannon down / bail */
    SFX_WARN,     /* danger telegraph alarm (see game_warn) */
    SFX_ROAR,     /* phase change */
    SFX_SLAM,     /* big impact landing */
    SFX_RELOAD,   /* magazine empty click-clack */
    SFX_ERROR,    /* civilian shot buzz */
    SFX_MENU,     /* boss-select tick / charge-ready ding */
    SFX_JOIN,     /* player joined on the title screen */
    SFX_START,    /* fight-start fanfare sting */
    SFX_PAUSE,    /* pause on/off blip */
    SFX_MEGA,     /* mega laser fire: beam zap + boom */
    SFX_VICTORY,  /* victory fanfare sting */
    SFX_GAMEOVER, /* game over descending cadence */
    SFX_CROSSFIRE,/* co-op crossfire bonus chime */
    SFX_RIFLE, SFX_SCATTER, SFX_LAUNCH, SFX_BLAST, SFX_PLASMA, SFX_SPIN, SFX_VENT,
    SFX_HEADSHOT, SFX_DISARM, SFX_RESCUE, SFX_ACTIVE_RELOAD, SFX_SHIELD_BREAK,
    SFX_EXPLODE, SFX_CHAIN_UP, SFX_OVERDRIVE,
    SFX_COUNT
} Sound;
void sound_init(void);
void sound_play(Sound sound);
void sound_play_at(Sound sound, float x);
void sound_play_pitched(Sound sound, float x, float pitch);
void sound_end(void);
void music_update(int stage, int paused);
