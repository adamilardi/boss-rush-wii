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
#include "weapons.h"
#include "park_world.h"

extern const BossDef BOSS_PARK;

extern Mtx GXmodelView2D;

static Game G;
static const u32 PLAYER_COLORS[MAX_PLAYERS] = {0x3FA9FFFF, 0xFF4F4FFF, 0x4FE05AFF, 0xFFD030FF};
static volatile int want_exit = 0, want_poweroff = 0;
static float title_idle_t;   /* seconds on the title with no input (attract demo) */
static int intro_cue;        /* 0=boss title, 1=READY..., 2=GO! */
#ifndef AUTOPLAY
static int attract_mode;     /* retail attract demo is running */
#endif

#define CHARGE_SECS 0.8f

static int diff_team_hp(int d) {
    return d == DIFF_FAMILY ? 140 : d == DIFF_ARCADE ? 80 : TEAM_HP_MAX;
}
static float diff_boss_hp_scale(int d) {
    return d == DIFF_FAMILY ? 0.85f : d == DIFF_ARCADE ? 1.15f : 1.0f;
}
static int diff_rush_heal(int d) {
    return d == DIFF_FAMILY ? 45 : d == DIFF_ARCADE ? 20 : 30;
}
static const char *diff_name(int d) {
    return d == DIFF_FAMILY ? "FAMILY" : d == DIFF_ARCADE ? "ARCADE" : "NORMAL";
}
static u32 diff_color(int d) {
    return d == DIFF_FAMILY ? 0x60FF90FF : d == DIFF_ARCADE ? 0xFF7050FF : 0x7FE8FFFF;
}
static void cycle_difficulty(Game *g, int dir) {
    /* Cycle order: FAMILY -> NORMAL -> ARCADE */
    static const int order[3] = {DIFF_FAMILY, DIFF_NORMAL, DIFF_ARCADE};
    int cur = g->difficulty == DIFF_FAMILY ? 0 : g->difficulty == DIFF_ARCADE ? 2 : 1;
    g->difficulty = order[(cur + 3 + dir) % 3];
    sound_play(SFX_MENU);
}

static int pt_in(float x, float y, float rx, float ry, float rw, float rh) {
    return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

static int any_hover(const Game *g, float rx, float ry, float rw, float rh) {
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined && g->pl[i].ir_valid && pt_in(g->pl[i].x, g->pl[i].y, rx, ry, rw, rh)) return 1;
    return 0;
}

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
    int raw_hp = g->boss->base_hp + g->boss->hp_per_extra_player * (n - 1);
    g->boss_hp_max = g->boss_hp = (int)(raw_hp * diff_boss_hp_scale(g->difficulty) + 0.5f);
    g->boss_dead = 0;
    g->fight_time = 0;
    g->paused = 0;
    g->mega_phase_mask = 0;
    g->score = 0;
    g->overdrive = 0;
    g->team_hp_start = g->team_hp;
    g->fade_t = 1.0f;
    intro_cue = 0;
    Weapon keep_w[MAX_PLAYERS];
    for (int i = 0; i < MAX_PLAYERS; i++) keep_w[i] = g->pl[i].guns.selected;
    game_clear_systems(g);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (g->rush && p->joined && keep_w[i] < W_COUNT) p->guns.selected = keep_w[i];
        p->damage = p->shots = p->hits = p->saves = 0;
        p->score = p->headshots = p->disarms = p->rescues = p->props_broken = 0;
        p->charge = 0;
        p->charge_ready = 0;
        if (p->mega < 1) p->mega = 1; /* every boss starts with a mega shot ready */
        p->mega_beam_t = p->flash = p->hit_marker = p->fire_cd = 0;
    }
    game_banner(g, g->boss->name, 2.2f); /* a boss's init() may replace this */
    game_rumble(g, -1, 0.3f);             /* the boss arrives */
    g->boss->init(g);
    g->state = ST_INTRO;
    g->state_t = 0;
}

static void go_title(Game *g) {
    g->state = ST_TITLE;
    g->state_t = 0;
    g->boss = NULL;
    g->fade_t = 0.8f;
    title_idle_t = 0;
    game_clear_systems(g);
}

static void join(Game *g, int i) {
    Player *p = &g->pl[i];
    if (p->joined) return;
    p->joined = 1;
    p->color = PLAYER_COLORS[i];
    if (!p->ir_valid) { p->x = 120 + i * 130; p->y = 300; }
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
    g->team_hp_max = g->team_hp = diff_team_hp(g->difficulty);
    g->rush_time = 0;
    g->rush_score = 0;
    g->new_record = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        g->pl[i].rush_damage = g->pl[i].rush_shots = g->pl[i].rush_hits = g->pl[i].rush_saves = 0;
        g->pl[i].rush_score = 0;
    }
    g->rush = g->select == BOSS_COUNT; /* only BOSS RUSH chains on to the next boss */
    sound_play(SFX_START);
    start_boss(g, first);
}

static void demo_weapon(Game *g,int i,float dt,int on_target) {
    if (g->state!=ST_FIGHT || g->paused) return;
    /* Stagger the loadouts so all seven weapons appear in a short demo. */
    int step=(int)(g->fight_time/4);
    if (g->fight_time-step*4 < dt) {
        int target=(step+i*2)%W_COUNT;
        int delta=target-(int)g->pl[i].guns.selected;
        if (delta) weapons_cycle(g,i,delta);
    }
    weapons_bot(g,i,dt,on_target);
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
        demo_weapon(g,i,dt,d<25);
    }
}
#endif

/* ------------------------------------------------------------ SD records */
/* Best clear time + best rank score per boss, and best BOSS RUSH time,
 * kept in sd:/bossrush/save.txt. All optional: no card, no save cases. */
static const char *save_path = "sd:/bossrush/save.txt";
static int have_sd;
#define MAX_SAVE_BOSSES 8
static int best_time[MAX_SAVE_BOSSES], best_score[MAX_SAVE_BOSSES], best_points[MAX_SAVE_BOSSES];
static int rush_time_by_count[MAX_SAVE_BOSSES + 1];
static int saved_emblems_mask;

