/* Boss Rush Wii - family co-op boss rush with Wii Remote pointer shooting.
 * main.c: video/input setup, the screen state machine, HUD and menus. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include "game.h"

extern Mtx GXmodelView2D;

static Game G;
static const u32 PLAYER_COLORS[MAX_PLAYERS] = {0x3FA9FFFF, 0xFF4F4FFF, 0x4FE05AFF, 0xFFD030FF};
static volatile int want_exit = 0, want_poweroff = 0;

#define FIRE_RATE 0.14f
#define CHARGE_SECS 0.8f
#define CHARGED_RADIUS 42.0f
#define CHARGED_POWER 6

static void on_reset(u32 irq, void *ctx) { want_exit = 1; }
static void on_power(void) { want_poweroff = 1; }
static void on_wpad_power(s32 chan) { want_poweroff = 1; }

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
    game_clear_systems(g);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        p->damage = p->shots = p->hits = p->saves = 0;
        p->charge = 0;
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
    game_clear_systems(g);
}

static void join(Game *g, int i) {
    Player *p = &g->pl[i];
    if (p->joined) return;
    p->joined = 1;
    p->color = PLAYER_COLORS[i];
    p->x = 120 + i * 130; p->y = 300;
    p->rumble_t = 0.15f;
    g->num_players++;
}

static void try_start(Game *g) {
    if (g->num_players == 0) return;
    if (g->select == BOSS_COUNT) { /* BOSS RUSH */
        int first = first_implemented_from(0);
        if (first < 0) return;
        g->rush = 1;
        g->team_hp = TEAM_HP_MAX;
        start_boss(g, first);
    } else if (BOSS_TABLE[g->select]->implemented) {
        g->rush = 0;
        g->team_hp = TEAM_HP_MAX;
        start_boss(g, g->select);
    } else {
        game_banner(g, "COMING SOON!", 1.5f);
    }
}

/* After a win: next boss in BOSS RUSH (team heals 30), otherwise back to the title. */
static void win_continue(Game *g) {
    int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
    if (next >= 0) {
        g->team_hp = g->team_hp + 30 > TEAM_HP_MAX ? TEAM_HP_MAX : g->team_hp + 30;
        start_boss(g, next);
        g->heal_flash = 1.6f;
    } else go_title(g);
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
        if (d && d->ir.valid) { p->ir_valid = 1; p->ir_x = d->ir.x; p->ir_y = d->ir.y; }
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
    if (g->state == ST_WIN && g->rush && g->state_t > 4) { win_continue(g); return; }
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
        if (pad->down & WPAD_BUTTON_HOME) want_exit = 1;
        p->connected = pad->connected;
        if (p->fire_cd > 0) p->fire_cd -= dt;
        if (p->flash > 0) p->flash -= dt;
        if (!pad->connected) continue;
        if (g->state == ST_TITLE && (pad->down & WPAD_BUTTON_A) && !p->joined) {
            join(g, i);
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
        p->x = clampf(p->x, 0, SCREEN_W); p->y = clampf(p->y, 0, SCREEN_H);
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
        } else if (pad->up & WPAD_BUTTON_B || p->charge > 0) {
            if (p->charge >= 1) {
                fire(g, i, CHARGED_RADIUS, CHARGED_POWER);
                p->rumble_t = 0.12f;
                game_shake(g, 4);
            }
            p->charge = 0;
        }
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

/* Hit-stop: the fight holds still for a few frames. Crosshairs keep moving and
 * A presses are remembered (fired on the first live frame), but every gameplay
 * timer - attacks, projectiles, cooldowns, charge - is paused, so a freeze
 * never eats reaction time or hands out free damage. */
static int buffered_a[MAX_PLAYERS];
static void update_frozen(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    g->hitstop -= dt;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        if (pad->down & WPAD_BUTTON_HOME) want_exit = 1;
        if (!pad->connected || !p->joined) continue;
        if (pad->down & WPAD_BUTTON_A) buffered_a[i] = 1;
        if (pad->ir_valid) { p->x = clampf(pad->ir_x, 0, SCREEN_W); p->y = clampf(pad->ir_y, 0, SCREEN_H); p->ir_valid = 1; }
    }
    g->shake *= powf(0.02f, dt);
}

