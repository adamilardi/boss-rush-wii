/* Core game systems shared by every boss: projectiles, particles, popups,
 * damage, and the HUD. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wiiuse/wpad.h>
#include "game.h"
#include "sound.h"
#include "weapons.h"

float frand(float a, float b) { return a + (b - a) * (rand() / (float)RAND_MAX); }
float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float boss_hp_frac(Game *g) { return g->boss_hp_max ? (float)g->boss_hp / g->boss_hp_max : 0; }
int game_team_hp_max(const Game *g) { return g->team_hp_max > 0 ? g->team_hp_max : TEAM_HP_MAX; }

void game_popup(Game *g, float x, float y, u32 color, const char *msg) {
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *p = &g->pops[i];
        if (p->t <= 0) {
            p->x = x; p->y = y; p->t = 0.9f; p->color = color;
            strncpy(p->msg, msg, sizeof p->msg - 1);
            p->msg[sizeof p->msg - 1] = 0;
            return;
        }
    }
}

static Particle *last_part;
void game_particles(Game *g, float x, float y, int n, u32 color, float speed, float size, float grav) {
    game_particles_k(g, x, y, n, color, speed, size, grav, PK_DISC);
}

void game_particles_k(Game *g, float x, float y, int n, u32 color, float speed, float size, float grav, int kind) {
    if (g->num_players >= 4 && n > 3) n = (n + 1) / 2;
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < MAX_PARTS; i++) {
            Particle *p = &g->parts[i];
            if (p->life <= 0) {
                float a = frand(0, 2 * M_PI), s = frand(0.3f, 1.0f) * speed;
                p->x = x; p->y = y; p->vx = cosf(a) * s; p->vy = sinf(a) * s;
                p->max_life = p->life = frand(0.35f, 0.8f);
                p->size = size * frand(0.6f, 1.2f);
                p->color = color; p->grav = grav; p->kind = kind;
                last_part = p;
                break;
            }
        }
    }
}

void game_spray(Game *g, float x, float y, int n, u32 color, float speed, float spread, int kind) {
    if (g->num_players >= 4 && n > 3) n = (n + 1) / 2;
    for (int k = 0; k < n; k++) {
        last_part = NULL;
        game_particles_k(g, x + frand(-spread, spread) * 0.3f, y, 1, color, speed, kind == PK_DROP ? 5 : 4, 520, kind);
        if (!last_part) return;
        float a = -1.5708f + frand(-0.55f, 0.55f) * (spread > 0 ? 1 : 0), s = frand(0.5f, 1.0f) * speed;
        last_part->vx = cosf(a) * s; last_part->vy = sinf(a) * s;
        last_part->max_life = last_part->life = frand(0.5f, 0.9f);
    }
}

void game_hitstop(Game *g, float secs) {
    if (g->calm_mode || g->state != ST_FIGHT || g->hitstop_cd > 0) return;
    if (secs > 0.12f) secs = 0.12f;
    if (g->num_players >= 3 && secs < .1f) secs *= .6f;
    if (secs > g->hitstop) g->hitstop = secs;
    g->hitstop_cd = 0.3f + secs;
}

void game_rumble(Game *g, int player, float secs) {
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined && (player < 0 || player == i) && g->pl[i].rumble_t < secs) g->pl[i].rumble_t = secs;
}

void game_rumble_pattern(Game *g, int player, u16 mask) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (g->pl[i].joined && (player < 0 || player == i)) {
            if (g->pl[i].rumble_mask > mask) continue;
            g->pl[i].rumble_mask = mask;
            g->pl[i].rumble_step = 0;
        }
    }
}

void game_add_overdrive(Game *g, float amount) {
    if (g->state != ST_FIGHT || g->boss_dead || amount <= 0) return;
    if (g->overdrive_t > 0) return;
    if (g->num_players > 1) amount /= 1 + .25f * (g->num_players - 1);
    g->overdrive = clampf(g->overdrive + amount, 0, 100);
    if (g->overdrive >= 100.0f) {
        g->overdrive = 0;
        g->overdrive_t = 6.0f;
        sound_play(SFX_OVERDRIVE);
        game_rumble_pattern(g, -1, 0b111001111);
        game_banner(g, "OVERDRIVE! FREE PRIMARY AMMO", 2.0f);
        for (int i = 0; i < MAX_PLAYERS; i++) {
            Player *p = &g->pl[i];
            if (!p->joined) continue;
            for (int w = 0; w < W_COUNT; w++) {
                p->guns.reload[w] = 0;
                p->guns.reload_fumbled[w] = 0;
                p->guns.rounds[w] = arsenal[w].capacity;
            }
            p->guns.heat = 0;
            p->guns.overheated = 0;
        }
    }
}

void game_add_score(Game *g, int player, int pts, float x, float y, const char *tag) {
    if (pts <= 0 || g->state != ST_FIGHT) return;
    int mult = g->chain >= 24 ? 4 : g->chain >= 12 ? 3 : g->chain >= 5 ? 2 : 1;
    if (g->overdrive_t > 0) mult *= 2;
    int total = pts * mult;
    g->score += total;
    if (player >= 0 && player < MAX_PLAYERS) g->pl[player].score += total;
    if (tag && tag[0]) game_popup(g, x, y, 0xFFE860FF, tag);
}

void game_buddy_save(Game *g, int saver, int saved, float x, float y) {
    if (saver < 0 || saved < 0 || saver == saved || saved >= MAX_PLAYERS) return;
    Player *sp = &g->pl[saved];
    if (!sp->joined || (!sp->connected && !sp->bot)) return;
    weapons_refill(sp);
    game_add_score(g, saver, 300, x, y - 24, "BUDDY SAVE!");
    game_add_overdrive(g, 14.0f);
    game_particles_k(g, x, y, 10, 0x70FFE8FF, 240, 4, 60, PK_STAR);
    sound_play_at(SFX_CROSSFIRE, x);
}

void game_warn(Game *g) {
    if (g->warn_cd <= 0) { sound_play(SFX_WARN); g->warn_cd = 0.5f; }
}

void game_banner(Game *g, const char *msg, float secs) {
    strncpy(g->banner, msg, sizeof g->banner - 1);
    g->banner[sizeof g->banner - 1] = 0;
    g->banner_t = secs;
}

void game_shake(Game *g, float amount) {
    if (g->calm_mode) amount *= 0.25f;
    if (amount > g->shake) g->shake = amount;
}

void game_fx(Game *g, int sprite, float x, float y, float size, float life) {
    int slot = 0;
    for (int i = 0; i < MAX_SPARKS; i++) if (g->sparks[i].t <= 0) { slot = i; break; } else if (g->sparks[i].t < g->sparks[slot].t) slot = i;
    g->sparks[slot] = (Spark){x, y, life, size, sprite == SPR_SPARK ? frand(0, 6.28f) : 0, life, sprite};
}
void game_spark(Game *g, float x, float y, float size) { game_fx(g, SPR_SPARK, x, y, size, 0.18f); }

void game_damage_boss(Game *g, int player, int amount, float x, float y) {
    if (g->boss_dead || amount <= 0 || g->state != ST_FIGHT) return;
    g->boss_hp -= amount;
    g->boss_hit_flash = 0.08f;
    if (player >= 0 && player < MAX_PLAYERS) g->pl[player].damage += amount;
    char buf[12];
    snprintf(buf, sizeof buf, "%d", amount);
    game_popup(g, x + frand(-8, 8), y - 10, amount >= 10 ? 0xFFE040FF : WHITE, buf);
    if (g->boss_hp <= 0) {
        g->boss_hp = 0;
        g->boss_dead = 1;
        g->hitstop_cd = 0;
        game_hitstop(g, 0.12f);   /* the killing blow lands hard */
        game_rumble(g, -1, 0.45f);
        game_shake(g, 14);
    }
}