static void save_load(void) {
    FILE *f = fopen(save_path, "r");
    if (!f) return;
    char tag[16];
    while (fscanf(f, "%15s", tag) == 1) {
        int a, b, c;
        if (!strcmp(tag, "boss") && fscanf(f, "%d %d %d", &a, &b, &c) == 3) {
            if (a >= 0 && a < MAX_SAVE_BOSSES) { best_time[a] = b; best_score[a] = c; }
        } else if (!strcmp(tag, "score") && fscanf(f, "%d %d", &a, &b) == 2) {
            if (a >= 0 && a < MAX_SAVE_BOSSES) best_points[a] = b;
        } else if (!strcmp(tag, "emblems") && fscanf(f, "%d", &a) == 1) {
            saved_emblems_mask = a;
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
    for (int i = 0; i < MAX_SAVE_BOSSES; i++)
        if (best_points[i]) fprintf(f, "score %d %d\n", i, best_points[i]);
    if (saved_emblems_mask) fprintf(f, "emblems %d\n", saved_emblems_mask);
    if (rush_time_by_count[5]) fprintf(f, "rush %d\n", rush_time_by_count[5]);
    for (int i = 1; i <= MAX_SAVE_BOSSES; i++)
        if (i != 5 && rush_time_by_count[i]) fprintf(f, "rush_stages %d %d\n", i, rush_time_by_count[i]);
    fclose(f);
}
#endif

#ifndef AUTOPLAY
static int save_record_boss(int idx, int tsec, int score, int pts, int emblems) {
    if (idx < 0 || idx >= MAX_SAVE_BOSSES) return 0;
    int improved = 0;
    if (!best_time[idx] || tsec < best_time[idx]) { best_time[idx] = tsec; improved = 1; }
    if (score > best_score[idx]) { best_score[idx] = score; improved = 1; }
    if (pts > best_points[idx]) { best_points[idx] = pts; improved = 1; }
    if ((saved_emblems_mask | emblems) != saved_emblems_mask) { saved_emblems_mask |= emblems; improved = 1; }
    if (improved && have_sd) save_store();
    return improved;
}

static int save_record_rush(int tsec) {
    if (BOSS_COUNT > MAX_SAVE_BOSSES) return 0;
    int *best = &rush_time_by_count[BOSS_COUNT];
    if (!*best || tsec < *best) {
        *best = tsec;
        if (have_sd) save_store();
        return 1;
    }
    return 0;
}

/* team rank score: health kept (normalized to 100) + half the average accuracy (0..150) */
static int team_score(Game *g) {
    int shots = 0, hits = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined) { shots += g->pl[i].shots; hits += g->pl[i].hits; }
    int acc = shots ? hits * 100 / shots : 0;
    int hp_pct = g->team_hp * 100 / game_team_hp_max(g);
    return hp_pct + acc / 2;
}
#endif

static char rank_letter(int score) {
    return score >= 130 ? 'S' : score >= 110 ? 'A' : score >= 85 ? 'B' : score >= 60 ? 'C' : 'D';
}

static void finish_stage(Game *g) {
    g->rush_time += g->fight_time;
    g->rush_score += g->score;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        p->rush_damage += p->damage;
        p->rush_shots += p->shots;
        p->rush_hits += p->hits;
        p->rush_saves += p->saves;
        p->rush_score += p->score;
    }
    int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
#ifndef AUTOPLAY
    int rec_boss = save_record_boss(g->rush_index, (int)(g->fight_time + 0.5f), team_score(g), g->score, g->emblems_mask);
    if (!g->rush && rec_boss) g->new_record = 1;
#endif
    if (next < 0) {
#ifndef AUTOPLAY
        if (g->rush && save_record_rush((int)(g->rush_time + 0.5f))) g->new_record = 1;
#endif
        g->state = ST_WIN;
        g->state_t = 0;
        sound_play(SFX_VICTORY);
        return;
    }
    int cap = game_team_hp_max(g);
    int heal = cap - g->team_hp;
    int max_heal = diff_rush_heal(g->difficulty);
    if (heal > max_heal) heal = max_heal;
    if (heal < 0) heal = 0;
    g->team_hp += heal;
    if (heal > 0) sound_play(SFX_CROSSFIRE);
    start_boss(g, next);
    g->heal_amount = heal;
    g->heal_flash = heal ? 2.6f : 0;
}

/* ------------------------------------------------------------------ input */

typedef struct { u32 down, held, up; int ir_valid; float ir_x, ir_y, accel_mag; int connected; } Pad;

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
        if (d) {
            if (d->ir.valid) { p->ir_valid = 1; p->ir_x = d->ir.x * (SCREEN_W+2*view_margin)/SCREEN_W - view_margin; p->ir_y = d->ir.y; }
            float gx = d->gforce.x, gy = d->gforce.y, gz = d->gforce.z;
            p->accel_mag = sqrtf(gx * gx + gy * gy + gz * gz);
        }
    }
}

#ifdef AUTOPLAY
#ifndef AUTOPLAY_BOSS
#define AUTOPLAY_BOSS 0 /* index into BOSS_TABLE; make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=1" */
#endif
/* Demo build (make AUTOPLAY=1): two bot players join, aim and shoot by
 * themselves. Used to test in an emulator without real Wii Remotes. */
static float bot_tx[MAX_PLAYERS], bot_ty[MAX_PLAYERS], bot_retarget[MAX_PLAYERS];
#ifndef AUTOPLAY_PLAYERS
#define AUTOPLAY_PLAYERS 2
#endif
static void autoplay(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    const int bots = AUTOPLAY_PLAYERS;
    _Static_assert(AUTOPLAY_PLAYERS>=1 && AUTOPLAY_PLAYERS<=MAX_PLAYERS,"Invalid bot count");
    if (g->state == ST_TITLE) {
        g->select=AUTOPLAY_BOSS;
        for (int i=0;i<bots;i++)
            if (g->state_t>1+.6f*i && !g->pl[i].joined) join(g,i);
        if (g->state_t>3.5f) try_start(g);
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
        demo_weapon(g,i,dt,d<25);
    }
}
#endif

static void smooth_ir(Player *p, float ix, float iy) {
    if (!p->ir_had_pos) {
        p->x = ix; p->y = iy; p->ir_had_pos = 1;
        return;
    }
    float dx = ix - p->x, dy = iy - p->y;
    float d = sqrtf(dx * dx + dy * dy);
    /* Velocity-adaptive EMA: damp fine hand tremor while snapping fast flicks. */
    float alpha = clampf(0.32f + (d - 6.0f) * 0.025f, 0.32f, 1.0f);
    p->x += dx * alpha;
    p->y += dy * alpha;
}

