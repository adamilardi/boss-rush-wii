/* Boss Rush Wii - family co-op boss rush with Wii Remote pointer shooting.
 * main.c: video/input setup, the screen state machine, HUD and menus. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include "game.h"
#include "sound.h"

extern Mtx GXmodelView2D;

static Game G;
static const u32 PLAYER_COLORS[MAX_PLAYERS] = {0x3FA9FFFF, 0xFF4F4FFF, 0x4FE05AFF, 0xFFD030FF};
static volatile int want_exit = 0, want_poweroff = 0;
static float title_idle_t;   /* seconds on the title with no input (attract demo) */
#ifndef AUTOPLAY
static int attract_mode;     /* retail attract demo is running */
#endif

#define FIRE_RATE 0.14f
#define CHARGE_SECS 0.8f
#define CHARGED_RADIUS 42.0f
#define CHARGED_POWER 6

static void on_reset(u32 irq, void *ctx) { (void)irq; (void)ctx; want_exit = 1; }
static void on_power(void) { want_poweroff = 1; }
static void on_wpad_power(s32 chan) { (void)chan; want_poweroff = 1; }

static void configure_video(void) {
    /* Respect the Wii display setting. GRRLIB allocates its framebuffers
     * from the preferred mode before this call. Switch only if they fit. */
    if (VIDEO_HaveComponentCable() && CONF_GetProgressiveScan() == 1 &&
        !(rmode->viTVMode & VI_PROGRESSIVE) && rmode->fbWidth == 640 && rmode->xfbHeight >= 480) {
        static GXRModeObj progressive;
        progressive = VIDEO_GetCurrentTvMode() == VI_PAL ? TVEurgb60Hz480Prog : TVNtsc480Prog;
        progressive.viWidth = rmode->viWidth;
        progressive.viXOrigin = rmode->viXOrigin;
        rmode = &progressive;
        VIDEO_Configure(rmode);
        GX_SetViewport(0,0,rmode->fbWidth,rmode->efbHeight,0,1);
        GX_SetScissor(0,0,rmode->fbWidth,rmode->efbHeight);
        GX_SetDispCopySrc(0,0,rmode->fbWidth,rmode->efbHeight);
        GX_SetDispCopyYScale(GX_GetYScaleFactor(rmode->efbHeight,rmode->xfbHeight));
        GX_SetDispCopyDst(rmode->fbWidth,rmode->xfbHeight);
        GX_SetFieldMode(GX_FALSE,GX_DISABLE);
        VIDEO_Flush();
        VIDEO_WaitVSync();
    }
}

static void set_aspect(int wide) {
    Mtx44 projection;
    view_margin = wide ? SCREEN_W/6.f : 0;
    guOrtho(projection,0,SCREEN_H,-view_margin,SCREEN_W+view_margin,0,1000);
    GX_LoadProjectionMtx(projection,GX_ORTHOGRAPHIC);
}

static void set_view_offset(float x, float y) {
    guMtxIdentity(GXmodelView2D);
    guMtxTransApply(GXmodelView2D, GXmodelView2D, x, y, -100.0f);
    GX_LoadPosMtxImm(GXmodelView2D, GX_PNMTX0);
}

static int first_implemented_from(int idx) {
    for (int i = idx; i < BOSS_COUNT; i++)
        if (BOSS_TABLE[i]->implemented) return i;
    return -1;
}

static void start_boss(Game *g, int idx) {
    g->boss = BOSS_TABLE[idx];
    g->rush_index = idx;
    int n = g->num_players < 1 ? 1 : g->num_players;
    g->boss_hp_max = g->boss_hp = g->boss->base_hp + g->boss->hp_per_extra_player * (n - 1);
    g->boss_dead = 0;
    g->fight_time = 0;
    g->paused = 0;
    g->mega_phase_mask = 0;
    g->team_hp_start = g->team_hp;
    game_clear_systems(g);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        p->damage = p->shots = p->hits = p->saves = 0;
        p->charge = 0;
        p->charge_ready = 0;
        if (p->mega < 1) p->mega = 1; /* every boss starts with a mega shot ready */
        p->mega_beam_t = 0;
    }
    game_banner(g, g->boss->name, 3.0f); /* a boss's init() may replace this */
    game_rumble(g, -1, 0.3f);             /* the boss arrives */
    g->boss->init(g);
    g->state = ST_INTRO;
    g->state_t = 0;
}

static void go_title(Game *g) {
    g->state = ST_TITLE;
    g->state_t = 0;
    g->boss = NULL;
    title_idle_t = 0;
    game_clear_systems(g);
}

static void join(Game *g, int i) {
    Player *p = &g->pl[i];
    if (p->joined) return;
    p->joined = 1;
    p->color = PLAYER_COLORS[i];
    p->x = 120 + i * 130; p->y = 300;
    p->rumble_t = 0.15f;
    p->join_t = 0;
    p->mega = 1;
    sound_play(SFX_JOIN);
    g->num_players++;
}

static void try_start(Game *g) {
    if (g->num_players == 0) return;
    int first = g->select == BOSS_COUNT ? first_implemented_from(0) : g->select;
    if (first < 0 || !BOSS_TABLE[first]->implemented) {
        game_banner(g, "COMING SOON!", 1.5f);
        return;
    }
    g->team_hp = TEAM_HP_MAX;
    g->rush_time = 0;
    g->rush = g->select == BOSS_COUNT; /* only BOSS RUSH chains on to the next boss */
    sound_play(SFX_START);
    start_boss(g, first);
}

#ifndef AUTOPLAY
/* ------------------------------------------------------- attract demo */
/* Leave the title alone for 25 s with nobody joined and two bots play the
 * selected boss behind the title (the AUTOPLAY demo build does the same
 * straight away). Any button press hands control back to a human. */
static float attract_tx[MAX_PLAYERS], attract_ty[MAX_PLAYERS], attract_retarget[MAX_PLAYERS];

static void end_attract(Game *g) {
    attract_mode = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        g->pl[i].joined = 0;
        g->pl[i].mega = 0;
        g->pl[i].charge = 0;
        g->pl[i].mega_beam_t = 0;
    }
    g->num_players = 0;
    go_title(g);
}

static void start_attract(Game *g) {
    attract_mode = 1;
    join(g, 0);
    join(g, 1);
    try_start(g);
    if (g->state == ST_TITLE) end_attract(g); /* nothing started (unimplemented pick) */
}

