/* Core game systems shared by every boss: projectiles, particles, popups,
 * damage, and the HUD. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wiiuse/wpad.h>
#include "game.h"

float frand(float a, float b) { return a + (b - a) * (rand() / (float)RAND_MAX); }
float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float boss_hp_frac(Game *g) { return g->boss_hp_max ? (float)g->boss_hp / g->boss_hp_max : 0; }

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

void game_particles(Game *g, float x, float y, int n, u32 color, float speed, float size, float grav) {
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < MAX_PARTS; i++) {
            Particle *p = &g->parts[i];
            if (p->life <= 0) {
                float a = frand(0, 2 * M_PI), s = frand(0.3f, 1.0f) * speed;
                p->x = x; p->y = y; p->vx = cosf(a) * s; p->vy = sinf(a) * s;
                p->max_life = p->life = frand(0.35f, 0.8f);
                p->size = size * frand(0.6f, 1.2f);
                p->color = color; p->grav = grav;
                break;
            }
        }
    }
}

void game_banner(Game *g, const char *msg, float secs) {
    strncpy(g->banner, msg, sizeof g->banner - 1);
    g->banner[sizeof g->banner - 1] = 0;
    g->banner_t = secs;
}

void game_shake(Game *g, float amount) {
    if (amount > g->shake) g->shake = amount;
}

void game_spark(Game *g, float x, float y, float size) {
    int slot = 0;
    for (int i = 0; i < MAX_SPARKS; i++) if (g->sparks[i].t <= 0) { slot = i; break; } else if (g->sparks[i].t < g->sparks[slot].t) slot = i;
    g->sparks[slot] = (Spark){x, y, 0.18f, size, frand(0, 6.28f)};
}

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
    }
}

void game_damage_team(Game *g, int amount, float x, float y) {
    if (g->state != ST_FIGHT) return;
    g->team_hp -= amount;
    if (g->team_hp < 0) g->team_hp = 0;
    g->team_flash = 0.35f;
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
            p->dz = dz; p->arc = arc; p->r = r; p->hp = hp; p->dmg = dmg;
            p->color = color;
            p->x = sx; p->y = sy; p->cur_r = r * 0.3f;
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
        if (!p->joined) continue;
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
 * incoming blob always protects the team. */
void game_resolve_shot(Game *g, int player, float x, float y, float r, int power) {
    Player *pl = &g->pl[player];
    pl->shots++;
    int hit = 0;
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        float rr = p->cur_r + r + 6;
        if ((p->x - x) * (p->x - x) + (p->y - y) * (p->y - y) < rr * rr) {
            p->hp -= power;
            hit = 1;
            game_particles(g, p->x, p->y, 6, p->color, 120, 4, 0);
            game_spark(g, p->x, p->y, 16);
            if (p->hp <= 0) {
                p->active = 0;
                pl->saves++;
                game_particles(g, p->x, p->y, 18, p->color, 220, 6, 200);
                game_popup(g, p->x, p->y, pl->color, "POP!");
            }
            if (r < 20) break; /* normal shots stop at the first blob */
        }
    }
    if (g->boss && g->state == ST_FIGHT && !g->boss_dead && (!hit || r >= 20)) {
        int h = g->boss->shoot(g, player, x, y, r, power);
        if (h == HIT_WEAK) { hit = 1; game_spark(g, x, y, power > 1 ? 46 : 20); }
        else if (h == HIT_ARMOR) {
            game_particles(g, x, y, 3, 0xC0C0C0FF, 90, 3, 0);
            if (rand() % 6 == 0) game_popup(g, x, y, 0xA0A0A0FF, "TINK");
        }
    }
    if (hit) pl->hits++;
    game_particles(g, x, y, power > 1 ? 24 : 5, pl->color, power > 1 ? 260 : 110, power > 1 ? 6 : 3, 0);
}

void game_update_systems(Game *g, float dt) {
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
                game_damage_team(g, p->dmg, p->x, p->y);
                add_splat(g, p->x, p->y, p->r * 1.6f, p->splat);
                game_particles(g, p->x, p->y, 20, p->color, 260, 7, 300);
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
    g->shake *= powf(0.02f, dt);
    if (g->shake < 0.3f) g->shake = 0;
}

void game_clear_systems(Game *g) {
    memset(g->proj, 0, sizeof g->proj);
    memset(g->parts, 0, sizeof g->parts);
    memset(g->pops, 0, sizeof g->pops);
    memset(g->splats, 0, sizeof g->splats);
    memset(g->sparks, 0, sizeof g->sparks);
    g->banner_t = 0;
}

void game_draw_projectiles(Game *g) {
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &g->proj[i];
        if (!p->active) continue;
        float r = p->cur_r;
        /* danger ring grows as it approaches */
        if (p->z > 0.55f) ring(p->x, p->y, r + 6 + 4 * sinf(g->time * 20), col_alpha(0xFF3030FF, (p->z - 0.55f) * 2), 3);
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
        disc(p->x, p->y, p->size * (0.4f + 0.6f * t), col_alpha(p->color, t));
    }
    for (int i = 0; i < MAX_SPARKS; i++) {
        Spark *s = &g->sparks[i];
        if (s->t <= 0) continue;
        float u = s->t / 0.18f;
        spr(SPR_SPARK, s->x, s->y, s->size * (1.4f - 0.6f * u), 1, s->ang, col_alpha(WHITE, 0.5f + 0.5f * u));
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *p = &g->pops[i];
        if (p->t > 0) text_c(p->x, p->y, 0.8f, col_alpha(p->color, p->t / 0.9f * 1.5f), "%s", p->msg);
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