static void update(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    if (g->hitstop > 0 && !g->paused && g->state != ST_TITLE) { update_frozen(g, pads, dt); return; }
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (buffered_a[i]) { pads[i].down |= WPAD_BUTTON_A; buffered_a[i] = 0; }
    g->time += dt;
    g->state_t += dt;
    handle_players(g, pads, dt);
#ifdef AUTOPLAY
    autoplay(g, pads, dt);
#endif
    u32 anydown = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) if (g->pl[i].joined || g->state == ST_TITLE) anydown |= pads[i].down;

    switch (g->state) {
    case ST_TITLE:
        if (anydown & WPAD_BUTTON_LEFT) g->select = (g->select + BOSS_COUNT) % (BOSS_COUNT + 1);
        if (anydown & WPAD_BUTTON_RIGHT) g->select = (g->select + 1) % (BOSS_COUNT + 1);
        if ((anydown & WPAD_BUTTON_PLUS) && g->state_t > 0.3f) try_start(g);
        break;
    case ST_INTRO:
        g->boss->update(g, dt);
        if (g->state_t > 3.0f) { g->state = ST_FIGHT; g->state_t = 0; }
        break;
    case ST_FIGHT:
        if (anydown & WPAD_BUTTON_MINUS) g->paused = !g->paused;
        if (g->paused) return;
        g->fight_time += dt;
        g->boss->update(g, dt);
        if (g->boss_dead) {
            g->state = ST_DEFEAT; g->state_t = 0;
            for (int i = 0; i < MAX_PROJ; i++) g->proj[i].active = 0;
            game_banner(g, "BOSS DEFEATED!", 3.0f);
        } else if (g->team_hp <= 0) {
            g->state = ST_GAMEOVER; g->state_t = 0;
        }
        break;
    case ST_DEFEAT:
        g->boss->update(g, dt);
        if (rand() % 4 == 0)
            game_particles(g, frand(180, 460), frand(120, 340), 14, rand() % 2 ? 0xFFB040FF : 0xFFFFA0FF, 260, 7, 100);
        if (g->state_t > 3.5f) { g->state = ST_WIN; g->state_t = 0; }
        break;
    case ST_WIN:
        g->boss->update(g, dt);
        if ((anydown & (WPAD_BUTTON_A | WPAD_BUTTON_PLUS)) && g->state_t > 1.0f) win_continue(g);
        break;
    case ST_GAMEOVER:
        g->boss->update(g, dt);
        if ((anydown & WPAD_BUTTON_A) && g->state_t > 1.0f) { g->team_hp = TEAM_HP_MAX; start_boss(g, g->rush_index); }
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
    ring(x, y, 17, col_alpha(BLACK, a * 0.7f), 5);
    ring(x, y, 16, c, 3);
    thick_line(x - 26, y, x - 9, y, 3, c);
    thick_line(x + 9, y, x + 26, y, 3, c);
    thick_line(x, y - 26, x, y - 9, 3, c);
    thick_line(x, y + 9, x, y + 26, 3, c);
    disc(x, y, 2.5f, c);
    if (p->charge > 0) {
        arc_ring(x, y, 31, p->charge, p->charge >= 1 ? (sinf(g->time * 30) > 0 ? WHITE : p->color) : c, 5);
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
    /* team HP */
    u32 tc = tf > 0.5f ? 0x50E060FF : (tf > 0.25f ? 0xF0C030FF : 0xFF3030FF);
    text(20, 446, 0.6f, WHITE, "TEAM");
    bar(82, 452, 200, 14, shown_team, 0xFF8080FF, 0x202020FF);
    if (tf > 0.001f) { rect(82, 452, 200 * tf, 14, tc); rect(82, 452, 200 * tf, 14 / 3.0f, col_alpha(WHITE, 0.25f)); }
    if (g->heal_flash > 0) { /* BOSS RUSH heal between bosses */
        float a = clampf(g->heal_flash, 0, 1);
        rect_outline(78, 448, 208, 22, col_alpha(0x60FF80FF, a * (0.6f + 0.4f * sinf(g->time * 18))), 3);
        text(150, 420 - (1.6f - g->heal_flash) * 20, 0.7f, col_alpha(0x60FF80FF, a), "+30 HP");
    }
    text(290, 446, 0.6f, WHITE, "%d", g->team_hp);
    int k = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!g->pl[i].joined) continue;
        text(370 + k * 68, 446, 0.6f, g->pl[i].color, "%d", g->pl[i].damage);
        k++;
    }
    if (g->team_flash > 0) {
        rect(0, 0, SCREEN_W, SCREEN_H, col_alpha(0xFF0000FF, g->team_flash * 1.2f));
    }
}