static void attract_bots(Game *g, float dt) {
    if (g->state == ST_WIN || g->state == ST_GAMEOVER) {
        if (g->state_t > 6) {
            end_attract(g);
            int nx = first_implemented_from(g->select >= BOSS_COUNT ? 0 : g->select + 1);
            if (nx >= 0) g->select = nx; /* rotate to the next boss for the next demo */
        }
        return;
    }
    for (int i = 0; i < 2; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        attract_retarget[i] -= dt;
        float tx, ty;
        if (attract_retarget[i] <= 0) {
            if (g->boss && g->boss->demo_target && g->boss->demo_target(g, i, &tx, &ty)) {
                attract_tx[i] = tx + frand(-10, 10); attract_ty[i] = ty + frand(-10, 10);
            } else { attract_tx[i] = frand(100, 540); attract_ty[i] = frand(150, 400); }
            attract_retarget[i] = 0.25f;
        }
        float dx = attract_tx[i] - p->x, dy = attract_ty[i] - p->y, d = sqrtf(dx * dx + dy * dy);
        float step = 520 * dt;
        if (d > step) { p->x += dx / d * step; p->y += dy / d * step; } else { p->x = attract_tx[i]; p->y = attract_ty[i]; }
        p->ir_valid = 1;
        if (d < 25 && p->fire_cd <= 0 && g->state == ST_FIGHT && (rand() % 3 == 0)) {
            p->fire_cd = FIRE_RATE * 1.6f; p->flash = 0.06f;
            game_resolve_shot(g, i, p->x, p->y, 6, 1);
        }
    }
}
#endif

/* ------------------------------------------------------------ SD records */
/* Best clear time + best rank score per boss, and best BOSS RUSH time,
 * kept in sd:/bossrush/save.txt. All optional: no card, no save cases. */
static const char *save_path = "sd:/bossrush/save.txt";
static int have_sd;
#define MAX_SAVE_BOSSES 8
static int best_time[MAX_SAVE_BOSSES], best_score[MAX_SAVE_BOSSES];
static int rush_time_by_count[MAX_SAVE_BOSSES + 1];

static void save_load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char tag[16];
    while (fscanf(f, "%15s", tag) == 1) {
        int a, b, c;
        if (!strcmp(tag, "boss") && fscanf(f, "%d %d %d", &a, &b, &c) == 3) {
            if (a >= 0 && a < MAX_SAVE_BOSSES) { best_time[a] = b; best_score[a] = c; }
        } else if (!strcmp(tag, "rush") && fscanf(f, "%d", &a) == 1) {
            rush_time_by_count[5] = a; /* The original five-boss course. */
        } else if (!strcmp(tag, "rush_stages") && fscanf(f, "%d %d", &a, &b) == 2) {
            if (a > 0 && a <= MAX_SAVE_BOSSES) rush_time_by_count[a] = b;
        } else break;
    }
    fclose(f);
}

#ifndef AUTOPLAY
static void save_store(void) {
    FILE *f = fopen(save_path, "w");
    if (!f) return;
    for (int i = 0; i < MAX_SAVE_BOSSES; i++)
        if (best_time[i] || best_score[i]) fprintf(f, "boss %d %d %d\n", i, best_time[i], best_score[i]);
    if (rush_time_by_count[5]) fprintf(f, "rush %d\n", rush_time_by_count[5]);
    for (int i = 1; i <= MAX_SAVE_BOSSES; i++)
        if (i != 5 && rush_time_by_count[i]) fprintf(f, "rush_stages %d %d\n", i, rush_time_by_count[i]);
    fclose(f);
}
#endif

#ifndef AUTOPLAY
static void save_record_boss(int idx, int tsec, int score) {
    if (idx < 0 || idx >= MAX_SAVE_BOSSES) return;
    int improved = 0;
    if (!best_time[idx] || tsec < best_time[idx]) { best_time[idx] = tsec; improved = 1; }
    if (score > best_score[idx]) { best_score[idx] = score; improved = 1; }
    if (improved && have_sd) save_store();
}

static void save_record_rush(int tsec) {
    if (BOSS_COUNT > MAX_SAVE_BOSSES) return;
    int *best = &rush_time_by_count[BOSS_COUNT];
    if (!*best || tsec < *best) {
        *best = tsec;
        if (have_sd) save_store();
    }
}

/* team rank score: health kept + half the average accuracy (0..150) */
static int team_score(Game *g) {
    int shots = 0, hits = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined) { shots += g->pl[i].shots; hits += g->pl[i].hits; }
    int acc = shots ? hits * 100 / shots : 0;
    return g->team_hp + acc / 2;
}
#endif

static char rank_letter(int score) {
    return score >= 130 ? 'S' : score >= 110 ? 'A' : score >= 85 ? 'B' : score >= 60 ? 'C' : 'D';
}

static void finish_stage(Game *g) {
    g->rush_time += g->fight_time;
    int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
#ifndef AUTOPLAY
    save_record_boss(g->rush_index, (int)(g->fight_time + 0.5f), team_score(g));
#endif
    if (next < 0) {
#ifndef AUTOPLAY
        if (g->rush) save_record_rush((int)(g->rush_time + 0.5f));
#endif
        g->state = ST_WIN;
        g->state_t = 0;
        return;
    }
    int heal = TEAM_HP_MAX - g->team_hp;
    if (heal > 30) heal = 30;
    g->team_hp += heal;
    start_boss(g, next);
    g->heal_amount = heal;
    g->heal_flash = heal ? 1.6f : 0;
}

/* ------------------------------------------------------------------ input */

typedef struct { u32 down, held, up; int ir_valid; float ir_x, ir_y; int connected; } Pad;

static void read_pads(Pad pads[MAX_PLAYERS]) {
    WPAD_ScanPads();
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *p = &pads[i];
        memset(p, 0, sizeof *p);
        u32 type;
        p->connected = WPAD_Probe(i, &type) == WPAD_ERR_NONE;
        if (!p->connected) continue;
        p->down = WPAD_ButtonsDown(i);
        p->held = WPAD_ButtonsHeld(i);
        p->up = WPAD_ButtonsUp(i);
#ifdef AUTOPLAY
        if (i < 2) { p->connected = 0; continue; } /* bots own P1/P2 in the demo build */
#endif
        WPADData *d = WPAD_Data(i);
        if (d && d->ir.valid) { p->ir_valid = 1; p->ir_x = d->ir.x * (SCREEN_W+2*view_margin)/SCREEN_W - view_margin; p->ir_y = d->ir.y; }
    }
}

