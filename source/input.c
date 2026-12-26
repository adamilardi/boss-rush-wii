#include <math.h>
#include <wiiuse/wpad.h>
#include "input.h"
#include "sound.h"
#include "weapons.h"

#define CHARGE_SECS 0.8f
const u32 PLAYER_COLORS[MAX_PLAYERS] = {0x3FA9FFFF, 0xFF4F4FFF, 0x4FE05AFF, 0xFFD030FF};

void input_join(Game *g, int i) {
    Player *p = &g->pl[i];
    if (p->joined) return;
    p->joined = 1;
#ifdef AUTOPLAY
    p->bot = 1;
#endif
    p->color = PLAYER_COLORS[i];
    if (!p->ir_valid) { p->x = 120 + i * 130; p->y = 300; }
    p->rumble_t = 0.15f;
    p->join_t = 0;
    p->mega = 1;
    sound_play(SFX_JOIN);
    g->num_players++;
}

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

void handle_players(Game *g, Pad pads[MAX_PLAYERS], float dt) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Pad *pad = &pads[i];
        Player *p = &g->pl[i];
        p->connected = pad->connected;
        if (!p->bot && !pad->connected) {
            p->ir_valid = p->ir_had_pos = p->manual_aim = p->ducking = 0;
            p->charge = p->charge_ready = p->guns.plasma = 0;
            p->suppress_a = 1;
            p->rumble_t = p->rumble_mask = 0;
            if (p->joined && (p->disconnected_t += dt) >= 3) {
                p->joined = 0;
                --g->num_players;
            }
            continue;
        }
        p->disconnected_t = 0;
        if (!(pad->held & WPAD_BUTTON_A)) p->suppress_a = 0;
        if (pad->ir_valid) p->manual_aim = 0;
        else if (pad->held & (WPAD_BUTTON_UP|WPAD_BUTTON_DOWN|WPAD_BUTTON_LEFT|WPAD_BUTTON_RIGHT))
            p->manual_aim = 1;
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
        if (g->paused) {
            if (!p->joined && (pad->down & WPAD_BUTTON_A)) {
                input_join(g, i);
                pad->down &= ~WPAD_BUTTON_A;
            }
            continue;
        }
        if (p->fire_cd > 0) p->fire_cd -= dt;
        if (p->flash > 0) p->flash -= dt;
        if (p->mega_beam_t > 0) p->mega_beam_t -= dt;
        if (p->shake_cd > 0) p->shake_cd -= dt;
        if (p->joined) p->join_t += dt;
        if (p->bot) { p->ducking = 0; continue; }
        if ((g->state == ST_TITLE || g->state == ST_INTRO || g->state == ST_FIGHT) &&
            (pad->down & WPAD_BUTTON_A) && !p->joined) {
            input_join(g, i); /* drop-in co-op: a late player joins the fight */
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
        if (g->boss->interact && g->boss->interact(g, i, p->x, p->y,
                (pad->ir_valid || p->manual_aim) && (pad->down & WPAD_BUTTON_A))) {
            p->ducking = p->charge = p->charge_ready = p->guns.plasma = 0;
            p->suppress_a = !!(pad->held & WPAD_BUTTON_A);
            continue;
        }
        Weapon w=p->guns.selected;
        /* Time Crisis personal duck (hold D-pad Down while pointing): 2x reload & dodges targeted hits */
        p->ducking = (pad->ir_valid && (pad->held & WPAD_BUTTON_DOWN)) ? 1 : 0;
        /* Wii Remote wrist flick / D-pad Down tap / off-screen tap triggers manual or Active Reload */
        int flick = (pad->accel_mag > 2.15f && p->shake_cd <= 0);
        if (flick) p->shake_cd = 0.35f;
        int aimed = pad->ir_valid || p->manual_aim;
        if (!aimed && (pad->held & WPAD_BUTTON_A)) p->suppress_a = 1;
        int offscreen_click = (!aimed && p->offscreen_t > 0.12f && (pad->down & WPAD_BUTTON_A));
        int down_tap = (pad->ir_valid && (pad->down & WPAD_BUTTON_DOWN));
        if (p->guns.reload[w] > 0 && (flick || down_tap || (pad->down & WPAD_BUTTON_A))) {
            weapons_try_active_reload(g, i);
            if (pad->held & WPAD_BUTTON_A) p->suppress_a = 1;
            pad->down &= ~WPAD_BUTTON_A;
        } else if (flick || down_tap || offscreen_click) {
            weapons_start_reload(g, i);
            if (offscreen_click) pad->down &= ~WPAD_BUTTON_A;
        }
        if (!aimed) {
            p->charge = p->charge_ready = p->guns.plasma = 0;
            continue;
        }
        int press=!p->suppress_a && (pad->down & WPAD_BUTTON_A);
        int firing=press || (!p->suppress_a && (pad->held & WPAD_BUTTON_A));
        if (!firing || p->ducking) p->guns.plasma=0;
        else if (w==W_PLASMA && p->guns.reload[w]<=0 && p->fire_cd<=.08f)
            p->guns.plasma=clampf(p->guns.plasma+dt/.25f,0,1);
        if (pad->down & WPAD_BUTTON_1) weapons_fire(g,i,LASER);
        else if (!p->ducking && firing && p->fire_cd<=0 && (w!=W_MEGA || press)) {
            weapons_fire(g,i,PRIMARY);
        }
        /* B: hold to charge, release for a big blast */
        if ((pad->held & WPAD_BUTTON_B) && !(pad->up & WPAD_BUTTON_B)) {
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
