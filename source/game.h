#ifndef GAME_H
#define GAME_H
#include <gccore.h>
#include "gfx.h"
#include "art.h"

#define MAX_PLAYERS 4
#define MAX_PROJ 48
#define MAX_PARTS 300
#define MAX_POPUPS 32
#define MAX_SPLATS 8
#define MAX_SPARKS 20
#define TEAM_HP_MAX 100
#define MEGA_MAX 2          /* mega-laser shots a player can carry */
#define MEGA_RADIUS 100.0f  /* blast radius of the mega laser (vs 42 charged) */
#define MEGA_POWER 6        /* shot power, same scale as a charged blast */
#define MEGA_BONUS_DMG 40   /* flat bonus damage when a mega shot hits a weak point */

typedef struct Game Game;
typedef struct Proj Proj;

/* ---------------------------------------------------------------------------
 * Boss interface. Every boss is one BossDef in its own boss_*.c file, listed
 * in BOSS_TABLE (bosses.c). The core game owns players, shots, enemy
 * projectiles, particles, team HP and the boss HP bar; a boss only animates
 * itself, spawns attacks through the game_* helpers below, and answers
 * "did this shot hit you?".
 * ------------------------------------------------------------------------- */
typedef struct BossDef {
    const char *name;          /* shown on boss-select and HP bar, UPPERCASE */
    const char *tagline;       /* one-liner on boss-select */
    int implemented;           /* 0 = shown as COMING SOON */
    int base_hp;               /* HP with 1 player */
    int hp_per_extra_player;   /* added per extra player */
    void (*init)(Game *g);                 /* reset state at fight start */
    void (*update)(Game *g, float dt);     /* also called while g->boss_dead */
    void (*draw_back)(Game *g);            /* arena background */
    void (*draw_boss)(Game *g);            /* boss body (behind front layer) */
    void (*draw_front)(Game *g);           /* foreground layer + limbs in front */
    /* A shot landed at (x,y) with blast radius r and power p (1 = normal,
     * charged shots are bigger). Return HIT_* so the game can show feedback.
     * Damage the boss with game_damage_boss(). */
    int (*shoot)(Game *g, int player, float x, float y, float r, int power);
    /* Optional: a point worth shooting (used by demo/attract autoplay).
     * Return 0 if nothing is targetable right now. */
    int (*demo_target)(Game *g, int which, float *x, float *y);
    int rail; /* the starting pistols use magazines on rail stages */
    int (*interact)(Game *g,int player,float x,float y,int pressed);
    int (*pickup)(Game *g,int player,float x,float y);
    /* Optional: custom look for projectiles with kind > 0 (thrown boards...). */
    void (*draw_proj)(Game *g, const Proj *p);
} BossDef;

/* Side targets take the shot's power without the mega laser's boss bonus.
 * HIT_FLOOR_WEAK gives gold crit crosshair feedback without bypassing boss HP floors. */
enum { HIT_NONE = 0, HIT_WEAK = 1, HIT_ARMOR = 2, HIT_SIDE_TARGET = 3, HIT_FLOOR_WEAK = 4, HIT_MEGA = 5 };

extern const BossDef *const BOSS_TABLE[];
extern const int BOSS_COUNT;
extern const BossDef BOSS_MEGA_ROBOT;
extern const BossDef BOSS_BAKERY;
void bakery_draw_room(void);
void bakery_draw_preview(float t);
extern const BossDef BOSS_DELI;
void deli_draw_preview(float t);
extern const BossDef BOSS_PRODUCE;
void produce_draw_preview(float t);
void rail_draw_title_preview(Game *g);

/* Difficulty levels (DIFF_NORMAL == 0 so zero-init keeps normal balance). */
enum { DIFF_NORMAL = 0, DIFF_FAMILY = 1, DIFF_ARCADE = 2 };

typedef enum { W_DUAL, W_RIFLE, W_SHOTGUN, W_GRENADE, W_PLASMA, W_MINIGUN, W_MEGA, W_COUNT } Weapon;
typedef struct {
    Weapon selected, fired;
    int rounds[W_COUNT], gold_mag[W_COUNT], reload_fumbled[W_COUNT];
    int hand, grenade_power, drum_step;
    float reload[W_COUNT], heat, spin, switch_t, plasma, recoil;
    float aim_x, aim_y, grenade_t, grenade_x, grenade_y, blast;
    int overheated, fired_gold;
    struct { float age,offset; int side; } shells[5];
    int shell;
} Arsenal;