#ifdef AUTOPLAY
#ifndef AUTOPLAY_BOSS
#define AUTOPLAY_BOSS 0 /* index into BOSS_TABLE; make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=1" */
#endif
/* Demo build (make AUTOPLAY=1): two bot players join, aim and shoot by
 * themselves. Used to test in an emulator without real Wii Remotes. */
static float bot_tx[MAX_PLAYERS], bot_ty[MAX_PLAYERS], bot_retarget[MAX_PLAYERS];
static void autoplay(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    const int bots = 2;
    if (g->state == ST_TITLE) {
        if (g->state_t > 1.0f && !g->pl[0].joined) join(g, 0);
        if (g->state_t > 1.6f && !g->pl[1].joined) join(g, 1);
        if (g->state_t > 3.5f) { g->select = AUTOPLAY_BOSS; try_start(g); }
        return;
    }
    if ((g->state == ST_WIN || g->state == ST_GAMEOVER) && g->state_t > 6) { go_title(g); return; }
    for (int i = 0; i < bots; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        bot_retarget[i] -= dt;
        float tx, ty;
        if (bot_retarget[i] <= 0) {
            if (g->boss && g->boss->demo_target && g->boss->demo_target(g, i, &tx, &ty)) {
                bot_tx[i] = tx + frand(-10, 10); bot_ty[i] = ty + frand(-10, 10);
            } else { bot_tx[i] = frand(100, 540); bot_ty[i] = frand(150, 400); }
            bot_retarget[i] = 0.25f;
        }
        float dx = bot_tx[i] - p->x, dy = bot_ty[i] - p->y, d = sqrtf(dx * dx + dy * dy);
        float step = 520 * dt;
        if (d > step) { p->x += dx / d * step; p->y += dy / d * step; } else { p->x = bot_tx[i]; p->y = bot_ty[i]; }
        p->ir_valid = 1;
        if (d < 25 && p->fire_cd <= 0 && g->state == ST_FIGHT && (rand() % 3 == 0)) {
            p->fire_cd = FIRE_RATE * 1.6f; p->flash = 0.06f;
            game_resolve_shot(g, i, p->x, p->y, 6, 1);
        }
    }
}
#endif

/* Mega laser (button 1): a limited BFG-style beam. Weak-point hits deal
 * charged-blast damage plus the flat mega bonus (see game_resolve_shot). */
static void fire_mega(Game *g, int i) {
    Player *p = &g->pl[i];
    if (g->state != ST_FIGHT || g->boss_dead) return;
    if (p->mega <= 0) {
        sound_play(SFX_TINK);
        game_popup(g, p->x, p->y - 24, 0xFF8080FF, "NO MEGA SHOT!");
        return;
    }
    if (g->boss->shoot_ready && !g->boss->shoot_ready(g, i)) {
        sound_play(SFX_TINK); /* reloading: don't waste the mega shot */
        game_popup(g, p->x, p->y - 24, 0xFF8080FF, "RELOADING!");
        return;
    }
    p->mega--;
    p->flash = 0.12f;
    p->mega_beam_t = 0.4f;
    p->beam_x = p->x;
    p->beam_y = p->y;
    p->rumble_t = 0.35f;
    game_shake(g, 12);
    game_spark(g, p->x, p->y, 70);
    game_particles(g, p->x, p->y, 30, 0x7FE8FFFF, 340, 6, 0);
    game_resolve_shot(g, i, p->x, p->y, MEGA_RADIUS, MEGA_POWER);
}

static void fire(Game *g, int i, float r, int power) {
    Player *p = &g->pl[i];
    p->flash = 0.07f;
    if (g->state == ST_FIGHT && !g->paused) game_resolve_shot(g, i, p->x, p->y, r, power);
    else game_particles(g, p->x, p->y, power > 1 ? 20 : 6, p->color, power > 1 ? 240 : 120, 4, 0);
}

static void handle_players(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        p->connected = pad->connected;
        if (p->fire_cd > 0) p->fire_cd -= dt;
        if (p->flash > 0) p->flash -= dt;
        if (p->mega_beam_t > 0) p->mega_beam_t -= dt;
        if (p->joined) p->join_t += dt;
        if (!pad->connected) continue;
        if ((g->state == ST_TITLE || g->state == ST_INTRO || g->state == ST_FIGHT) &&
            (pad->down & WPAD_BUTTON_A) && !p->joined) {
            join(g, i); /* drop-in co-op: a late player joins the fight */
            continue;
        }
        if (!p->joined) continue;
        if (pad->ir_valid) {
            p->x = pad->ir_x; p->y = pad->ir_y; p->ir_valid = 1;
        } else {
            p->ir_valid = 0; /* no sensor bar in view: D-pad nudges the crosshair */
            if (g->state != ST_TITLE) {
                if (pad->held & WPAD_BUTTON_LEFT) p->x -= 320 * dt;
                if (pad->held & WPAD_BUTTON_RIGHT) p->x += 320 * dt;
                if (pad->held & WPAD_BUTTON_UP) p->y -= 320 * dt;
                if (pad->held & WPAD_BUTTON_DOWN) p->y += 320 * dt;
            }
        }
        p->x = clampf(p->x, -view_margin, SCREEN_W+view_margin); p->y = clampf(p->y, 0, SCREEN_H);
        if (g->paused) continue;
        /* A: shoot (hold for auto-fire) */
        if ((pad->down & WPAD_BUTTON_A) || ((pad->held & WPAD_BUTTON_A) && p->fire_cd <= 0)) {
            if (p->fire_cd <= 0 || (pad->down & WPAD_BUTTON_A && p->fire_cd < FIRE_RATE * 0.5f)) {
                fire(g, i, 6, 1);
                p->fire_cd = FIRE_RATE;
            }
        }
        /* B: hold to charge, release for a big blast */
        if (pad->held & WPAD_BUTTON_B) {
            p->charge = clampf(p->charge + dt / CHARGE_SECS, 0, 1);
            if (p->charge >= 1 && !p->charge_ready) {
                p->charge_ready = 1; /* full charge: ding + a little burst */
                sound_play(SFX_MENU);
                game_particles(g, p->x, p->y, 8, p->color, 160, 4, 0);
            }
        } else if (pad->up & WPAD_BUTTON_B || p->charge > 0) {
            if (p->charge >= 1) {
                fire(g, i, CHARGED_RADIUS, CHARGED_POWER);
                p->rumble_t = 0.12f;
                game_shake(g, 4);
            }
            p->charge = 0;
            p->charge_ready = 0;
        }
        /* 1: mega laser (limited shots, see fire_mega) */
        if (pad->down & WPAD_BUTTON_1) fire_mega(g, i);
    }
}

