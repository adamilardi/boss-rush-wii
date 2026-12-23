#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "weapons.h"
#include "sound.h"

const WeaponSpec arsenal[W_COUNT] = {
    [W_DUAL]    = {"DUAL",    12,.14f,.75f,0xF7C55BFF},
    [W_RIFLE]   = {"RIFLE",   24,.095f,.90f,0x84E8A8FF},
    [W_SHOTGUN] = {"SHOTGUN",  5,.46f,.95f,0xFF983AFF},
    [W_GRENADE] = {"GRENADE",  6,.48f,1.05f,0xB4EE59FF},
    [W_PLASMA]  = {"PLASMA",   6,.20f,.90f,0xB785FFFF},
    [W_MINIGUN] = {"MINIGUN",  0,.055f,0,0xFF5E35FF},
    [W_MEGA]    = {"LASER",    0,.45f,0,0x59EFFFFF}
};

static int capacity(const Game *g,Weapon w) {
    if (w==W_DUAL && !g->boss->rail) return 0;
    return arsenal[w].capacity;
}

void weapons_reset(Player *p) {
    memset(&p->guns,0,sizeof p->guns);
    p->charge=p->fire_cd=p->flash=p->mega_beam_t=p->hit_marker=0;
    p->hit_kind=0;
    p->weapon_tag_t=0;
    p->streak=0; p->streak_t=0;
    p->charge_ready=0;
    for (int w=0;w<W_COUNT;w++) p->guns.rounds[w]=arsenal[w].capacity;
}

static void equip(Player *p,Weapon w) {
    p->guns.selected=w;
    p->guns.switch_t=.26f;
    p->weapon_tag_t=1.15f;
    p->guns.plasma=p->guns.recoil=p->charge=0;
    p->charge_ready=0;
    p->fire_cd=fmaxf(p->fire_cd,.14f);
    p->flash=0;
}

void weapons_cycle(Game *g,int i,int direction) {
    Player *p=&g->pl[i];
    equip(p,(p->guns.selected+W_COUNT+direction)%W_COUNT);
    sound_play_at(SFX_MENU,p->x);
}

void weapons_grant(Game *g,int i,Weapon w) {
    Player *p=&g->pl[i];
    equip(p,w);
    p->guns.rounds[w]=arsenal[w].capacity;
    p->guns.reload[w]=0;
    if (w==W_MINIGUN) { p->guns.heat=0; p->guns.overheated=0; }
    if (w==W_MEGA && p->mega<MEGA_MAX) p->mega++;
    sound_play_at(SFX_JOIN,p->x);
    game_popup(g,p->x,p->y-34,p->color,arsenal[w].name);
}

float weapon_grip_offset(const Game *g,Weapon w) {
    if (w==W_DUAL) return g->num_players==1?128:g->num_players==2?53:30;
    return g->num_players==1?82:0;
}

static void eject(const Game *g,Arsenal *a,int side) {
    a->shell=(a->shell+1)%5;
    a->shells[a->shell].age=.001f;
    a->shells[a->shell].side=side;
    a->shells[a->shell].offset=weapon_grip_offset(g,a->selected);
}

static void laser(Game *g,int i) {
    Player *p=&g->pl[i];
    p->mega--;
    p->mega_beam_t=.4f;
    p->beam_x=p->x; p->beam_y=p->y;
    game_rumble(g,i,.35f);
    game_shake(g,12);
    game_spark(g,p->x,p->y,70);
    game_particles(g,p->x,p->y,30,0x7FE8FFFF,340,6,0);
    game_resolve_shot(g,i,p->x,p->y,MEGA_RADIUS,MEGA_POWER);
}

int weapons_fire(Game *g,int i,Trigger trigger) {
    Player *p=&g->pl[i];
    Arsenal *a=&p->guns;
    Weapon w=trigger==LASER ? W_MEGA : a->selected;
    if (!p->joined || g->paused || g->state!=ST_FIGHT || g->boss_dead) return 0;
    if (trigger==PRIMARY && p->fire_cd>0) return 0;
    if (trigger==PRIMARY && g->boss->pickup && g->boss->pickup(g,i,p->x,p->y)) return 1;
    if (a->reload[a->selected]>0 || (a->selected==W_MINIGUN && a->overheated)) {
        if (trigger!=PRIMARY) sound_play_at(SFX_TINK,p->x);
        return 0;
    }
    if (trigger!=CHARGED && w==W_MEGA && !p->mega) {
        game_popup(g,p->x,p->y-24,0xFF8080FF,"LASER EMPTY");
        sound_play_at(SFX_TINK,p->x);
        p->fire_cd=.34f;
        return 0;
    }
    if (trigger==PRIMARY && w==W_PLASMA && a->plasma<1) return 0;

    static const Sound sounds[]={SFX_SHOT,SFX_RIFLE,SFX_SCATTER,SFX_LAUNCH,SFX_PLASMA,SFX_SPIN,SFX_MEGA};
    sound_play_at(trigger==CHARGED ? SFX_CHARGE : sounds[w],p->x);
    if (trigger!=LASER && capacity(g,w) && --a->rounds[w]==0) {
        a->reload[w]=arsenal[w].reload;
        sound_play_at(SFX_RELOAD,p->x);
    }
    a->recoil=1;
    a->aim_x=p->x; a->aim_y=p->y;
    a->fired=trigger==CHARGED ? W_PLASMA : w;
    a->plasma=0;
    p->flash=.066f;
    p->fire_cd=fmaxf(p->fire_cd,trigger==CHARGED ? .22f : arsenal[w].interval);
    if (trigger==CHARGED) {
        game_rumble(g,i,.12f);
        game_shake(g,4);
        game_resolve_shot(g,i,p->x,p->y,42,6);
        return 1;
    }
    switch (w) {
    case W_DUAL:
        a->hand^=1;
        eject(g,a,a->hand?1:-1);
        game_resolve_shot(g,i,p->x,p->y,7,1);
        break;
    case W_RIFLE:
        eject(g,a,1);
        game_resolve_shot(g,i,p->x,p->y,8,2);
        break;
    case W_SHOTGUN:
        eject(g,a,1);
        game_shotgun(g,i,p->x,p->y);
        game_rumble(g,i,.11f);
        break;
    case W_GRENADE:
        a->grenade_t=.18f;
        a->grenade_x=p->x; a->grenade_y=p->y;
        game_rumble(g,i,.09f);
        break;
    case W_PLASMA:
        /* Wide shots pierce incoming projectiles and blast behind cover. */
        game_resolve_shot(g,i,p->x,p->y,40,8);
        game_rumble(g,i,.10f);
        break;
    case W_MINIGUN:
        a->hand^=1;
        eject(g,a,1);
        game_resolve_shot(g,i,p->x+frand(-8,8),p->y+frand(-6,6),8,a->hand?2:1);
        a->heat=fminf(1,a->heat+.032f);
        if (a->heat>=1) { a->overheated=1; sound_play_at(SFX_VENT,p->x); }
        break;
    case W_MEGA: laser(g,i); break;
    default: break;
    }
    return 1;
}