void game_damage_team(Game *g, int amount, float x, float y) {
    if (g->state != ST_FIGHT) return;
    if (g->difficulty == DIFF_FAMILY) {
        amount = (int)(amount * 0.65f + 0.5f);
        if (amount < 1) amount = 1;
    } else if (g->difficulty == DIFF_ARCADE) {
        amount = (int)(amount * 1.35f + 0.5f);
    }
    sound_play_at(SFX_DAMAGE, x);
    g->team_hp -= amount;
    if (g->team_hp < 0) g->team_hp = 0;
    g->chain = 0;
    g->chain_t = 0;
    g->team_flash = g->calm_mode ? 0.1f : 0.35f;
    game_shake(g, 10);
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (g->pl[i].joined) g->pl[i].rumble_t = 0.25f;
    char buf[12];
    snprintf(buf, sizeof buf, "-%d", amount);
    game_popup(g, x, y - 20, 0xFF4040FF, buf);
}

Proj *game_spawn_proj(Game *g, float sx, float sy, float tx, float ty, float dz,
                      float arc, float r, int hp, int dmg, u32 color) {
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) {
            memset(p, 0, sizeof *p);
            p->active = 1;
            p->sx = sx; p->sy = sy; p->tx = tx; p->ty = ty;
            float dscale = g->difficulty == DIFF_FAMILY ? 0.85f : g->difficulty == DIFF_ARCADE ? 1.12f : 1.0f;
            p->dz = dz * dscale; p->arc = arc; p->r = r; p->hp = hp; p->dmg = dmg;
            p->color = color;
            p->x = sx; p->y = sy; p->cur_r = r * 0.3f;
            p->target_pl = -1;
            return p;
        }
    }
    return NULL;
}