static void update_rumble(Game *g, float dt) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (p->rumble_t > 0) {
            p->rumble_t -= dt;
            if (p->connected) WPAD_Rumble(i, p->rumble_t > 0);
        }
    }
}

/* ------------------------------------------------------------------ update */

/* Title boss-select: backdrop preview per boss + a short pop when it changes. */
#define SELECT_ANIM_SECS 0.28f
static float select_anim;
static int title_bg_for(int sel) {
    /* Rail/park reuse a painted arena backdrop; BOSS RUSH opens on the Kraken. */
    if (sel == 1) return ART_BG_MEGAJAW;
    if (sel == 4) return ART_BG_PARK_MEADOW; /* the park tour starts at Meadow Lake */
    if (sel == 2) return ART_BG_GRINDZ;
    return ART_BG_KRAKEN;
}

/* Hit-stop: the fight holds still for a few frames. Crosshairs keep moving and
 * A presses are remembered (fired on the first live frame), but every gameplay
 * timer - attacks, projectiles, cooldowns, charge - is paused, so a freeze
 * never eats reaction time or hands out free damage. */
static int buffered_a[MAX_PLAYERS];
static float pause_arm_t; /* pause-menu restart confirm window */
static void update_frozen(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    g->hitstop -= dt;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        if (!pad->connected || !p->joined) continue;
        if (pad->down & WPAD_BUTTON_A) buffered_a[i] = 1;
        if (pad->ir_valid) { p->x = clampf(pad->ir_x, -view_margin, SCREEN_W+view_margin); p->y = clampf(pad->ir_y, 0, SCREEN_H); p->ir_valid = 1; }
    }
    g->shake *= powf(0.02f, dt);
}

static void update(Game *g, Pad pads[MAX_PLAYERS], float dt) {
#ifndef AUTOPLAY
    if (attract_mode) /* any human button press takes over from the demo */
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (pads[i].down) { end_attract(g); break; }
#endif
    if (g->hitstop > 0 && !g->paused && g->state != ST_TITLE) { update_frozen(g, pads, dt); return; }
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (buffered_a[i]) { pads[i].down |= WPAD_BUTTON_A; buffered_a[i] = 0; }
    g->time += dt;
    g->state_t += dt;
    handle_players(g, pads, dt);
#ifdef AUTOPLAY
    autoplay(g, pads, dt);
#endif
#ifndef AUTOPLAY
    if (attract_mode) attract_bots(g, dt);
#endif
    u32 anydown = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) if (g->pl[i].joined || g->state == ST_TITLE) anydown |= pads[i].down;

    switch (g->state) {
    case ST_TITLE:
#ifndef AUTOPLAY
        if (!attract_mode) {
            if (anydown) title_idle_t = 0;
            else title_idle_t += dt;
            if (title_idle_t > 25.0f && g->num_players == 0) start_attract(g);
        }
#endif
        if (select_anim > 0) select_anim -= dt;
        if (g->select == BOSS_COUNT || (BOSS_TABLE[g->select] != &BOSS_BAKERY && BOSS_TABLE[g->select] != &BOSS_DELI))
            art_load_bg(title_bg_for(g->select)); /* backdrop previews the chosen boss */
        if (anydown & WPAD_BUTTON_2) set_aspect(view_margin == 0);
        if (anydown & WPAD_BUTTON_LEFT) {
            g->select = (g->select + BOSS_COUNT) % (BOSS_COUNT + 1);
            select_anim = SELECT_ANIM_SECS;
            sound_play(SFX_MENU);
        }
        if (anydown & WPAD_BUTTON_RIGHT) {
            g->select = (g->select + 1) % (BOSS_COUNT + 1);
            select_anim = SELECT_ANIM_SECS;
            sound_play(SFX_MENU);
        }
        if ((anydown & WPAD_BUTTON_PLUS) && g->state_t > 0.3f) try_start(g);
        break;
    case ST_INTRO:
        g->boss->update(g, dt);
        if (g->state_t > 3.0f) { g->state = ST_FIGHT; g->state_t = 0; }
        break;
    case ST_FIGHT:
        if (anydown & WPAD_BUTTON_MINUS) {
            g->paused = !g->paused;
            pause_arm_t = 0;
            sound_play(SFX_PAUSE);
        }
        if (g->paused) {
            if (pause_arm_t > 0) pause_arm_t -= dt;
            if (anydown & WPAD_BUTTON_2) { /* calm mode: less flash, shake and hit-stop */
                g->calm_mode = !g->calm_mode;
                sound_play(SFX_MENU);
            } else if (anydown & WPAD_BUTTON_PLUS) {
                g->paused = 0;
                pause_arm_t = 0;
                go_title(g);
            } else if (anydown & WPAD_BUTTON_A) {
                if (pause_arm_t <= 0) {
                    pause_arm_t = 3.0f; /* first press arms, second press restarts */
                    sound_play(SFX_MENU);
                } else {
                    g->paused = 0;
                    pause_arm_t = 0;
                    g->team_hp = g->team_hp_start;
                    sound_play(SFX_START);
                    start_boss(g, g->rush_index);
                }
            }
            return;
        }
        g->fight_time += dt;
        g->boss->update(g, dt);
        if (!g->boss_dead) { /* phase changes refill the mega laser (+1 each) */
            float frac = boss_hp_frac(g);
            int award = !(g->mega_phase_mask & 1) && frac <= 0.6f ? 1
                      : !(g->mega_phase_mask & 2) && frac <= 0.25f ? 2 : 0;
            if (award) {
                g->mega_phase_mask |= award;
                for (int i = 0; i < MAX_PLAYERS; i++) {
                    Player *p = &g->pl[i];
                    if (p->joined && p->mega < MEGA_MAX) {
                        p->mega++;
                        game_popup(g, p->x, p->y - 30, 0x7FE8FFFF, "+ MEGA!");
                    }
                }
            }
        }
        if (g->boss_dead) {
            g->state = ST_DEFEAT; g->state_t = 0;
            for (int i = 0; i < MAX_PROJ; i++) g->proj[i].active = 0;
            game_banner(g, "BOSS DEFEATED!", 3.0f);
        } else if (g->team_hp <= 0 || g->stage_failed) {
            g->state = ST_GAMEOVER; g->state_t = 0;
        }
        break;
    case ST_DEFEAT:
        g->boss->update(g, dt);
        if (rand() % 4 == 0)
            game_particles(g, frand(180, 460), frand(120, 340), 14, rand() % 2 ? 0xFFB040FF : 0xFFFFA0FF, 260, 7, 100);
        if (g->state_t > 3.5f) finish_stage(g);
        break;
    case ST_WIN: {
        static const u32 CONF_COLORS[4] = {0xFFD030FF, 0x50E0FFFF, 0xFF60A0FF, 0x60FF70FF};
        g->boss->update(g, dt);
        if (rand() % 3 == 0) /* gentle confetti behind the results panel */
            game_particles(g, frand(40, 600), frand(60, 320), 10, CONF_COLORS[rand() % 4], 200, 5, 120);
        if ((anydown & (WPAD_BUTTON_A | WPAD_BUTTON_PLUS)) && g->state_t > 1.0f) go_title(g);
        break;
    }
    case ST_GAMEOVER:
        g->boss->update(g, dt);
        if ((anydown & WPAD_BUTTON_A) && g->state_t > 1.0f) { g->team_hp = TEAM_HP_MAX; sound_play(SFX_START); start_boss(g, g->rush_index); }
        else if ((anydown & WPAD_BUTTON_PLUS) && g->state_t > 1.0f) go_title(g);
        break;
    }
    game_update_systems(g, dt);
}