static void handle_players(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        p->connected = pad->connected;
        if (pad->connected && pad->ir_valid) {
            smooth_ir(p, pad->ir_x, pad->ir_y);
            p->x = clampf(p->x, -view_margin, SCREEN_W + view_margin);
            p->y = clampf(p->y, 0, SCREEN_H);
            p->ir_valid = 1;
            p->offscreen_t = 0;
        } else if (pad->connected) {
            p->ir_valid = 0;
            p->ir_had_pos = 0;
            p->offscreen_t += dt;
        }
        if (g->paused) continue;
        if (p->fire_cd > 0) p->fire_cd -= dt;
        if (p->flash > 0) p->flash -= dt;
        if (p->mega_beam_t > 0) p->mega_beam_t -= dt;
        if (p->shake_cd > 0) p->shake_cd -= dt;
        if (p->joined) p->join_t += dt;
        if (!pad->connected) { p->ducking = 0; continue; }
        if ((g->state == ST_TITLE || g->state == ST_INTRO || g->state == ST_FIGHT) &&
            (pad->down & WPAD_BUTTON_A) && !p->joined) {
            join(g, i); /* drop-in co-op: a late player joins the fight */
            pad->down &= ~WPAD_BUTTON_A; /* consume join press so it doesn't click a title button */
            continue;
        }
        if (!p->joined) continue;
        if (!pad->ir_valid) {
            /* no sensor bar in view: D-pad nudges the crosshair */
            if (g->state != ST_TITLE) {
                if (pad->held & WPAD_BUTTON_LEFT) p->x -= 320 * dt;
                if (pad->held & WPAD_BUTTON_RIGHT) p->x += 320 * dt;
                if (pad->held & WPAD_BUTTON_UP) p->y -= 320 * dt;
                if (pad->held & WPAD_BUTTON_DOWN) p->y += 320 * dt;
            }
        }
        p->x = clampf(p->x, -view_margin, SCREEN_W+view_margin); p->y = clampf(p->y, 0, SCREEN_H);
        if (g->state!=ST_FIGHT && g->state!=ST_INTRO) { p->ducking = 0; continue; }
        if (pad->ir_valid && (pad->down & WPAD_BUTTON_LEFT)) weapons_cycle(g,i,-1);
        else if (pad->ir_valid && (pad->down & WPAD_BUTTON_RIGHT)) weapons_cycle(g,i,1);
        else if (pad->down & WPAD_BUTTON_2) weapons_cycle(g,i,1);
        if (g->state!=ST_FIGHT) { p->ducking = 0; continue; }
        Weapon w=p->guns.selected;
        /* Time Crisis personal duck (hold D-pad Down while pointing): 2x reload & dodges targeted hits */
        p->ducking = (pad->ir_valid && (pad->held & WPAD_BUTTON_DOWN)) ? 1 : 0;
        /* Wii Remote wrist flick / D-pad Down tap / off-screen tap triggers manual or Active Reload */
        int flick = (pad->accel_mag > 2.15f && p->shake_cd <= 0);
        if (flick) p->shake_cd = 0.35f;
        int offscreen_click = (!pad->ir_valid && p->offscreen_t > 0.12f && (pad->down & WPAD_BUTTON_A));
        int down_tap = (pad->ir_valid && (pad->down & WPAD_BUTTON_DOWN));
        if (p->guns.reload[w] > 0 && (flick || down_tap || (pad->down & WPAD_BUTTON_A))) {
            weapons_try_active_reload(g, i);
            pad->down &= ~WPAD_BUTTON_A;
        } else if (flick || down_tap || offscreen_click) {
            if (weapons_start_reload(g, i) && offscreen_click) pad->down &= ~WPAD_BUTTON_A;
        }
        int press=pad->down & WPAD_BUTTON_A;
        int firing=press || (pad->held & WPAD_BUTTON_A);
        if (!firing || p->ducking) p->guns.plasma=0;
        if (pad->down & WPAD_BUTTON_1) weapons_fire(g,i,LASER);
        else if (!p->ducking && firing && p->fire_cd<=0 && (w!=W_MEGA || press)) {
            if (w==W_PLASMA && p->guns.reload[w]<=0)
                p->guns.plasma=clampf(p->guns.plasma+dt/.25f,0,1);
            weapons_fire(g,i,PRIMARY);
        }
        /* B: hold to charge, release for a big blast */
        if (pad->held & WPAD_BUTTON_B) {
            p->charge = clampf(p->charge + dt / CHARGE_SECS, 0, 1);
            if (p->charge >= 1 && !p->charge_ready) {
                p->charge_ready = 1; /* full charge: ding + rumble tick + burst */
                sound_play_at(SFX_MENU, p->x);
                game_rumble(g, i, 0.06f);
                game_particles(g, p->x, p->y, 8, p->color, 160, 4, 0);
            }
        } else if (pad->up & WPAD_BUTTON_B || p->charge > 0) {
            if (p->charge>=1) weapons_fire(g,i,CHARGED);
            p->charge = 0;
            p->charge_ready = 0;
        }
    }
}

static void update_rumble(Game *g, float dt) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        int on = 0;
        if (p->rumble_t > 0) {
            p->rumble_t -= dt;
            if (p->rumble_t > 0) on = 1;
        }
        if (p->rumble_mask) {
            if (p->rumble_mask & 1u) on = 1;
            p->rumble_step += dt;
            while (p->rumble_step >= (1.0f / 60.0f) && p->rumble_mask) {
                p->rumble_step -= (1.0f / 60.0f);
                p->rumble_mask >>= 1;
            }
        }
        if (p->connected) WPAD_Rumble(i, on);
    }
}

/* ------------------------------------------------------------------ update */

/* Title boss-select: backdrop preview per boss + a short pop when it changes. */
#define SELECT_ANIM_SECS 0.28f
static float select_anim;
static int title_bg_for(int sel) {
    /* BOSS RUSH opens on the Kraken. */
    if (sel == 1) return ART_BG_MEGAJAW;
    if (sel == 2) return ART_BG_GRINDZ;
    return ART_BG_KRAKEN;
}

/* Hit-stop: the fight holds still for a few frames. Crosshairs keep moving and
 * trigger and switch presses are remembered for the next live frame. Every gameplay
 * timer - attacks, projectiles, cooldowns, charge - is paused, so a freeze
 * never eats reaction time or hands out free damage. */