int game_nearest_player(Game *g, float x, float y, float *px, float *py) {
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->joined || (!p->connected && !p->bot)) continue;
        float d = (p->x - x) * (p->x - x) + (p->y - y) * (p->y - y);
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) { *px = g->pl[best].x; *py = g->pl[best].y; }
    return best;
}

static void add_splat(Game *g, float x, float y, float r, u32 color) {
    int slot = 0;
    float oldest = 1e9f;
    for (int i = 0; i < MAX_SPLATS; i++) {
        if (g->splats[i].t <= 0) { slot = i; break; }
        if (g->splats[i].t < oldest) { oldest = g->splats[i].t; slot = i; }
    }
    g->splats[slot] = (Splat){x, y, r, 2.5f, color};
}

/* Called by main for every shot. Projectiles are checked first so shooting an
 * incoming blob always protects the team. Returns hit kind (HIT_* or 4=mega). */
static int resolve_ray(Game *g, int player, float x, float y, float r, int power, int *credited) {
    Player *pl = &g->pl[player];

    int hit = HIT_NONE;
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        float rr = p->cur_r + r + 6;
        if ((p->x - x) * (p->x - x) + (p->y - y) * (p->y - y) < rr * rr) {
            p->hp -= power;
            hit = HIT_SIDE_TARGET;
            game_particles(g, p->x, p->y, 6, p->color, 120, 4, 0);
            game_spark(g, p->x, p->y, 16);
            if (p->hp <= 0) {
                int aimed_at = p->target_pl;
                p->active = 0;
                pl->saves++;
                if (!*credited) {
                    *credited = 1;
                    g->chain++;
                    g->chain_t = 3.5f;
                    game_add_score(g, player, 100, p->x, p->y, NULL);
                    game_add_overdrive(g, 4.0f);
                }
                sound_play_at(SFX_POP, p->x);
                game_particles(g, p->x, p->y, 12, p->color, 220, 6, 200);
                game_particles_k(g, p->x, p->y, 8, p->color, 300, 4, 300, PK_STREAK);
                game_spark(g, p->x, p->y, p->cur_r * 1.6f + 10);
                if (aimed_at >= 0 && aimed_at != player)
                    game_buddy_save(g, player, aimed_at, p->x, p->y);
                else
                    game_popup(g, p->x, p->y, pl->color, "POP!");
            }
            if (r < 20) break; /* normal shots stop at the first blob */
        }
    }
    if (g->boss && g->state == ST_FIGHT && !g->boss_dead && (!hit || r >= 20)) {
        int h = g->boss->shoot(g, player, x, y, r, power);
        if (h == HIT_WEAK || h == HIT_SIDE_TARGET || h == HIT_FLOOR_WEAK) {
            int is_crit = (h == HIT_WEAK || h == HIT_FLOOR_WEAK);
            hit = (is_crit && r >= MEGA_RADIUS) ? HIT_MEGA : (is_crit ? HIT_WEAK : HIT_SIDE_TARGET);
            if (h == HIT_WEAK && r >= MEGA_RADIUS) { /* mega laser: flat boss bonus */
                game_damage_boss(g, player, MEGA_BONUS_DMG, x, y);
                game_popup(g, x, y - 34, 0x7FE8FFFF, "MEGA!");
                game_shake(g, 8);
            }
            if (*credited) return hit;
            *credited = 1;
            /* Co-op CROSSFIRE bonus when two teammates strike within 0.45 s.
             * Direct boss-bar bonus applies only on HIT_WEAK so stages with
             * side-target HP floors (Pizza Panic, Bagel Invasion, rail walks)
             * cannot be drained past their act thresholds. */
            if (g->num_players > 1 && g->last_hit_t > 0 && g->last_hit_player >= 0 &&
                g->last_hit_player != player &&
                hypotf(x - g->last_hit_x, y - g->last_hit_y) <= 90 && g->crossfire_cd <= 0 && !g->boss_dead) {
                g->crossfire_cd = 2.8f;
                int bonus = (h == HIT_WEAK && g->boss_hp > 12) ? 10 : 0;
                if (bonus > 0) game_damage_boss(g, player, bonus, x, y - 16);
                game_add_score(g, player, 250, x, y - 36, "CROSSFIRE!");
                game_add_overdrive(g, 12.0f);
                game_particles_k(g, x, y, 10, 0xFFE854FF, 280, 4, 60, PK_STAR);
                sound_play_at(SFX_CROSSFIRE, x);
            }
            g->last_hit_player = player;
            g->last_hit_x = x; g->last_hit_y = y;
            g->last_hit_t = 0.45f;
            g->chain++;
            g->chain_t = 3.5f;
            if (g->chain == 5 || g->chain == 12 || g->chain == 24)
                sound_play_pitched(SFX_CHAIN_UP, x, 1.0f + g->chain * 0.012f);
            game_add_score(g, player, is_crit ? 60 : 35, x, y, NULL);
            game_add_overdrive(g, is_crit ? 0.8f : 0.45f);
            if (g->hit_cd <= 0) { sound_play_at(SFX_HIT, x); g->hit_cd = 0.07f; }
            int heavy = (power >= 6);
            game_spark(g, x, y, heavy ? 46 : (power > 1 ? 24 : 20));
            game_particles_k(g, x, y, heavy ? 10 : 4, 0xFFF0A0FF, heavy ? 340 : 220, 3, 0, PK_STREAK);
            if (heavy) { game_hitstop(g, 0.07f); game_rumble(g, player, 0.12f); }
        }
        else if (h == HIT_ARMOR) {
            if (!hit) hit = HIT_ARMOR;
            game_particles(g, x, y, 3, 0xC0C0C0FF, 90, 3, 0);
            if (rand() % 6 == 0) { game_popup(g, x, y, 0xA0A0A0FF, "TINK"); sound_play_at(SFX_TINK, x); }
        }
    }
    return hit;
}