/* Attract mode shows different loadouts without exhausting the laser or
 * leaving a bot stuck holding an uncharged plasma cannon. */
void weapons_bot(Game *g,int i,float dt,int on_target) {
    if (g->state!=ST_FIGHT || g->boss_dead || g->paused) return;
    Player *p=&g->pl[i];
    Arsenal *a=&p->guns;
    if (a->selected==W_MEGA && p->mega<=0) weapons_cycle(g,i,1);
    if (a->selected==W_PLASMA && a->reload[W_PLASMA]<=0 && p->fire_cd<=0)
        a->plasma=clampf(a->plasma+dt/.25f,0,1);
    if (on_target && p->fire_cd<=0 && rand()%3==0 && weapons_fire(g,i,PRIMARY))
        p->fire_cd=fmaxf(p->fire_cd,.224f);
}

void weapons_update(Game *g,float dt) {
    if (g->paused) return;
    for (int i=0;i<MAX_PLAYERS;i++) {
        Player *p=&g->pl[i];
        if (!p->joined) continue;
        Arsenal *a=&p->guns;
        for (int w=0;w<W_COUNT;w++) {
            if (a->reload[w]<=0) continue;
            a->reload[w]-=dt;
            if (a->reload[w]<=0) {
                a->rounds[w]=arsenal[w].capacity;
                if (w==(int)a->selected) game_rumble(g,i,.06f);
            }
        }
        if (a->selected==W_MINIGUN)
            a->spin=fmodf(a->spin+dt*(3+18*a->recoil),6.283185f);
        if (a->overheated || a->selected!=W_MINIGUN || p->fire_cd<=0) {
            a->heat=fmaxf(0,a->heat-dt*(a->overheated?.75f:.50f));
            if (a->heat==0) a->overheated=0;
        }
        a->recoil=fmaxf(0,a->recoil-dt*6);
        a->switch_t=fmaxf(0,a->switch_t-dt);
        for (int j=0;j<5;j++) if (a->shells[j].age>0) {
            a->shells[j].age+=dt;
            if (a->shells[j].age>.44f) a->shells[j].age=0;
        }
        a->blast=fmaxf(0,a->blast-dt);
        if (a->grenade_t>0 && g->state==ST_FIGHT && !g->boss_dead) {
            a->grenade_t-=dt;
            if (a->grenade_t<=0) {
                a->blast=.32f;
                sound_play_at(SFX_BLAST,a->grenade_x);
                game_shake(g,8);
                game_spray(g,a->grenade_x,a->grenade_y,24,0xFFA245FF,260,44,PK_STREAK);
                game_resolve_shot(g,i,a->grenade_x,a->grenade_y,88,9);
            }
        }
    }
}

void weapons_hud(const Game *g,int i,float x,float y) {
    const Player *p=&g->pl[i];
    const Arsenal *a=&p->guns;
    Weapon w=a->selected;
    const WeaponSpec *s=&arsenal[w];
    const char *label=a->overheated && w==W_MINIGUN ? "COOLING" : a->reload[w]>0 ? "RELOAD" : s->name;
    text_c(x+63,y+20,.42f,s->accent,"%s",label);
    int n=capacity(g,w);
    if (n) magazine(x+30,y+35,66,a->rounds[w],n,a->reload[w]/s->reload,p->color);
    else if (w==W_MINIGUN) {
        rect(x+30,y+35,66,5,0x425068FF);
        rect(x+30,y+35,66*a->heat,5,a->heat>.72f?0xFF4422FF:0xFFC340FF);
    } else if (w==W_MEGA) magazine(x+30,y+35,66,p->mega,MEGA_MAX,0,s->accent);
    else rect(x+30,y+36,66,3,p->color);
}