static u32 buffered_buttons[MAX_PLAYERS];
static float pause_arm_t; /* pause-menu restart confirm window */
static void update_frozen(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    g->hitstop -= dt;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        if (!pad->connected || !p->joined) continue;
        u32 mask=WPAD_BUTTON_A|WPAD_BUTTON_1|WPAD_BUTTON_2;
        if (pad->ir_valid) mask|=WPAD_BUTTON_LEFT|WPAD_BUTTON_RIGHT;
        if (g->state==ST_FIGHT) buffered_buttons[i]|=pad->down & mask;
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
        if (buffered_buttons[i]) {
            if (g->state==ST_FIGHT) pads[i].down|=buffered_buttons[i];
            buffered_buttons[i]=0;
        }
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
        if (anydown & WPAD_BUTTON_2) { set_aspect(view_margin == 0); sound_play(SFX_MENU); }
        if (anydown & (WPAD_BUTTON_UP | WPAD_BUTTON_B)) cycle_difficulty(g, 1);
        if (anydown & WPAD_BUTTON_DOWN) cycle_difficulty(g, -1);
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
        /* Point-and-click title UI for joined Wii Remotes */
        for (int i = 0; i < MAX_PLAYERS; i++) {
            Player *p = &g->pl[i];
            if (!p->joined || !p->ir_valid || !(pads[i].down & WPAD_BUTTON_A)) continue;
            float px = p->x, py = p->y;
            if (pt_in(px, py, 60, 180, 62, 100)) {
                g->select = (g->select + BOSS_COUNT) % (BOSS_COUNT + 1);
                select_anim = SELECT_ANIM_SECS;
                sound_play(SFX_MENU);
            } else if (pt_in(px, py, 518, 180, 62, 100)) {
                g->select = (g->select + 1) % (BOSS_COUNT + 1);
                select_anim = SELECT_ANIM_SECS;
                sound_play(SFX_MENU);
            } else if (pt_in(px, py, 200, 266, 240, 22)) {
                for (int k = 0; k <= BOSS_COUNT; k++) {
                    float sx = 320 + (k - BOSS_COUNT * 0.5f) * 22;
                    if (fabsf(px - sx) <= 10) {
                        g->select = k;
                        select_anim = SELECT_ANIM_SECS;
                        sound_play(SFX_MENU);
                        break;
                    }
                }
            } else if (pt_in(px, py, 148, 386, 344, 34) && g->state_t > 0.3f) {
                try_start(g);
                break;
            } else if (pt_in(px, py, 502, 386, 114, 34)) {
                cycle_difficulty(g, 1);
            } else if (pt_in(px, py, 24, 386, 114, 34)) {
                set_aspect(view_margin == 0);
                sound_play(SFX_MENU);
            }
        }
        if ((anydown & WPAD_BUTTON_PLUS) && g->state_t > 0.3f) try_start(g);
        break;
    case ST_INTRO:
        g->boss->update(g, dt);
        if (intro_cue == 0 && g->state_t >= 2.05f) {
            intro_cue = 1;
            game_banner(g, "READY...", 0.65f);
            sound_play(SFX_MENU);
        } else if (intro_cue == 1 && g->state_t >= 2.65f) {
            intro_cue = 2;
            game_banner(g, "GO!", 0.55f);
            sound_play(SFX_START);
        }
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
            /* Point-and-click buttons in the pause overlay */
            int clicked = 0;
            for (int i = 0; i < MAX_PLAYERS; i++) {
                Player *p = &g->pl[i];
                if (!p->joined || !p->ir_valid || !(pads[i].down & WPAD_BUTTON_A)) continue;
                float px = p->x, py = p->y;
                if (pt_in(px, py, 144, 214, 168, 28)) {
                    g->paused = 0; pause_arm_t = 0; sound_play(SFX_PAUSE); clicked = 1; break;
                } else if (pt_in(px, py, 328, 214, 168, 28)) {
                    g->paused = 0; pause_arm_t = 0; go_title(g); clicked = 1; break;
                } else if (pt_in(px, py, 144, 248, 352, 28)) {
                    if (pause_arm_t <= 0) { pause_arm_t = 3.0f; sound_play(SFX_MENU); }
                    else {
                        g->paused = 0; pause_arm_t = 0; g->team_hp = g->team_hp_start;
                        sound_play(SFX_START); start_boss(g, g->rush_index);
                    }
                    clicked = 1; break;
                } else if (pt_in(px, py, 144, 282, 352, 28)) {
                    g->calm_mode = !g->calm_mode; sound_play(SFX_MENU); clicked = 1; break;
                } else if (pt_in(px, py, 144, 316, 352, 28)) {
                    g->safe_area = !g->safe_area; sound_play(SFX_MENU); clicked = 1; break;
                }
            }
            if (clicked) return;
            if (anydown & WPAD_BUTTON_2) { /* calm mode: less flash, shake and hit-stop */
                g->calm_mode = !g->calm_mode;
                sound_play(SFX_MENU);
            } else if (anydown & WPAD_BUTTON_1) {
                g->safe_area = !g->safe_area;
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
            sound_play(SFX_SLAM);
            game_banner(g, "BOSS DEFEATED!", 3.0f);
        } else if (g->team_hp <= 0 || g->stage_failed) {
            g->state = ST_GAMEOVER; g->state_t = 0;
            sound_play(SFX_GAMEOVER);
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
        if (g->state_t > 1.0f) {
            for (int i = 0; i < MAX_PLAYERS; i++) {
                Player *p = &g->pl[i];
                if (!p->joined || !p->ir_valid || !(pads[i].down & WPAD_BUTTON_A)) continue;
                if (pt_in(p->x, p->y, 332, 352, 224, 30)) { go_title(g); goto done_gameover; }
                if (pt_in(p->x, p->y, 84, 352, 224, 30)) {
                    g->team_hp = game_team_hp_max(g);
                    sound_play(SFX_START);
                    start_boss(g, g->rush_index);
                    goto done_gameover;
                }
            }
            if (anydown & WPAD_BUTTON_A) { g->team_hp = game_team_hp_max(g); sound_play(SFX_START); start_boss(g, g->rush_index); }
            else if (anydown & WPAD_BUTTON_PLUS) go_title(g);
        }
    done_gameover:
        break;
    }
    game_update_systems(g, dt);
}

/* ------------------------------------------------------------------ draw */