static void record_hit_feedback(Game *g, Player *pl, int kind, float x, float y) {
    if (kind == HIT_WEAK || kind == HIT_SIDE_TARGET || kind == HIT_FLOOR_WEAK || kind == HIT_MEGA) {
        pl->hits++;
        pl->hit_marker = kind == HIT_MEGA ? 0.22f : 0.14f;
        pl->hit_kind = kind;
        pl->streak++;
        pl->streak_t = 2.6f;
        if (pl->streak >= 5 && pl->streak % 5 == 0) {
            char sbuf[24];
            snprintf(sbuf, sizeof sbuf, "%dx STREAK!", pl->streak);
            game_popup(g, x, y - 28, 0xFFE860FF, sbuf);
        }
    } else if (kind == HIT_ARMOR) {
        pl->hit_marker = 0.09f;
        pl->hit_kind = HIT_ARMOR;
    } else {
        pl->streak = 0;
        pl->streak_t = 0;
    }
}

void game_resolve_shot(Game *g,int player,float x,float y,float r,int power) {
    Player *pl=&g->pl[player];
    g->trigger_damage = 0;
    pl->shots++;
    int credited=0;
    int kind=resolve_ray(g,player,x,y,r,power,&credited);
    record_hit_feedback(g, pl, kind, x, y);
    int heavy = (power >= 6);
    game_particles(g, x, y, heavy ? 22 : (power > 1 ? 8 : 5), pl->color, heavy ? 260 : 120, heavy ? 6 : 3, 0);
}