/* ------------------------------------------------------------------ draw */

static void draw_crosshair(Game *g, int i) {
    Player *p = &g->pl[i];
    if (!p->joined) return;
    float a = p->ir_valid ? 1.0f : 0.45f;
    u32 c = col_alpha(p->color, a);
    float x = p->x, y = p->y;
    if (p->flash > 0) {
        thick_line(80 + i * 160, SCREEN_H + 10, x, y, 4, col_alpha(p->color, 0.5f));
        disc(x, y, 18, col_alpha(WHITE, 0.6f));
    }
    if (p->mega_beam_t > 0) { /* mega laser beam, locked to the impact point */
        float u = clampf(p->mega_beam_t / 0.4f, 0, 1);
        float mx = 80 + i * 160, my = SCREEN_H + 10;
        thick_line(mx, my, p->beam_x, p->beam_y, 26 * u + 6, col_alpha(p->color, 0.35f * u));
        thick_line(mx, my, p->beam_x, p->beam_y, 13 * u + 3, col_alpha(0x7FE8FFFF, 0.8f * u));
        thick_line(mx, my, p->beam_x, p->beam_y, 4, col_alpha(WHITE, u));
        glow(p->beam_x, p->beam_y, 44 * u + 12, col_alpha(0x7FE8FFFF, 0.7f * u));
        disc(p->beam_x, p->beam_y, 20 * u + 5, col_alpha(WHITE, u));
        ring(p->beam_x, p->beam_y, MEGA_RADIUS * (1.2f - 0.2f * u), col_alpha(0x7FE8FFFF, 0.5f * u), 3);
    }
    ring(x, y, 17, col_alpha(BLACK, a * 0.7f), 5);
    ring(x, y, 16, c, 3);
    thick_line(x - 26, y, x - 9, y, 3, c);
    thick_line(x + 9, y, x + 26, y, 3, c);
    thick_line(x, y - 26, x, y - 9, 3, c);
    thick_line(x, y + 9, x, y + 26, 3, c);
    disc(x, y, 2.5f, c);
    if (p->charge > 0) {
        u32 cc2 = p->charge >= 1 && !g->calm_mode && sinf(g->time * 30) > 0 ? WHITE : c;
        arc_ring(x, y, 31, p->charge, cc2, 5);
    }
    text(x + 14, y + 12, 0.55f, c, "P%d", i + 1);
    if (!p->ir_valid) text(x + 14, y + 28, 0.45f, c, "POINT AT TV");
}

/* HP bars ease down: the lost chunk lingers in a light color, then drains */
static float shown_boss = 1, shown_team = 1;
static void draw_hud(Game *g) {
    /* boss bar */
    float f = boss_hp_frac(g);
    float tf = g->team_hp / (float)TEAM_HP_MAX;
    if (g->state == ST_INTRO) { shown_boss = f; shown_team = tf; }
    shown_boss = f > shown_boss ? f : lerpf(shown_boss, f, 0.06f);
    shown_team = tf > shown_team ? tf : lerpf(shown_team, tf, 0.05f);
    text(20, 8, 0.7f, WHITE, "%s", g->boss->name);
    u32 bc = f > 0.6f ? 0xC040C0FF : (f > 0.25f ? 0xE06030FF : 0xFF2020FF);
    bar(20, 34, 600, 14, shown_boss, 0xFFE8B0FF, 0x300818FF);
    if (f > 0) { rect(20, 34, 600 * f, 14, g->boss_hit_flash > 0 ? WHITE : bc); rect(20, 34, 600 * f, 14 / 3.0f, col_alpha(WHITE, 0.25f)); }
    rect(20 + 600 * 0.6f, 32, 2, 18, 0xFFFFFFA0);
    rect(20 + 600 * 0.25f, 32, 2, 18, 0xFFFFFFA0);
    text(20 + 600 * 0.6f - 13, 52, 0.35f, 0xFFFFFFA0, "60%");
    text(20 + 600 * 0.25f - 13, 52, 0.35f, 0xFFFFFFA0, "25%");
    /* team HP */
    u32 tc = tf > 0.5f ? 0x50E060FF : (tf > 0.25f ? 0xF0C030FF : 0xFF3030FF);
    text(20, 446, 0.6f, WHITE, "TEAM");
    bar(82, 452, 200, 14, shown_team, 0xFF8080FF, 0x202020FF);
    if (tf > 0.001f) { rect(82, 452, 200 * tf, 14, tc); rect(82, 452, 200 * tf, 14 / 3.0f, col_alpha(WHITE, 0.25f)); }
    if (g->heal_flash > 0) { /* BOSS RUSH heal between bosses */
        float a = clampf(g->heal_flash, 0, 1);
        rect_outline(78, 448, 208, 22, col_alpha(0x60FF80FF, a * (0.6f + 0.4f * sinf(g->time * 18))), 3);
        text(150, 420 - (1.6f - g->heal_flash) * 20, 0.7f, col_alpha(0x60FF80FF, a), "+%d HP", g->heal_amount);
    }
    text(290, 446, 0.6f, WHITE, "%d", g->team_hp);
    text(338, 452, 0.45f, 0xC0C0C0FF, "DMG");
    int k = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!g->pl[i].joined) continue;
        text(370 + k * 68, 446, 0.6f, g->pl[i].color, "%d", g->pl[i].damage);
        for (int m = 0; m < MEGA_MAX; m++) /* mega-laser pips under the damage number */
            disc(376 + k * 68 + m * 13, 472, 4, m < g->pl[i].mega ? 0x7FE8FFFF : 0x404040FF);
        k++;
    }
    if (g->team_flash > 0) {
        rect(-view_margin, 0, SCREEN_W+2*view_margin, SCREEN_H, col_alpha(0xFF0000FF, g->team_flash * (g->calm_mode ? 0.4f : 1.2f)));
    }
    if (tf <= 0.30f && g->state == ST_FIGHT) {
        /* low team HP: a pulsing red edge closes in (stronger the lower it gets) */
        float pulse = g->calm_mode ? 0.85f : 0.5f + 0.5f * sinf(g->time * 6);
        float a = 0.10f + 0.12f * pulse + (0.30f - tf) / 0.30f * 0.30f;
        for (int b = 0; b < 3; b++) {
            u32 c = col_alpha(0xE01828FF, a * (1.0f - b * 0.33f));
            float o = b * 12, th = 12, w = SCREEN_W + 2 * view_margin;
            rect(-view_margin + o, o, w - 2 * o, th, c);
            rect(-view_margin + o, SCREEN_H - o - th, w - 2 * o, th, c);
            rect(-view_margin + o, o, th, SCREEN_H - 2 * o, c);
            rect(SCREEN_W + view_margin - o - th, o, th, SCREEN_H - 2 * o, c);
        }
    }
}