typedef struct {
    int joined;
    int connected, bot, manual_aim, suppress_a;
    float disconnected_t;
    u32 color;
    float x, y;          /* crosshair position */
    int ir_valid;
    int ir_had_pos;      /* for velocity-adaptive IR jitter smoothing */
    float fire_cd, hit_marker;
    int hit_kind;        /* HIT_WEAK / HIT_SIDE_TARGET / HIT_ARMOR / HIT_MEGA */
    float weapon_tag_t;  /* brief weapon-name tag near crosshair after switching */
    Arsenal guns;
    float charge;        /* 0..1 while holding B */
    int charge_ready;      /* latched when charge first hits 1 (ding + burst) */
    int mega;              /* mega-laser shots carried (button 1, limited) */
    float mega_beam_t;     /* >0 while the mega beam effect is showing */
    float beam_x, beam_y;  /* locked impact point of the last mega shot */
    float join_t;          /* seconds since joining (title-slot pop) */
    float flash;         /* muzzle flash timer */
    float rumble_t;
    u16 rumble_mask;     /* 60Hz PWM patterned rumble bitmask */
    float rumble_step;
    int ducking;         /* personal Time Crisis cover (dodges player-targeted shots) */
    float duck_anim;     /* 0..1 smoothed cover drop for first-person gun & HUD */
    float offscreen_t;   /* seconds pointed off-screen (arcade off-screen reload) */
    float shake_cd;      /* debounce for Wii Remote wrist-flick reload */
    int damage;          /* damage dealt this fight */
    int shots, hits;
    int saves;           /* projectiles shot down */
    int score, rush_score;
    int headshots, disarms, rescues, props_broken;
    int rush_damage, rush_shots, rush_hits, rush_saves; /* cumulative BOSS RUSH totals */
    int streak;          /* consecutive hits/saves without missing */
    float streak_t;      /* time left to show/keep streak alive */
} Player;

/* Enemy projectile flying "toward the camera": z goes 0 -> 1, and at 1 it
 * hits the team unless shot down first. */
struct Proj {
    int active;
    float sx, sy, tx, ty;   /* screen start and impact point */
    float z, dz;            /* progress and speed (per second) */
    float arc;              /* upward arc in pixels */
    float r;                /* radius at z = 1 */
    int hp, dmg;
    u32 color;
    float x, y, cur_r;      /* derived each frame */
    float spin;
    u32 splat;              /* color of the splat when it lands (0 = ink) */
    int kind;               /* 0 = default blob; >0 = boss-drawn (BossDef.draw_proj) */
    int target_pl;          /* -1 = global; 0..3 = aimed at specific player (Buddy Save / Duck) */
};

enum { PK_DISC = 0, PK_STREAK, PK_DROP, PK_STAR };  /* particle looks */
typedef struct {
    float x, y, vx, vy, life, max_life, size, grav;
    u32 color;
    int kind;
} Particle;

typedef struct {
    float x, y, t;
    u32 color;
    char msg[40];
} Popup;

typedef struct {
    float x, y, r, t;
    u32 color;              /* 0 = default dark ink */
} Splat;

typedef struct { float x, y, t, size, ang, life; int id; } Spark;  /* short-lived effect sprite (hit spark, splash) */

typedef enum { ST_TITLE, ST_INTRO, ST_FIGHT, ST_DEFEAT, ST_WIN, ST_GAMEOVER } State;

struct Game {
    State state;
    float state_t;
    float time;            /* global animation clock */
    Player pl[MAX_PLAYERS];
    int num_players;

    int select;            /* boss-select index; == BOSS_COUNT means BOSS RUSH */
    int rush;              /* 1 when this run chains bosses (BOSS RUSH only) */
    int rush_index;
    const BossDef *boss;
    int boss_hp, boss_hp_max;
    int boss_dead;
    int stage_failed;      /* encounter ended before meeting its objective */
    float boss_hit_flash;
    float fight_time;