/* Five independent pellet paths count as one trigger pull for accuracy. */
void game_shotgun(Game *g,int player,float x,float y,int gold) {
    Player *pl=&g->pl[player];
    g->trigger_damage = 0;
    pl->shots++;
    int best=HIT_NONE, credited=0;
    for (int k=-2;k<=2 && !g->boss_dead;k++) {
        float dx=k*17, dy=k==0 ? 0 : (abs(k)==1 ? -9 : 7);
        int pp = (k == 0 ? 2 : 1) + (gold ? 1 : 0);
        int h=resolve_ray(g,player,x+dx,y+dy,8,pp,&credited);
        if (h==HIT_MEGA || (h==HIT_WEAK && best!=HIT_MEGA) || (h==HIT_SIDE_TARGET && best!=HIT_MEGA && best!=HIT_WEAK) || (h==HIT_ARMOR && best==HIT_NONE))
            best=h;
        game_particles(g,x+dx,y+dy,4,gold ? 0xFFE860FF : 0xFFD591FF,130,3.5f,0);
    }
    record_hit_feedback(g, pl, best, x, y);
}

void game_update_systems(Game *g, float dt) {
    weapons_update(g,dt);
    for (int i=0;i<MAX_PLAYERS;i++) {
        Player *p = &g->pl[i];
        if (p->hit_marker>0) p->hit_marker-=dt;
        if (p->weapon_tag_t>0) p->weapon_tag_t-=dt;
        p->duck_anim = lerpf(p->duck_anim, p->ducking ? 1.0f : 0.0f, clampf(dt * 16.0f, 0, 1));
        if (p->streak_t>0) {
            p->streak_t-=dt;
            if (p->streak_t<=0) p->streak=0;
        }
    }
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        p->z += p->dz * dt;
        p->spin += dt * 4;
        float z = p->z > 1 ? 1 : p->z;
        p->x = lerpf(p->sx, p->tx, z);
        p->y = lerpf(p->sy, p->ty, z) - sinf(z * M_PI) * p->arc;
        p->cur_r = p->r * (0.25f + 0.75f * z * z);
        if (p->z >= 1) {
            p->active = 0;
            if (g->state == ST_FIGHT) {
                if (p->target_pl >= 0 && p->target_pl < MAX_PLAYERS &&
                    g->pl[p->target_pl].joined && g->pl[p->target_pl].ducking) {
                    sound_play_at(SFX_MENU, p->x);
                    game_popup(g, p->x, p->y - 14, 0x70FFE8FF, "DODGED!");
                    game_add_score(g, p->target_pl, 150, p->x, p->y, NULL);
                    game_add_overdrive(g, 8.0f);
                } else {
                    game_damage_team(g, p->dmg, p->x, p->y);
                    add_splat(g, p->x, p->y, p->r * 1.6f, p->splat);
                    game_particles(g, p->x, p->y, 14, p->color, 260, 7, 300);
                    game_particles_k(g, p->x, p->y, 10, p->color, 380, 4, 400, p->splat && ((p->splat >> 8) & 0xFF) > ((p->splat >> 24) & 0xFF) ? PK_DROP : PK_STREAK);
                }
            }
        }
    }
    for (int i = 0; i < MAX_PARTS; i++) {
        Particle *p = &g->parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        p->vy += p->grav * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (g->pops[i].t > 0) { g->pops[i].t -= dt; g->pops[i].y -= 40 * dt; }
    }
    for (int i = 0; i < MAX_SPLATS; i++)
        if (g->splats[i].t > 0) g->splats[i].t -= dt;
    for (int i = 0; i < MAX_SPARKS; i++)
        if (g->sparks[i].t > 0) g->sparks[i].t -= dt;
    if (g->banner_t > 0) g->banner_t -= dt;
    if (g->team_flash > 0) g->team_flash -= dt;
    if (g->boss_hit_flash > 0) g->boss_hit_flash -= dt;
    if (g->hitstop_cd > 0) g->hitstop_cd -= dt;
    if (g->warn_cd > 0) g->warn_cd -= dt;
    if (g->hit_cd > 0) g->hit_cd -= dt;
    if (g->last_hit_t > 0) { g->last_hit_t -= dt; if (g->last_hit_t <= 0) g->last_hit_player = -1; }
    if (g->crossfire_cd > 0) g->crossfire_cd -= dt;
    if (g->chain_t > 0) { g->chain_t -= dt; if (g->chain_t <= 0) g->chain = 0; }
    if (g->overdrive_t > 0) { g->overdrive_t -= dt; if (g->overdrive_t < 0) g->overdrive_t = 0; }
    if (g->fade_t > 0) g->fade_t = fmaxf(0, g->fade_t - dt * 2.6f);
    if (g->heal_flash > 0) g->heal_flash -= dt;
    g->shake *= powf(0.02f, dt);
    if (g->shake < 0.3f) g->shake = 0;
}