static void draw_banner(Game *g) {
    if (g->banner_t <= 0) return;
    float a = clampf(g->banner_t * 2, 0, 1);
    rect(0, 180, SCREEN_W, 64, col_alpha(0x00000090, a));
    float z = fminf(1.8f, 596.0f / fmaxf(text_width(g->banner, 1), 1));
    text_c(320, 212 - 16 * z, z, col_alpha(0xFFE040FF, a), "%s", g->banner);
}

static void draw_title_bg(Game *g) {
    if (g->select < BOSS_COUNT && BOSS_TABLE[g->select] == &BOSS_BAKERY) {
        bakery_draw_room();
        rect(-view_margin, 0, SCREEN_W + 2 * view_margin, SCREEN_H, 0x18102460);
        return;
    }
    if (g->select < BOSS_COUNT && BOSS_TABLE[g->select] == &BOSS_DELI) {
        deli_draw_preview();
        rect(-view_margin, 0, SCREEN_W + 2 * view_margin, SCREEN_H, 0x10182458);
        return;
    }
    art_bg(title_bg_for(g->select), g->time, 0xD8D8E8FF);
}

static void draw_mem_debug(void) {
#ifdef AUTOPLAY
    /* frames presented per real second, refreshed once a second */
    static u64 fps_last;
    static int fps_frames, fps_shown;
    fps_frames++;
    u64 now = gettime();
    if (!fps_last) fps_last = now;
    u32 elapsed_ms = ticks_to_millisecs(now - fps_last);
    if (elapsed_ms >= 1000) {
        fps_shown = (int)((u64)fps_frames * 1000 / elapsed_ms);
        fps_frames = 0;
        fps_last = now;
    }
    text(8, 4, 0.45f, 0xFF8080FF, "DEMO %d%s %s  FPS %d  TEX %.1fMB  FREE %.1fM / %.1fM",
         rmode->xfbHeight, (rmode->viTVMode & VI_PROGRESSIVE) ? "p" : "i", view_margin ? "16:9" : "4:3", fps_shown, art_tex_bytes() / 1048576.0f,
         SYS_GetArena1Size() / 1048576.0f, SYS_GetArena2Size() / 1048576.0f);
#endif
}