    int team_hp;
    int team_hp_max;     /* scales by difficulty (0 treated as TEAM_HP_MAX) */
    int team_hp_start;     /* team HP when the current boss started (pause restart) */
    int difficulty;        /* DIFF_NORMAL / DIFF_FAMILY / DIFF_ARCADE */
    int calm_mode;         /* reduced flash/shake/hit-stop (pause toggle, button 2) */
    int safe_area;         /* extra overscan padding for CRT / older TVs */
    int new_record;        /* set on win when beating a saved best time or rank */
    float rush_time;       /* accumulated fight time across a BOSS RUSH run */
    float fade_t;          /* 0..1 black fade-in transition between screens/stages */
    float team_flash, shake;
    int paused;
    float hitstop;         /* > 0: the fight is frozen for a few frames (impact) */
    float hitstop_cd;      /* min gap between freezes */
    float warn_cd, hit_cd; /* sound-effect throttles (danger alarm, hit tick) */
    float last_hit_x, last_hit_y;
    int last_hit_player;   /* co-op CROSSFIRE tracking */
    float last_hit_t;
    float crossfire_cd;
    int heal_amount;
    float heal_flash;      /* BOSS RUSH heal-up between bosses */
    int mega_phase_mask;   /* bits: 1 = +mega at 60% HP paid, 2 = +mega at 25% paid */
    int trigger_damage; /* per-trigger stage damage budget */
    int score, rush_score; /* arcade score (scaled by team chain) */
    int chain;             /* decaying team combo chain */
    float chain_t;
    float overdrive;       /* 0..100 shared team overdrive gauge */
    float overdrive_t;     /* >0 during 6s Team Overdrive surge */
    int emblems_mask;      /* Corona Park hidden Golden Unisphere emblems collected */

    Proj proj[MAX_PROJ];
    Particle parts[MAX_PARTS];
    Popup pops[MAX_POPUPS];
    Splat splats[MAX_SPLATS];
    Spark sparks[MAX_SPARKS];

    char banner[48];       /* big centered message (phase changes etc.) */
    float banner_t;
};

/* Helpers bosses may call */
float frand(float a, float b);
int diff_team_hp(int d);
float diff_boss_hp_scale(int d);
int diff_rush_heal(int d);
void game_award_mega(Game *g);
float clampf(float v, float a, float b);
float lerpf(float a, float b, float t);
float boss_hp_frac(Game *g);
int game_team_hp_max(const Game *g);
void game_damage_boss(Game *g, int player, int amount, float x, float y);
void game_damage_team(Game *g, int amount, float x, float y);
Proj *game_spawn_proj(Game *g, float sx, float sy, float tx, float ty, float dz,
                      float arc, float r, int hp, int dmg, u32 color);
void game_particles(Game *g, float x, float y, int n, u32 color, float speed, float size, float grav);
void game_popup(Game *g, float x, float y, u32 color, const char *msg);
void game_banner(Game *g, const char *msg, float secs);
void game_warn(Game *g); /* danger-telegraph alarm, throttled to 0.5 s */
void game_shake(Game *g, float amount);
void game_spark(Game *g, float x, float y, float size);  /* hit-spark sprite */
void game_fx(Game *g, int sprite, float x, float y, float size, float life);  /* one-shot effect sprite */
/* particles with a look: PK_STREAK motion-stretched, PK_DROP water drops, PK_STAR spark stars */
void game_particles_k(Game *g, float x, float y, int n, u32 color, float speed, float size, float grav, int kind);
/* upward spray (water/dust): n drops in a fan around straight up */
void game_spray(Game *g, float x, float y, int n, u32 color, float speed, float spread, int kind);
/* Freeze the whole fight for `secs` (hit-stop). Every gameplay timer stops with
 * it, so no attack gets shorter; capped, and at most one freeze per 0.3 s. */
void game_hitstop(Game *g, float secs);
void game_rumble(Game *g, int player, float secs);   /* player < 0: everyone */
void game_rumble_pattern(Game *g, int player, u16 mask);
void game_add_score(Game *g, int player, int pts, float x, float y, const char *tag);
void game_add_overdrive(Game *g, float amount);
void game_buddy_save(Game *g, int saver, int saved, float x, float y);
/* nearest joined crosshair to a point (for eyes that track players) */
int game_nearest_player(Game *g, float x, float y, float *px, float *py);


/* Core-only (used by main.c) */
void game_shotgun(Game *g,int player,float x,float y,int gold);
void game_resolve_shot(Game *g, int player, float x, float y, float r, int power);
void game_update_systems(Game *g, float dt);
void game_clear_systems(Game *g);
void game_draw_projectiles(Game *g);
void game_draw_particles(Game *g);
void game_draw_splats(Game *g);

#endif