void game_clear_systems(Game *g) {
    for (int i=0;i<MAX_PLAYERS;i++) weapons_reset(&g->pl[i]);
    g->stage_failed = 0;
    memset(g->proj, 0, sizeof g->proj);
    memset(g->parts, 0, sizeof g->parts);
    memset(g->pops, 0, sizeof g->pops);
    memset(g->splats, 0, sizeof g->splats);
    memset(g->sparks, 0, sizeof g->sparks);
    g->banner_t = 0;
    g->hitstop = g->hitstop_cd = 0;
    g->warn_cd = g->hit_cd = 0;
    g->last_hit_player = -1;
    g->last_hit_t = g->crossfire_cd = 0;
    g->chain = 0;
    g->chain_t = 0;
    g->overdrive_t = 0;
}

void game_draw_projectiles(Game *g) {
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        float r = p->cur_r;
        /* 3-stage danger ring escalates amber -> urgent flashing red (+ double ring for heavy) */
        if (p->z > 0.40f) {
            int urgent = p->z > 0.72f;
            float pulse = urgent ? 4 * sinf(g->time * 24) : 2 * sinf(g->time * 12);
            u32 rc = urgent ? 0xFF3030FF : 0xFFB838FF;
            float ra = clampf((p->z - 0.40f) * 1.8f, 0.25f, 1.0f);
            ring(p->x, p->y, r + 6 + pulse, col_alpha(rc, ra), urgent ? 3 : 2);
            if (p->target_pl >= 0 && g->num_players > 1)
                text_c(p->x, p->y - r - 27, .48f, g->pl[p->target_pl].color, "P%d", p->target_pl + 1);
            if (p->dmg >= 8)
                ring(p->x, p->y, r + 13 - pulse * 0.5f, col_alpha(urgent ? WHITE : 0xFF6038FF, ra * 0.85f), 2);
        }
        if (p->kind && g->boss && g->boss->draw_proj) { g->boss->draw_proj(g, p); continue; }
        /* default projectile: Kraken ink, or a water spout when it splashes water */
        int water = p->splat && ((p->splat >> 8) & 0xFF) > ((p->splat >> 24) & 0xFF);
        ellipse(p->x + r * 0.2f, p->y + r * 0.35f, r * 0.9f, r * 0.6f, 0x00000050);
        spr(water ? SPR_SPOUT : SPR_INK, p->x, p->y, r * 1.25f, 1, water ? -p->spin * 1.5f : sinf(p->spin) * 0.3f, WHITE);
    }
}