static void draw_crosshair(Game *g, int i) {
    Player *p = &g->pl[i];
    if (!p->joined) return;
    float a = p->ir_valid ? 1.0f : 0.72f;
    u32 c = col_alpha(p->color, a);
    float x = p->x, y = p->y;
    if (p->flash > 0) {
        ring(x,y,20,col_alpha(WHITE,g->calm_mode?.25f:.7f),2);
    }
    float radius=14+clampf(p->flash*42,0,4);
    /* Distinct 4P reticle geometry so players never lose their cursor in co-op chaos */
    if (i == 0) {
        ring(x,y,radius+1,col_alpha(BLACK,a*.82f),5);
        ring(x,y,radius,c,3);
    } else if (i == 1) {
        for (int dx=-1;dx<=1;dx+=2) for (int dy=-1;dy<=1;dy+=2) {
            thick_line(x+dx*radius,y+dy*radius,x+dx*(radius-7),y+dy*radius,4,0x020916C0);
            thick_line(x+dx*radius,y+dy*radius,x+dx*radius,y+dy*(radius-7),4,0x020916C0);
            thick_line(x+dx*radius,y+dy*radius,x+dx*(radius-7),y+dy*radius,2.5f,c);
            thick_line(x+dx*radius,y+dy*radius,x+dx*radius,y+dy*(radius-7),2.5f,c);
        }
    } else if (i == 2) {
        ring(x,y,radius,col_alpha(c,0.55f),2);
        for (int k=0;k<3;k++) {
            float ang=-1.5708f+k*2.0944f;
            float ax=x+cosf(ang)*(radius+5), ay=y+sinf(ang)*(radius+5);
            thick_line(ax,ay,x+cosf(ang)*(radius-4),y+sinf(ang)*(radius-4),3.5f,c);
        }
    } else {
        thick_line(x,y-radius-2,x+radius+2,y,3,c);
        thick_line(x+radius+2,y,x,y+radius+2,3,c);
        thick_line(x,y+radius+2,x-radius-2,y,3,c);
        thick_line(x-radius-2,y,x,y-radius-2,3,c);
    }
    u32 hm_col = p->hit_kind == HIT_MEGA ? 0x7FE8FFFF
               : p->hit_kind == HIT_WEAK ? 0xFFE040FF
               : p->hit_kind == HIT_ARMOR ? 0x9AA6B8FF : WHITE;
    float hm_len = p->hit_kind == HIT_ARMOR ? 4.0f : p->hit_kind == HIT_MEGA ? 9.0f : p->hit_kind == HIT_WEAK ? 7.5f : 6.0f;
    for (int d=-1;d<=1;d+=2) {
        float end=d*(radius+9);
        thick_line(x+end,y,x+d*8,y,5,0x020916AB);
        thick_line(x,y+end,x,y+d*8,5,0x020916AB);
        thick_line(x+end,y,x+d*8,y,2.5f,c);
        thick_line(x,y+end,x,y+d*8,2.5f,c);
        if (p->hit_marker>0 && g->state==ST_FIGHT)
            for (int j=-1;j<=1;j+=2) {
                float r=7+p->hit_marker*32;
                thick_line(x+d*r,y+j*r,x+d*(r+hm_len),y+j*(r+hm_len),5,0x081328FF);
                thick_line(x+d*r,y+j*r,x+d*(r+hm_len),y+j*(r+hm_len),2.5f,hm_col);
            }
    }
    disc(x,y,3,BLACK);
    disc(x,y,1.8f,WHITE);
    Weapon w = p->guns.selected;
    if (g->state == ST_FIGHT || g->state == ST_INTRO) {
        if (w==W_SHOTGUN) {
            for (int d=-1;d<=1;d+=2) {
                thick_line(x+d*34,y-7,x+d*39,y,2,c);
                thick_line(x+d*39,y,x+d*34,y+7,2,c);
            }
        }
        if (w==W_GRENADE && p->guns.grenade_t<=0)
            ring(x,y,88,col_alpha(p->color,.40f),2);
        if (p->guns.plasma>0) arc_ring(x,y,26,p->guns.plasma,0xD6A4FFFF,4);
        /* Crosshair-local reload / Active Reload sweet spot / overheat / diegetic ammo */
        if (p->guns.reload[w] > 0 && arsenal[w].reload > 0) {
            float prog = clampf(1.0f - p->guns.reload[w] / arsenal[w].reload, 0, 1);
            int in_sweet = (!p->guns.reload_fumbled && prog >= 0.52f && prog <= 0.78f);
            arc_ring(x, y, 22, prog, in_sweet ? 0xFFE848FF : 0xFFAB48FF, in_sweet ? 4.5f : 3.5f);
            /* Gold sweet-spot tick markers on the reload ring */
            if (!p->guns.reload_fumbled) {
                for (int s = 0; s < 2; s++) {
                    float a0 = -1.5708f + (s ? 0.78f : 0.52f) * 6.283185f;
                    thick_line(x + cosf(a0) * 18, y + sinf(a0) * 18, x + cosf(a0) * 26, y + sinf(a0) * 26, 2.5f, 0xFFE848FF);
                }
            }
            text_c(x, y - 34, 0.38f, in_sweet ? 0xFFE848FF : 0xFFAB48FF, in_sweet ? "ACTIVE! (A)" : "RELOAD");
        } else if (w == W_MINIGUN && p->guns.overheated) {
            u32 oc = !g->calm_mode && sinf(g->time * 22) > 0 ? WHITE : 0xFF4433FF;
            arc_ring(x, y, 22, p->guns.heat, oc, 3.5f);
            text_c(x, y - 34, 0.38f, oc, "OVERHEAT");
        } else if (p->ducking) {
            text_c(x, y - 34, 0.40f, 0x70FFE8FF, "COVER (2X RELOAD)");
        } else if (p->weapon_tag_t > 0) {
            static const char *const TAGS[W_COUNT] = {
                "DUAL PISTOLS", "RIFLE  PRECISION", "SHOTGUN  5-PELLET",
                "GRENADE  COVER BLAST", "PLASMA  PIERCE", "MINIGUN  HOT ZONE", "MEGA LASER"
            };
            float wa = clampf(p->weapon_tag_t * 2.2f, 0, 1);
            text_c(x, y - 34, 0.42f, col_alpha(arsenal[w].accent, wa), "%s", TAGS[w]);
        }
        /* Diegetic mini ammo / heat strip directly under crosshair */
        int cap = (w == W_DUAL && (!g->boss || !g->boss->rail)) ? 0 : arsenal[w].capacity;
        if (cap > 0 && p->guns.reload[w] <= 0) {
            float frac = clampf(p->guns.rounds[w] / (float)cap, 0, 1);
            u32 ac = p->guns.gold_mag[w] > 0 || g->overdrive_t > 0 ? 0xFFE848FF
                   : p->guns.rounds[w] <= 2 ? 0xFF5040FF : arsenal[w].accent;
            bar(x - 16, y + 20, 32, 3.5f, frac, ac, 0x07132CC0);
        } else if (w == W_MINIGUN && p->guns.heat > 0.05f) {
            int hot = (p->guns.heat >= 0.60f && p->guns.heat <= 0.92f);
            bar(x - 16, y + 20, 32, 3.5f, p->guns.heat, hot ? 0xFFE848FF : 0xFF5E35FF, 0x07132CC0);
        }
        if (p->charge > 0) {
            u32 cc2 = p->charge >= 1 && !g->calm_mode && sinf(g->time * 30) > 0 ? WHITE : c;
            arc_ring(x, y, 31, p->charge, cc2, 5);
        }
    }
    float tx=x>585+view_margin ? x-43 : x+14;
    float ty=y>435 ? y-35 : y+12;
    rect(tx-3,ty,27,18,0x07132CDA);
    text(tx,ty,.51f,p->color,"P%d",i+1);
    if (p->streak >= 5 && g->state == ST_FIGHT) {
        rect(tx + 26, ty, 34, 18, 0x07132CDA);
        text(tx + 29, ty + 1, 0.44f, 0xFFE040FF, "%dx", p->streak);
    }
    if (!p->ir_valid)
        text(clampf(tx,12-view_margin,480+view_margin),ty+19,.45f,WHITE,"D-PAD AIM  2 GUN");
}