static void draw_title(Game *g) {
    draw_title_bg(g);
    float bob = sinf(g->time * 2) * 4;
    spr(SPR_LOGO, 320, 80 + bob, 196 + 4 * sinf(g->time * 3), 1, 0.03f * sinf(g->time * 1.3f), WHITE);
    text_c(320, 156, 0.7f, WHITE, "FAMILY CO-OP  -  WII REMOTE SHOOTER");

    /* boss select */
    const char *name, *tag;
    int ok;
    int best_rush = BOSS_COUNT <= MAX_SAVE_BOSSES ? rush_time_by_count[BOSS_COUNT] : 0;
    if (g->select == BOSS_COUNT) {
        name = "BOSS RUSH"; tag = "Fight every boss in a row"; ok = first_implemented_from(0) >= 0;
    } else {
        name = BOSS_TABLE[g->select]->name; tag = BOSS_TABLE[g->select]->tagline; ok = BOSS_TABLE[g->select]->implemented;
    }
    float su = select_anim > 0 ? clampf(select_anim / SELECT_ANIM_SECS, 0, 1) : 0;
    float pop = su * su * 6.0f; /* panel + name pop, settling as select_anim decays */
    float pulse = 0.5f + 0.5f * sinf(g->time * 6);
    rect(70 - pop, 178 - pop, 500 + 2 * pop, 96 + 2 * pop, 0x000000A0);
    rect_outline(70 - pop, 178 - pop, 500 + 2 * pop, 96 + 2 * pop, ok ? 0xFFE040FF : 0x808080FF, 3);
    text(84, 208, 1.2f + 0.15f * pulse, col_alpha(WHITE, 0.75f + 0.25f * pulse), "<");
    text(536, 208, 1.2f + 0.15f * pulse, col_alpha(WHITE, 0.75f + 0.25f * pulse), ">");
    float nz = 460.0f / (strlen(name) * 20.0f);
    float name_z = (nz > 1.2f ? 1.2f : nz) * (1.0f + 0.3f * su * su);
    text_c(320, 188, name_z, ok ? WHITE : 0x909090FF, "%s", name);
    text_c(320, 228, 0.6f, ok ? 0xBFE6FFFF : 0x909090FF, "%s", tag);
    if (!ok) text_c(320, 250, 0.6f, 0xFF9040FF, "COMING SOON");
    else if (g->select == BOSS_COUNT && best_rush)
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST RUSH %d:%02d", best_rush / 60, best_rush % 60);
    else if (g->select < BOSS_COUNT && g->select < MAX_SAVE_BOSSES &&
             BOSS_TABLE[g->select] == &BOSS_BAKERY && best_score[g->select])
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST RANK %c", rank_letter(best_score[g->select]));
    else if (g->select < BOSS_COUNT && g->select < MAX_SAVE_BOSSES && best_time[g->select])
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST %d:%02d   RANK %c", best_time[g->select] / 60, best_time[g->select] % 60, rank_letter(best_score[g->select]));
    else text_c(320, 250, 0.55f, 0xA0A0A0FF, "D-PAD CHOOSES STARTING STAGE");

    /* player slots */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        float x = 26 + i * 150, y = 300;
        Player *p = &g->pl[i];
        float jp = p->joined ? clampf(1.0f - p->join_t * 3.0f, 0, 1) : 0;
        float grow = jp * jp * 7.0f; /* slot pops out on join, then settles */
        rect(x - grow, y - grow, 138 + 2 * grow, 70 + 2 * grow,
             p->joined ? col_alpha(PLAYER_COLORS[i], 0.35f + 0.3f * jp) : 0x00000080);
        rect_outline(x - grow, y - grow, 138 + 2 * grow, 70 + 2 * grow, PLAYER_COLORS[i], 3);
        text_c(x + 69, y + 6, 0.9f, PLAYER_COLORS[i], "P%d", i + 1);
        if (p->joined) {
            float a = p->join_t < 1.2f ? 0.6f + 0.4f * pulse : 1.0f;
            text_c(x + 69, y + 40, 0.65f, col_alpha(WHITE, a), "READY!");
        } else text_c(x + 69, y + 40, 0.55f, 0xD0D0D0FF, "PRESS A");
    }
    if (g->num_players > 0) {
        text_c(320, 392, 1.0f + 0.06f * pulse, col_alpha(0xFFE040FF, 0.8f + 0.2f * pulse), "PRESS + TO START");
    } else text_c(320, 392, 0.8f, WHITE, "EVERYONE: PRESS A TO JOIN");
    text_c(320, 422, .5f, WHITE, "2  ASPECT  %s", view_margin ? "16:9" : "4:3");
    text_c(320, 440, 0.5f, 0xC0C0C0FF, "A SHOOT   HOLD B CHARGE   1 MEGA LASER   - PAUSE   HOME QUIT");
    text_c(320, 458, 0.45f, 0x9AB8C8FF, "POP SHOTS OUT OF THE AIR   HEADSHOTS KO FAST   SPARE THE CIVILIANS");
    draw_mem_debug();
}

static void draw_results(Game *g, int won) {
    float in = clampf(g->state_t / 0.5f, 0, 1); /* panel slides up + fades in */
    float oy = (1 - in) * (1 - in) * -24;
    float fa = in;
    rect(60, 90 + oy, 520, 300, col_alpha(0x000000C0, fa));
    rect_outline(60, 90 + oy, 520, 300, col_alpha(won ? 0xFFE040FF : 0xFF4040FF, fa), 4);
    if (won) {
        float subz = 0.7f;
        int need = (int)strlen(g->boss->name) + 24; /* " DEFEATED IN m:ss" */
        if (need * 20 * subz > 440) subz = 440.0f / (need * 20);
        text_c(320, 100 + oy, 1.8f, col_alpha(0xFFE040FF, fa), "VICTORY!");
        text_c(320, 160 + oy, subz, col_alpha(WHITE, fa), "%s DEFEATED IN %d:%02d", g->boss->name, (int)g->fight_time / 60, (int)g->fight_time % 60);
    } else {
        float subz = 0.7f;
        int need = (int)strlen(g->boss->name) + 16; /* "THE ... WINS THIS TIME" */
        if (need * 20 * subz > 440) subz = 440.0f / (need * 20);
        text_c(320, 100 + oy, 1.8f, col_alpha(0xFF5050FF, fa), "GAME OVER");
        text_c(320, 160 + oy, subz, col_alpha(WHITE, fa), "THE %s WINS THIS TIME", g->boss->name);
    }
    int mvp = -1, best = -1, total_dmg = 0, tot_shots = 0, tot_hits = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!g->pl[i].joined) continue;
        if (g->pl[i].damage > best) { best = g->pl[i].damage; mvp = i; }
        total_dmg += g->pl[i].damage;
        tot_shots += g->pl[i].shots;
        tot_hits += g->pl[i].hits;
    }
    int avg_acc = tot_shots ? tot_hits * 100 / tot_shots : 0;
    text(90, 196 + oy, 0.6f, col_alpha(0xC0C0C0FF, fa), "PLAYER  DAMAGE  ACCURACY  SAVES");
    int row = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        int acc = p->shots ? p->hits * 100 / p->shots : 0;
        text(90, 222 + row * 26 + oy, 0.75f, col_alpha(p->color, fa), "P%d   %6d   %5d%%  %5d %s", i + 1, p->damage, acc, p->saves,
             (won && i == mvp && g->num_players > 1) ? "MVP" : "");
        row++;
    }
    (void)row;
    int score = g->team_hp + avg_acc / 2; /* team rank score, 0..150 */
    char rank = rank_letter(score);
    u32 rc = score >= 130 ? 0xFFD030FF : score >= 110 ? 0x60FF70FF : score >= 85 ? 0x50C8FFFF : score >= 60 ? 0xFFA030FF : 0xFF6060FF;
    if (won)
        text_c(320, 330 + oy, 0.55f, col_alpha(0xC0C0C0FF, fa), "TEAM DAMAGE %d    AVG ACCURACY %d%%    RANK %c", total_dmg, avg_acc, rank);
    else
        text_c(320, 330 + oy, 0.6f, col_alpha(0xC0C0C0FF, fa), "TEAM DAMAGE %d    AVG ACCURACY %d%%", total_dmg, avg_acc);
    if (won && g->state_t > 0.7f) {
        /* team rank popping in at the panel corner (label lives in the totals line) */
        float rp = clampf((g->state_t - 0.7f) / 0.4f, 0, 1);
        float rz = 2.0f * (1.0f + 0.45f * (1 - rp) * (1 - rp));
        text_c(522, 100 + oy, rz, col_alpha(rc, fa), "%c", rank);
    }
    if (g->state_t > 1.0f) {
        float pulse = 0.5f + 0.5f * sinf(g->time * 5);
        u32 pc = col_alpha(0xFFE040FF, 0.75f + 0.25f * pulse);
        if (won) {
            text_c(320, 356 + oy, 0.75f, pc, "PRESS A FOR TITLE");
        } else text_c(320, 356 + oy, 0.75f, pc, "A: TRY AGAIN    +: TITLE");
    }
}