void game_draw_particles(Game *g) {
    for (int i = 0; i < MAX_PARTS; i++) {
        Particle *p = &g->parts[i];
        if (p->life <= 0) continue;
        float t = p->life / p->max_life;
        float sz = p->size * (0.4f + 0.6f * t);
        u32 c = col_alpha(p->color, t);
        switch (p->kind) {
        case PK_STREAK: /* motion-stretched: a smear along the velocity */
            thick_line(p->x, p->y, p->x - p->vx * 0.03f, p->y - p->vy * 0.03f, sz, c);
            break;
        case PK_DROP: { /* water drop: streak tail, bright head */
            thick_line(p->x, p->y, p->x - p->vx * 0.025f, p->y - p->vy * 0.025f, sz * 0.8f, col_alpha(0xBFE8FFFF, t * 0.8f));
            glow(p->x,p->y,sz*2,col_alpha(0x9BDBFFFF,t*.5f));
            disc(p->x, p->y, sz * 0.75f, col_alpha(WHITE, t));
            break;
        }
        case PK_STAR:
            spr(SPR_SPARK, p->x, p->y, sz * 1.6f, 1, p->life * 9, c);
            break;
        default:
            disc(p->x, p->y, sz, c);
        }
    }
    for (int i = 0; i < MAX_SPARKS; i++) {
        Spark *s = &g->sparks[i];
        if (s->t <= 0) continue;
        float u = s->t / s->life;  /* 1 -> 0 */
        if (s->id == SPR_SPARK) glow(s->x,s->y,s->size*(1.9f-u*.7f),col_alpha(0xFFDA7FFF,u*.84f));
        if (s->id == SPR_SPARK) spr(SPR_SPARK, s->x, s->y, s->size * (1.4f - 0.6f * u), 1, s->ang, col_alpha(WHITE, 0.5f + 0.5f * u));
        else { /* splash-style: pops up fast (ease-out), widens, fades */
            float e = 1 - u, grow = 1 - (1 - e) * (1 - e) * (1 - e);
            spr_xy(s->id, s->x, s->y, s->size * (0.7f + 0.5f * grow), s->size * (0.4f + 0.8f * grow) * (u < 0.3f ? u / 0.3f * 0.5f + 0.5f : 1), 0,
                   col_alpha(WHITE, clampf(u * 2, 0, 1)));
        }
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *p = &g->pops[i];
        if (p->t > 0) {
            /* pops in oversized and settles, then fades out in the last third */
            float u = clampf(p->t / 0.9f, 0, 1);
            float zoom = (strlen(p->msg)>3 ? .59f : .74f) * (1+.28f*u*u);
            float pad = 10 + text_width(p->msg,zoom)*.5f;
            float a = p->t > 0.3f ? 1.0f : p->t / 0.3f;
            text_c(clampf(p->x,pad-view_margin,640+view_margin-pad),p->y, zoom, col_alpha(p->color, a), "%s", p->msg);
        }
    }
}

void game_draw_splats(Game *g) {
    for (int i = 0; i < MAX_SPLATS; i++) {
        Splat *s = &g->splats[i];
        if (s->t <= 0) continue;
        float a = clampf(s->t / 1.0f, 0, 1) * 0.92f;
        u32 c = s->color;
        int id = SPR_SPLAT_INK;
        if (c) {
            int r = (c >> 24) & 0xFF, gg = (c >> 16) & 0xFF, b = (c >> 8) & 0xFF;
            id = b > r && b > gg - 10 ? SPR_SPLAT_WATER : SPR_SPLAT_DUST;
            a *= clampf((c & 0xFF) / 160.0f + 0.35f, 0, 1);
        }
        float grow = 1 + (2.5f - s->t) * 0.08f;
        spr(id, s->x, s->y + (2.5f - s->t) * 6, s->r * 1.3f * grow, 1, i * 1.3f, col_alpha(WHITE, a));
    }
}

int diff_team_hp(int d) {
    return d == DIFF_FAMILY ? 140 : d == DIFF_ARCADE ? 80 : TEAM_HP_MAX;
}
float diff_boss_hp_scale(int d) {
    return d == DIFF_FAMILY ? 0.85f : d == DIFF_ARCADE ? 1.15f : 1.0f;
}
int diff_rush_heal(int d) {
    return d == DIFF_FAMILY ? 45 : d == DIFF_ARCADE ? 20 : 30;
}

void game_award_mega(Game *g) {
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
}