/* HP bars ease down: the lost chunk lingers in a light color, then drains */
static float shown_boss = 1, shown_team = 1;
static void draw_hud(Game *g) {
    /* boss bar */
    float f = boss_hp_frac(g);
    int hp_max = game_team_hp_max(g);
    float tf = g->team_hp / (float)hp_max;
    if (g->state == ST_INTRO) { shown_boss = f; shown_team = tf; }
    shown_boss = f > shown_boss ? f : lerpf(shown_boss, f, 0.06f);
    shown_team = tf > shown_team ? tf : lerpf(shown_team, tf, 0.05f);
    float pad = g->safe_area ? 12.0f : 0.0f;
    float top_y = 14.0f + pad;
    float bot_y = 418.0f - pad;
    float left_x = 22.0f + pad;
    float right_x = 618.0f - pad;
    float top_w = right_x - left_x;
    const u32 panel=0x06152CEB;
    u32 bc=f>.6f ? 0xEB50AAFF : f>.25f ? 0xFF913CFF : 0xFA394EFF;
    rect(left_x,top_y,top_w,42,panel);
    rect(left_x,top_y,4,42,bc);
    text(left_x+12,top_y+1,.61f,WHITE,"%s",g->boss->name);
    int elapsed=(int)g->fight_time;
    text_c(320,top_y+2,.50f,0xBDD9F4FF,"%02d:%02d",elapsed/60,elapsed%60);
    if (g->score > 0) {
        int mult = g->chain >= 24 ? 4 : g->chain >= 12 ? 3 : g->chain >= 5 ? 2 : 1;
        if (g->overdrive_t > 0) mult *= 2;
        if (mult > 1)
            text_c(458, top_y + 2, 0.46f, 0xFFE860FF, "%d  x%d", g->score, mult);
        else
            text_c(458, top_y + 2, 0.46f, 0xD8ECFFFF, "%d", g->score);
    }
    text_c(right_x-40,top_y+1,.6f,WHITE,"%d%%",(int)ceilf(f*100));
    float bw = top_w - 24;
    bar(left_x+12,top_y+24,bw,10,shown_boss,0xFFE8B0FF,0x351B36FF);
    if (f>0) {
        rect(left_x+12,top_y+24,bw*f,10,g->boss_hit_flash>0 && !g->calm_mode ? WHITE : bc);
        rect(left_x+12,top_y+24,bw*f,3,0xFFFFFF55);
    }
    for (int phase=0;phase<2;phase++) {
        float x=left_x+12+bw*(phase?.6f:.25f);
        rect(x-1,top_y+23,3,12,0x09162BDD);
        rect(x,top_y+23,1,12,WHITE);
    }
    u32 tc=tf>.5f ? 0x4CDEA1FF : tf>.25f ? 0xFFBB38FF : 0xFF4055FF;
    float hp_w = g->safe_area ? 158.0f : 174.0f;
    rect(left_x,bot_y,hp_w,43,panel);
    rect(left_x,bot_y,4,43,tc);
    text(left_x+12,bot_y+2,.56f,WHITE,"TEAM HP");
    text_c(left_x+hp_w-26,bot_y+2,.56f,tc,"%d",g->team_hp);
    bar(left_x+12,bot_y+26,hp_w-24,8,shown_team,0xFF8080FF,0x25354AFF);
    if (tf>0) rect(left_x+12,bot_y+26,(hp_w-24)*tf,8,tc);
    /* Shared Team Overdrive micro-gauge tucked below Team HP bar */
    float od_frac = g->overdrive_t > 0 ? clampf(g->overdrive_t / 6.0f, 0, 1) : clampf(g->overdrive / 100.0f, 0, 1);
    u32 od_col = g->overdrive_t > 0 ? (sinf(g->time * 20) > 0 ? WHITE : 0xFFE848FF) : 0x58D8FFFF;
    bar(left_x+12,bot_y+36,hp_w-24,4,od_frac,od_col,0x142238FF);
    if (g->heal_flash>0)
        text(left_x+12,bot_y-25,.62f,col_alpha(tc,clampf(g->heal_flash,0,1)),"+%d HP",g->heal_amount);
    /* Four fixed-size cards fit the 4:3 safe area, including rail magazines. */
    float card_step = g->safe_area ? 102.0f : 105.0f;
    float card_w = card_step - 4.0f;
    int slot=0;
    for (int i=0;i<MAX_PLAYERS;i++) {
        Player *p=&g->pl[i];
        if (!p->joined) continue;
        float x=right_x-card_step*(g->num_players-slot++)+4;
        rect(x,bot_y,card_w,43,panel);
        rect(x,bot_y,card_w,3,p->color);
        text(x+6,bot_y+4,.51f,p->color,"P%d",i+1);
        text_c(x+68,bot_y+4,.51f,WHITE,"%d",p->damage);
        for (int j=0;j<MEGA_MAX;j++)
            disc(x+10+j*11,bot_y+31,4,j<p->mega ? 0x7FE8FFFF : 0x43566AFF);
        weapons_hud(g,i,x,bot_y);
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
    if (g->state==ST_FIGHT) {
        float z=fminf(.89f,540/fmaxf(1,text_width(g->banner,1)));
        float w=text_width(g->banner,z)+42;
        rect(320-w/2,126,w,38,col_alpha(0x08152CEB,a));
        rect(320-w/2,126,4,38,col_alpha(0xFFE040FF,a));
        text_c(320,145-16*z,z,col_alpha(0xFFDF54FF,a),"%s",g->banner);
        return;
    }
    rect(-view_margin,180,SCREEN_W+2*view_margin,64,col_alpha(0x06152CDC,a));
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
    if (g->select < BOSS_COUNT && BOSS_TABLE[g->select] == &BOSS_MEGA_ROBOT) {
        rail_draw_title_preview(g);
        return;
    }
    if (g->select<BOSS_COUNT && BOSS_TABLE[g->select]==&BOSS_PARK) {
        art_load_boss(ART_BOSS_MEGAJAW);
        park_draw(park_camera(215+23*sinf(g->time*.21f),0),g->time);
        return;
    }
    int bg=title_bg_for(g->select);
    art_load_bg(bg);
    art_bg(bg,g->time,0xD8D8E8FF);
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
    text(8, 0, 0.32f, 0xFF8080FF, "DEMO %d%s %s  FPS %d  TEX %.1fMB  FREE %.1fM / %.1fM",
         rmode->xfbHeight, (rmode->viTVMode & VI_PROGRESSIVE) ? "p" : "i", view_margin ? "16:9" : "4:3", fps_shown, art_tex_bytes() / 1048576.0f,
         SYS_GetArena1Size() / 1048576.0f, SYS_GetArena2Size() / 1048576.0f);
#endif
}

static void draw_title(Game *g) {
    draw_title_bg(g);
    grad_rect(-view_margin,132,640+2*view_margin,348,0x050F2800,0x040B21F5);
    float bob = sinf(g->time * 2) * 4;
    spr(SPR_LOGO, 320, 80 + bob, 196 + 4 * sinf(g->time * 3), 1, 0.03f * sinf(g->time * 1.3f), WHITE);
    text_c(320,151,.57f,WHITE,"1-4 PLAYERS   /   CO-OP SHOOTER");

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
    u32 accent=ok ? 0xFFCE39FF : 0x7E8AA6FF;
    rect(59-pop,185-pop,522+2*pop,100+2*pop,0x03091CA8);
    grad_rect(61-pop,180-pop,518+2*pop,100+2*pop,0x173563F5,0x08132AF5);
    rect(61-pop,180-pop,518+2*pop,3,accent);
    for (int d=-1;d<=1;d+=2) {
        float x=320+d*(229+4*pulse);
        int hov = any_hover(g, d < 0 ? 60 : 518, 180, 62, 100);
        u32 ac = hov ? WHITE : accent;
        thick_line(x,230,x-12*d,216,hov ? 6 : 5,ac);
        thick_line(x,230,x-12*d,244,hov ? 6 : 5,ac);
    }
    float name_z=fminf(1.16f+su*.12f,400/text_width(name,1));
    text_c(320,187,name_z,WHITE,"%s",name);
    text_c(320,226,fminf(.56f,400/text_width(tag,1)),0xB8E1FFFF,"%s",tag);
    for (int i=0;i<=BOSS_COUNT;i++) {
        float x=320+(i-BOSS_COUNT*.5f)*22;
        rect(x-8,276,16,4,i==g->select ? accent : 0x49658AFF);
    }
    if (!ok) text_c(320, 250, 0.6f, 0xFF9040FF, "COMING SOON");
    else if (g->select == BOSS_COUNT && best_rush)
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST RUSH %d:%02d", best_rush / 60, best_rush % 60);
    else if (g->select < BOSS_COUNT && g->select < MAX_SAVE_BOSSES &&
             BOSS_TABLE[g->select] == &BOSS_BAKERY && best_score[g->select])
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST RANK %c", rank_letter(best_score[g->select]));
    else if (g->select < BOSS_COUNT && g->select < MAX_SAVE_BOSSES && best_time[g->select])
        text_c(320, 248, 0.6f, 0xFFE040FF, "BEST %d:%02d   RANK %c", best_time[g->select] / 60, best_time[g->select] % 60, rank_letter(best_score[g->select]));
    else text_c(320, 250, 0.55f, 0xFFDA6AFF, "D-PAD LEFT / RIGHT TO SELECT");

    /* player slots */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        float x = 26 + i * 150, y = 300;
        Player *p = &g->pl[i];
        float jp = p->joined ? clampf(1.0f - p->join_t * 3.0f, 0, 1) : 0;
        float grow = jp * jp * 7.0f; /* slot pops out on join, then settles */
        rect(x-grow,y-grow,138+2*grow,70+2*grow,0x06152CEB);
        if (p->joined)
            grad_rect(x,y,138,70,col_alpha(p->color,.45f+.25f*jp),col_alpha(p->color,.06f));
        rect(x-grow,y-grow,138+2*grow,4,PLAYER_COLORS[i]);
        text_c(x+69,y+7,.86f,PLAYER_COLORS[i],"P%d",i+1);
        if (p->joined) {
            float a = p->join_t < 1.2f ? 0.6f + 0.4f * pulse : 1.0f;
            text_c(x + 69, y + 40, 0.65f, col_alpha(WHITE, a), "READY!");
        } else text_c(x + 69, y + 40, 0.55f, 0xD0D0D0FF, "PRESS A");
    }
    /* Aspect pill (left), START CTA (center), Difficulty pill (right) */
    int hov_asp = any_hover(g, 24, 386, 114, 34);
    rect(24, 386, 114, 34, hov_asp ? 0x1D3B68F5 : 0x081730EB);
    rect_outline(24, 386, 114, 34, hov_asp ? WHITE : 0x5B86B8FF, 2);
    text_c(81, 393, 0.50f, WHITE, "2: %s", view_margin ? "16:9" : "4:3");

    int hov_start = any_hover(g, 148, 386, 344, 34);
    rect(148,389,344,33,0x03091CFF);
    grad_rect(148,386,344,33,hov_start ? 0xFFF3A8FF : 0xFFE875FF,hov_start ? 0xFFC845FF : 0xFFAB25FF);
    if (hov_start) rect_outline(148, 386, 344, 33, WHITE, 2);
    text_c(320,390,.75f+.025f*pulse,0x0A1C39FF,g->num_players ? "PRESS + OR CLICK START" : "PRESS A TO JOIN");

    u32 dc = diff_color(g->difficulty);
    int hov_diff = any_hover(g, 502, 386, 114, 34);
    rect(502, 386, 114, 34, hov_diff ? 0x1D3B68F5 : 0x081730EB);
    rect_outline(502, 386, 114, 34, hov_diff ? WHITE : dc, 2);
    text_c(559, 393, 0.50f, dc, "%s", diff_name(g->difficulty));

    text_c(320,427,.47f,WHITE,"A FIRE  B CHARGE  1 LASER  D-PAD SWITCH");
    text_c(320,448,.44f,0xB2CEECFF,"UP/DOWN DIFFICULTY   - PAUSE   HOME QUIT");
    draw_mem_debug();
}