static void draw_banner(Game *g) {
    if (g->banner_t <= 0) return;
    float a = clampf(g->banner_t * 2, 0, 1);
    rect(0, 180, SCREEN_W, 64, col_alpha(0x00000090, a));
    float z = strlen(g->banner) > 16 ? 1.3f : 1.8f;
    text_c(320, 212 - 16 * z, z, col_alpha(0xFFE040FF, a), "%s", g->banner);
}

static void draw_title_bg(Game *g) {
    (void)g;
    art_bg(ART_BG_KRAKEN, 0, 0xD8D8E8FF);
}

static void draw_mem_debug(void) {
#ifdef AUTOPLAY
    text(8, 4, 0.45f, 0xFF8080FF, "DEMO BUILD  TEX %.1fMB  FREE MEM1 %.1fMB MEM2 %.1fMB", art_tex_bytes() / 1048576.0f,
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
    if (g->select == BOSS_COUNT) {
        name = "BOSS RUSH"; tag = "Fight every boss in a row"; ok = first_implemented_from(0) >= 0;
    } else {
        name = BOSS_TABLE[g->select]->name; tag = BOSS_TABLE[g->select]->tagline; ok = BOSS_TABLE[g->select]->implemented;
    }
    rect(70, 178, 500, 96, 0x000000A0);
    rect_outline(70, 178, 500, 96, ok ? 0xFFE040FF : 0x808080FF, 3);
    text(84, 208, 1.2f, 0xFFFFFFFF, "<");
    text(536, 208, 1.2f, 0xFFFFFFFF, ">");
    float nz = 460.0f / (strlen(name) * 20.0f);
    text_c(320, 188, nz > 1.2f ? 1.2f : nz, ok ? WHITE : 0x909090FF, "%s", name);
    text_c(320, 228, 0.6f, ok ? 0xBFE6FFFF : 0x909090FF, "%s", tag);
    if (!ok) text_c(320, 250, 0.6f, 0xFF9040FF, "COMING SOON");
    else text_c(320, 250, 0.55f, 0xA0A0A0FF, "D-PAD LEFT / RIGHT TO CHOOSE");

    /* player slots */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        float x = 26 + i * 150, y = 300;
        Player *p = &g->pl[i];
        rect(x, y, 138, 70, p->joined ? col_alpha(PLAYER_COLORS[i], 0.35f) : 0x00000080);
        rect_outline(x, y, 138, 70, PLAYER_COLORS[i], 3);
        text_c(x + 69, y + 6, 0.9f, PLAYER_COLORS[i], "P%d", i + 1);
        if (p->joined) text_c(x + 69, y + 40, 0.65f, WHITE, "READY!");
        else if (sinf(g->time * 5 + i) > -0.3f) text_c(x + 69, y + 40, 0.55f, 0xD0D0D0FF, "PRESS A");
    }
    if (g->num_players > 0) {
        if (sinf(g->time * 6) > -0.2f) text_c(320, 392, 1.0f, 0xFFE040FF, "PRESS + TO START");
    } else text_c(320, 392, 0.8f, WHITE, "EVERYONE: PRESS A TO JOIN");
    text_c(320, 440, 0.5f, 0xC0C0C0FF, "A SHOOT   HOLD B CHARGE   - PAUSE   HOME QUIT");
    draw_mem_debug();
}