#ifdef INPUT_DEBUG
static u32 dbg_held[MAX_PLAYERS];
#endif
static void draw(Game *g) {
#ifdef INPUT_DEBUG
    for (int i = 0; i < MAX_PLAYERS; i++) dbg_held[i] = WPAD_ButtonsHeld(i);
#endif
    if (g->state == ST_TITLE) {
        set_view_offset(0, 0);
        draw_title(g);
        game_draw_particles(g);
        draw_banner(g);
        for (int i = 0; i < MAX_PLAYERS; i++) draw_crosshair(g, i);
#ifdef INPUT_DEBUG
        text(8, 24, 0.5f, WHITE, "HELD %04X %04X %04X %04X", dbg_held[0], dbg_held[1], dbg_held[2], dbg_held[3]);
#endif
        return;
    }
    float sx = g->shake > 0 ? frand(-g->shake, g->shake) : 0, sy = g->shake > 0 ? frand(-g->shake, g->shake) : 0;
    set_view_offset(sx, sy);
    g->boss->draw_back(g);
    g->boss->draw_boss(g);
    g->boss->draw_front(g);
    game_draw_projectiles(g);
    game_draw_particles(g);
    set_view_offset(0, 0);
    game_draw_splats(g);
    draw_hud(g);
    draw_banner(g);
    if (g->state == ST_INTRO && g->boss->tagline) {
        float a = clampf(g->state_t * 2, 0, 1) * clampf((3.0f - g->state_t) * 2, 0, 1);
        text_c(320, 422, 0.65f, col_alpha(0xFFE040FF, a * 0.95f), "%s", g->boss->tagline);
    }
#ifndef AUTOPLAY
    if (attract_mode)
        text_c(320, 106, 0.6f, col_alpha(0xFFE040FF, 0.6f + 0.4f * sinf(g->time * 4)), "DEMO - PRESS ANY BUTTON TO PLAY");
#endif
    if (g->state == ST_DEFEAT) {
        int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
        if (next >= 0)
            text_c(320, 253, 0.72f, WHITE, "UP NEXT: %s", BOSS_TABLE[next]->name);
    }
    if (g->state == ST_WIN) draw_results(g, 1);
    if (g->state == ST_GAMEOVER) draw_results(g, 0);
    if (g->paused) {
        rect(-view_margin, 0, SCREEN_W+2*view_margin, SCREEN_H, 0x00000080);
        rect(120, 178, 400, 168, 0x000000C8);
        rect_outline(120, 178, 400, 168, 0xFFE040FF, 3);
        text_c(320, 190, 1.6f, WHITE, "PAUSED");
        text_c(320, 252, 0.62f, WHITE, "PRESS - TO RESUME    + FOR TITLE");
        if (pause_arm_t > 0)
            text_c(320, 274, 0.62f, col_alpha(0xFF6060FF, 0.6f + 0.4f * sinf(g->time * 10)), "PRESS A AGAIN TO RESTART THIS BOSS!");
        else
            text_c(320, 274, 0.62f, WHITE, "A: RESTART THIS BOSS");
        text_c(320, 296, 0.62f, WHITE, "2: CALM MODE %s (LESS FLASH + SHAKE)", g->calm_mode ? "ON" : "OFF");
        text_c(320, 318, 0.62f, 0xC0C0C0FF, "HOME TO QUIT");
    }
    for (int i = 0; i < MAX_PLAYERS; i++) draw_crosshair(g, i);
    draw_mem_debug();
}

int main(int argc, char **argv) {
    GRRLIB_Init();
    configure_video();
    set_aspect(CONF_GetAspectRatio() == CONF_ASPECT_16_9);
    sound_init();
    gfx_init();
    art_init();
    have_sd = fatInitDefault(); /* SD/USB for best-time records; game runs fine without */
    if (have_sd) save_load();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_ALL, SCREEN_W, SCREEN_H);
    SYS_SetResetCallback(on_reset);
    SYS_SetPowerCallback(on_power);
    WPAD_SetPowerButtonCallback(on_wpad_power);
    srand(gettime());

    memset(&G, 0, sizeof G);
    G.team_hp = TEAM_HP_MAX;
    if (argc > 1 && strcmp(argv[1], "pizza-panic") == 0) {
        for (int i = 0; i < BOSS_COUNT; i++)
            if (BOSS_TABLE[i] == &BOSS_BAKERY) { G.select = i; break; }
    } else if (argc > 1 && (strcmp(argv[1], "bagel-invasion") == 0 || strcmp(argv[1], "forest-hills") == 0)) {
        for (int i = 0; i < BOSS_COUNT; i++)
            if (BOSS_TABLE[i] == &BOSS_DELI) { G.select = i; break; }
    }
    go_title(&G);

    float dt = (VIDEO_GetCurrentTvMode() == VI_PAL) ? 1.0f / 50.0f : 1.0f / 60.0f;
    Pad pads[MAX_PLAYERS];
    while (!want_exit && !want_poweroff) {
        read_pads(pads);
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (pads[i].down & WPAD_BUTTON_HOME) want_exit = 1;
        if (want_exit || want_poweroff) break;
        update(&G, pads, dt);
        update_rumble(&G, dt);
        music_update(G.state == ST_TITLE ? 0 : G.rush_index + 1, G.paused);
        draw(&G);
        /* GRRLIB font draws can re-enable the vertical filter. Set it at
         * the actual EFB-to-display copy, after the last texture draw. */
        GX_SetCopyFilter(rmode->aa,rmode->sample_pattern,GX_FALSE,rmode->vfilter);
        GRRLIB_Render();
    }
    for (int i = 0; i < MAX_PLAYERS; i++) WPAD_Rumble(i, 0);
    sound_end();
    GRRLIB_Exit();
    if (want_poweroff) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    exit(0); /* back to the Homebrew Channel */
    return 0;
}