static void draw_results(Game *g, int won) {
    float in = clampf(g->state_t / 0.5f, 0, 1); /* panel slides up + fades in */
    float oy = (1 - in) * (1 - in) * -24;
    float fa = in;
    int rush_win = won && g->rush;
    rect(60, 84 + oy, 520, 312, col_alpha(0x000000C8, fa));
    rect_outline(60, 84 + oy, 520, 312, col_alpha(won ? 0xFFE040FF : 0xFF4040FF, fa), 4);
    if (won) {
        float subz = 0.68f;
        int shown_t = (int)((rush_win ? g->rush_time : g->fight_time) + 0.5f);
        char sub[64];
        if (rush_win)
            snprintf(sub, sizeof sub, "ALL %d BOSSES CLEARED IN %d:%02d", BOSS_COUNT, shown_t / 60, shown_t % 60);
        else
            snprintf(sub, sizeof sub, "%s DEFEATED IN %d:%02d", g->boss->name, shown_t / 60, shown_t % 60);
        if (text_width(sub, subz) > 460) subz = 460.0f / text_width(sub, 1);
        text_c(320, 94 + oy, 1.65f, col_alpha(0xFFE040FF, fa), rush_win ? "BOSS RUSH!" : "VICTORY!");
        text_c(320, 152 + oy, subz, col_alpha(WHITE, fa), "%s", sub);
        if (g->new_record && g->state_t > 0.6f) {
            float nr_p = 0.5f + 0.5f * sinf(g->time * 8);
            text_c(138, 102 + oy, 0.52f + 0.04f * nr_p, col_alpha(0xFFE860FF, fa), "NEW RECORD!");
        }
    } else {
        float subz = 0.7f;
        int need = (int)strlen(g->boss->name) + 16;
        if (need * 20 * subz > 440) subz = 440.0f / (need * 20);
        text_c(320, 94 + oy, 1.65f, col_alpha(0xFF5050FF, fa), "GAME OVER");
        text_c(320, 152 + oy, subz, col_alpha(WHITE, fa), "%s   /   TRY AGAIN", g->boss->name);
    }
    int mvp = -1, best = -1, total_dmg = 0, tot_shots = 0, tot_hits = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!g->pl[i].joined) continue;
        int pd = rush_win ? g->pl[i].rush_damage : g->pl[i].damage;
        int ps = rush_win ? g->pl[i].rush_shots : g->pl[i].shots;
        int ph = rush_win ? g->pl[i].rush_hits : g->pl[i].hits;
        if (pd > best) { best = pd; mvp = i; }
        total_dmg += pd;
        tot_shots += ps;
        tot_hits += ph;
    }
    int avg_acc = tot_shots ? tot_hits * 100 / tot_shots : 0;
    rect(78,186+oy,484,23,col_alpha(0x1B3454FF,fa));
    const float col[]={122,222,350,455};
    const char *label[]={"PLAYER","DAMAGE","ACCURACY","SAVES"};
    for (int i=0;i<4;i++) text_c(col[i],189+oy,.52f,col_alpha(0xC6E3FFFF,fa),"%s",label[i]);
    int row = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        int pd = rush_win ? p->rush_damage : p->damage;
        int ps = rush_win ? p->rush_shots : p->shots;
        int ph = rush_win ? p->rush_hits : p->hits;
        int pv = rush_win ? p->rush_saves : p->saves;
        int acc = ps ? ph * 100 / ps : 0;
        float y=213+row*26+oy;
        u32 ink=col_alpha(p->color,fa);
        text_c(col[0],y,.66f,ink,"P%d",i+1);
        text_c(col[1],y,.66f,ink,"%d",pd);
        text_c(col[2],y,.66f,ink,"%d%%",acc);
        text_c(col[3],y,.66f,ink,"%d",pv);
        if (won && i==mvp && g->num_players>1)
            text_c(532,y+2,.54f,col_alpha(0xFFDA55FF,fa),"MVP");
        row++;
    }
    int hp_pct = g->team_hp * 100 / game_team_hp_max(g);
    int score = hp_pct + avg_acc / 2; /* team rank score, 0..150 */
    char rank = rank_letter(score);
    u32 rc = score >= 130 ? 0xFFD030FF : score >= 110 ? 0x60FF70FF : score >= 85 ? 0x50C8FFFF : score >= 60 ? 0xFFA030FF : 0xFF6060FF;
    if (won) {
        int tot_pts = rush_win ? g->rush_score : g->score;
        text_c(320, 322 + oy, 0.46f, col_alpha(0xD8E8FFFF, fa), "SCORE %d   DMG %d   ACC %d%%   %s   RANK %c", tot_pts, total_dmg, avg_acc, diff_name(g->difficulty), rank);
    } else
        text_c(320, 322 + oy, 0.54f, col_alpha(0xC0C0C0FF, fa), "DAMAGE %d   ACC %d%%   %s", total_dmg, avg_acc, diff_name(g->difficulty));
    if (won && g->state_t > 0.7f) {
        float rp = clampf((g->state_t - 0.7f) / 0.4f, 0, 1);
        float rz = 2.0f * (1.0f + 0.45f * (1 - rp) * (1 - rp));
        text_c(522, 94 + oy, rz, col_alpha(rc, fa), "%c", rank);
    }
    if (g->state_t > 1.0f) {
        float pulse = 0.5f + 0.5f * sinf(g->time * 5);
        u32 pc = col_alpha(0xFFE040FF, 0.75f + 0.25f * pulse);
        if (won) {
            int hov = any_hover(g, 160, 350, 320, 32);
            if (hov) rect_outline(160, 350 + oy, 320, 32, WHITE, 2);
            text_c(320, 354 + oy, 0.72f, hov ? WHITE : pc, "PRESS A FOR TITLE");
        } else {
            int h_retry = any_hover(g, 84, 352, 224, 30);
            int h_title = any_hover(g, 332, 352, 224, 30);
            rect(84, 352 + oy, 224, 30, col_alpha(h_retry ? 0x264B80FF : 0x10223CFF, fa));
            rect_outline(84, 352 + oy, 224, 30, col_alpha(h_retry ? WHITE : 0xFFE040FF, fa), 2);
            text_c(196, 357 + oy, 0.62f, h_retry ? WHITE : pc, "A: TRY AGAIN");
            rect(332, 352 + oy, 224, 30, col_alpha(h_title ? 0x264B80FF : 0x10223CFF, fa));
            rect_outline(332, 352 + oy, 224, 30, col_alpha(h_title ? WHITE : 0x90B8E8FF, fa), 2);
            text_c(444, 357 + oy, 0.62f, h_title ? WHITE : 0xC8E0FFFF, "+: TITLE");
        }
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
        for (int i=0;i<MAX_PLAYERS;i++) if (g->pl[i].ir_valid) draw_crosshair(g,i);
        if (g->fade_t > 0) rect(-view_margin, 0, SCREEN_W + 2 * view_margin, SCREEN_H, col_alpha(BLACK, g->fade_t));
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
    if (g->state==ST_FIGHT || g->state==ST_INTRO) weapons_draw(g);
    draw_hud(g);
    draw_banner(g);
    if (g->state == ST_INTRO && g->boss->tagline) {
        float a = clampf(g->state_t * 2, 0, 1) * clampf((3.0f - g->state_t) * 2, 0, 1);
        text_c(320, 342, 0.61f, col_alpha(0xFFE040FF, a * 0.95f), "%s", g->boss->tagline);
    }
#ifndef AUTOPLAY
    if (attract_mode)
        text_c(320, 106, 0.6f, col_alpha(0xFFE040FF, 0.6f + 0.4f * sinf(g->time * 4)), "DEMO - PRESS ANY BUTTON TO PLAY");
#endif
    if (g->state == ST_DEFEAT) {
        int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
        if (next >= 0) {
            text_c(320, 253, 0.72f, WHITE, "UP NEXT: %s", BOSS_TABLE[next]->name);
            int preview_heal = game_team_hp_max(g) - g->team_hp;
            int mh = diff_rush_heal(g->difficulty);
            if (preview_heal > mh) preview_heal = mh;
            if (preview_heal > 0)
                text_c(320, 282, 0.56f, 0x60FF98FF, "+%d TEAM HP ON NEXT STAGE!", preview_heal);
        }
    }
    if (g->state == ST_WIN) draw_results(g, 1);
    if (g->state == ST_GAMEOVER) draw_results(g, 0);
    if (g->paused) {
        rect(-view_margin, 0, SCREEN_W+2*view_margin, SCREEN_H, 0x00000080);
        rect(120, 146, 400, 232, 0x051024E4);
        rect_outline(120, 146, 400, 232, 0xFFE040FF, 3);
        text_c(320, 156, 1.45f, WHITE, "PAUSED");
        int h_res = any_hover(g, 144, 214, 168, 28);
        int h_tit = any_hover(g, 328, 214, 168, 28);
        int h_rst = any_hover(g, 144, 248, 352, 28);
        int h_clm = any_hover(g, 144, 282, 352, 28);
        int h_saf = any_hover(g, 144, 316, 352, 28);

        rect(144, 214, 168, 28, h_res ? 0x264B80FF : 0x10223CFF);
        rect_outline(144, 214, 168, 28, h_res ? WHITE : 0x6AA8E0FF, 2);
        text_c(228, 219, 0.56f, WHITE, "- RESUME");

        rect(328, 214, 168, 28, h_tit ? 0x264B80FF : 0x10223CFF);
        rect_outline(328, 214, 168, 28, h_tit ? WHITE : 0x6AA8E0FF, 2);
        text_c(412, 219, 0.56f, WHITE, "+ TITLE");

        rect(144, 248, 352, 28, h_rst ? 0x264B80FF : 0x10223CFF);
        rect_outline(144, 248, 352, 28, h_rst ? WHITE : (pause_arm_t > 0 ? 0xFF6060FF : 0x6AA8E0FF), 2);
        if (pause_arm_t > 0)
            text_c(320, 253, 0.56f, col_alpha(0xFF6060FF, 0.6f + 0.4f * sinf(g->time * 10)), "PRESS A AGAIN TO RESTART");
        else
            text_c(320, 253, 0.56f, WHITE, "A: RESTART THIS BOSS");

        rect(144, 282, 352, 28, h_clm ? 0x264B80FF : 0x10223CFF);
        rect_outline(144, 282, 352, 28, h_clm ? WHITE : 0x6AA8E0FF, 2);
        text_c(320, 287, 0.56f, WHITE, "2: CALM MODE  %s", g->calm_mode ? "ON" : "OFF");

        rect(144, 316, 352, 28, h_saf ? 0x264B80FF : 0x10223CFF);
        rect_outline(144, 316, 352, 28, h_saf ? WHITE : 0x6AA8E0FF, 2);
        text_c(320, 321, 0.56f, WHITE, "1: TV SAFE AREA  %s", g->safe_area ? "ON" : "OFF");

        text_c(320, 352, 0.48f, 0xACE3FFFF, "LEFT / RIGHT OR 2 TO SWITCH GUNS");
    }
    if (g->state==ST_FIGHT || g->state==ST_INTRO || g->state==ST_WIN || g->state==ST_GAMEOVER)
        for (int i=0;i<MAX_PLAYERS;i++)
            if (g->pl[i].joined && (g->pl[i].ir_valid || (!g->paused && (g->state==ST_FIGHT || g->state==ST_INTRO))))
                draw_crosshair(g,i);
    if (g->fade_t > 0)
        rect(-view_margin, 0, SCREEN_W + 2 * view_margin, SCREEN_H, col_alpha(BLACK, g->fade_t));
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
        int music_stage = G.state == ST_TITLE ? 0
                        : (G.state == ST_INTRO || G.state == ST_FIGHT) ? G.rush_index + 1
                        : -1;
        music_update(music_stage, G.paused);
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