static void draw_results(Game *g, int won) {
    rect(60, 90, 520, 300, 0x000000C0);
    rect_outline(60, 90, 520, 300, won ? 0xFFE040FF : 0xFF4040FF, 4);
    if (won) {
        text_c(320, 100, 1.8f, 0xFFE040FF, "VICTORY!");
        text_c(320, 160, 0.7f, WHITE, "%s DEFEATED IN %d:%02d", g->boss->name, (int)g->fight_time / 60, (int)g->fight_time % 60);
    } else {
        text_c(320, 100, 1.8f, 0xFF5050FF, "GAME OVER");
        text_c(320, 160, 0.7f, WHITE, "THE %s WINS THIS TIME", g->boss->name);
    }
    int mvp = -1, best = -1;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined && g->pl[i].damage > best) { best = g->pl[i].damage; mvp = i; }
    text(90, 196, 0.6f, 0xC0C0C0FF, "PLAYER  DAMAGE  ACCURACY  SAVES");
    int row = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->joined) continue;
        int acc = p->shots ? p->hits * 100 / p->shots : 0;
        text(90, 224 + row * 30, 0.75f, p->color, "P%d   %6d   %5d%%  %5d %s", i + 1, p->damage, acc, p->saves,
             (won && i == mvp && g->num_players > 1) ? "MVP" : "");
        row++;
    }
    if (g->state_t > 1.0f) {
        if (won) {
            int next = g->rush ? first_implemented_from(g->rush_index + 1) : -1;
            text_c(320, 350, 0.75f, 0xFFE040FF, next >= 0 ? "PRESS A FOR THE NEXT BOSS" : "PRESS A TO CONTINUE");
        } else text_c(320, 350, 0.75f, 0xFFE040FF, "A: TRY AGAIN    +: TITLE");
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
    if (g->state == ST_WIN) draw_results(g, 1);
    if (g->state == ST_GAMEOVER) draw_results(g, 0);
    if (g->paused) {
        rect(0, 0, SCREEN_W, SCREEN_H, 0x00000080);
        text_c(320, 200, 2.0f, WHITE, "PAUSED");
        text_c(320, 270, 0.7f, WHITE, "PRESS - TO RESUME   HOME TO QUIT");
    }
    for (int i = 0; i < MAX_PLAYERS; i++) draw_crosshair(g, i);
    draw_mem_debug();
}

int main(int argc, char **argv) {
    GRRLIB_Init();
    gfx_init();
    art_init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_ALL, SCREEN_W, SCREEN_H);
    SYS_SetResetCallback(on_reset);
    SYS_SetPowerCallback(on_power);
    WPAD_SetPowerButtonCallback(on_wpad_power);
    srand(gettime());

    memset(&G, 0, sizeof G);
    G.team_hp = TEAM_HP_MAX;
    go_title(&G);

    float dt = (VIDEO_GetCurrentTvMode() == VI_PAL) ? 1.0f / 50.0f : 1.0f / 60.0f;
    Pad pads[MAX_PLAYERS];
    while (!want_exit && !want_poweroff) {
        read_pads(pads);
        update(&G, pads, dt);
        update_rumble(&G, dt);
        draw(&G);
        GRRLIB_Render();
    }
    for (int i = 0; i < MAX_PLAYERS; i++) WPAD_Rumble(i, 0);
    GRRLIB_Exit();
    if (want_poweroff) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    exit(0); /* back to the Homebrew Channel */
    return 0;
}
