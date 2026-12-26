#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "weapons.h"
#include "sound.h"

const WeaponSpec arsenal[W_COUNT] = {
    [W_DUAL]    = {"DUAL",    12,.110f,.60f,0xF7C55BFF},
    [W_RIFLE]   = {"RIFLE",   24,.135f,.90f,0x84E8A8FF},
    [W_SHOTGUN] = {"SHOTGUN",  5,.460f,.95f,0xFF983AFF},
    [W_GRENADE] = {"GRENADE",  6,.480f,1.05f,0xB4EE59FF},
    [W_PLASMA]  = {"PLASMA",   6,.200f,.90f,0xB785FFFF},
    [W_MINIGUN] = {"MINIGUN",  0,.055f,0,0xFF5E35FF},
    [W_MEGA]    = {"LASER",    0,.450f,0,0x59EFFFFF}
};

static int capacity(const Game *g,Weapon w) {
    if (w==W_DUAL && (!g->boss || !g->boss->rail)) return 0;
    return arsenal[w].capacity;
}

void weapons_refill(Player *p) {
    Weapon w = p->guns.selected;
    p->guns.reload[w] = 0;
    p->guns.reload_fumbled[w] = 0;
    p->guns.rounds[w] = arsenal[w].capacity;
    if (w == W_MINIGUN) {
        p->guns.heat = 0;
        p->guns.overheated = 0;
    }
}

void weapons_reset(Player *p) {
    memset(&p->guns,0,sizeof p->guns);
    p->charge=p->fire_cd=p->flash=p->mega_beam_t=p->hit_marker=0;
    p->hit_kind=0;
    p->weapon_tag_t=0;
    p->streak=0; p->streak_t=0;
    p->charge_ready=0;
    p->ducking=0;
    p->duck_anim=0;
    for (int w=0;w<W_COUNT;w++) p->guns.rounds[w]=arsenal[w].capacity;
}

void weapons_refill_keep_selected(Player *p) {
    Weapon keep = p->guns.selected;
    weapons_reset(p);
    if (keep < W_COUNT) p->guns.selected = keep;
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
    weapons_refill(p);
    if (w==W_MEGA && p->mega<MEGA_MAX) p->mega++;
    sound_play_at(SFX_JOIN,p->x);
    game_popup(g,p->x,p->y-34,p->color,arsenal[w].name);
}

void weapons_grant_overclock(Game *g,int i,Weapon w) {
    Player *p=&g->pl[i];
    weapons_grant(g,i,w);
    if (arsenal[w].capacity>0) p->guns.gold_mag[w]=arsenal[w].capacity;
    else if (w==W_MINIGUN) p->guns.gold_mag[w]=30;
    /* Co-op crate bonus: instantly reload all teammates' active weapons! */
    for (int j=0;j<MAX_PLAYERS;j++) {
        if (j==i || !g->pl[j].joined) continue;
        weapons_refill(&g->pl[j]);
        game_popup(g,g->pl[j].x,g->pl[j].y-26,0xFFE860FF,"RELOADED!");
    }
    game_popup(g,p->x,p->y-52,0xFFE860FF,"OVERCLOCK!");
}

int weapons_start_reload(Game *g,int i) {
    Player *p=&g->pl[i];
    Arsenal *a=&p->guns;
    Weapon w=a->selected;
    int cap=capacity(g,w);
    if (!p->joined || g->paused || g->state!=ST_FIGHT || g->boss_dead) return 0;
    if (cap<=0 || a->reload[w]>0 || a->rounds[w]>=cap) return 0;
    a->reload[w]=arsenal[w].reload;
    a->reload_fumbled[w]=0;
    sound_play_at(SFX_RELOAD,p->x);
    game_rumble_pattern(g,i,0b1010);
    return 1;
}

int weapons_try_active_reload(Game *g,int i) {
    Player *p=&g->pl[i];
    Arsenal *a=&p->guns;
    Weapon w=a->selected;
    if (!p->joined || g->paused || g->state!=ST_FIGHT || g->boss_dead) return 0;
    if (a->reload[w]<=0 || arsenal[w].reload<=0 || a->reload_fumbled[w]) return 0;
    float u=1.0f-a->reload[w]/arsenal[w].reload;
    if (u>=RELOAD_START && u<=RELOAD_END) {
        a->reload[w]=0;
        a->rounds[w]=arsenal[w].capacity;
        a->gold_mag[w]=arsenal[w].capacity;
        a->reload_fumbled[w]=0;
        sound_play_at(SFX_ACTIVE_RELOAD,p->x);
        game_rumble_pattern(g,i,0b10011);
        game_particles_k(g,p->x,p->y,10,0xFFE860FF,200,4,40,PK_STAR);
        game_popup(g,p->x,p->y-36,0xFFE860FF,"PERFECT RELOAD!");
        game_add_overdrive(g,10.0f);
        return 1;
    }
    a->reload_fumbled[w]=1;
    if (g->difficulty!=DIFF_FAMILY) {
        a->reload[w]+=0.20f;
        sound_play_at(SFX_TINK,p->x);
        game_popup(g,p->x,p->y-30,0xFF7050FF,"JAM!");
    }
    return 0;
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
    /* Scope reload/overheat lock strictly to PRIMARY so emergency Mega Laser & Charged B always work! */
    if (trigger==PRIMARY && (a->reload[a->selected]>0 || (a->selected==W_MINIGUN && a->overheated))) {
        return 0;
    }
    if (trigger!=CHARGED && w==W_MEGA && !p->mega) {
        game_popup(g,p->x,p->y-24,0xFF8080FF,"LASER EMPTY");
        sound_play_at(SFX_TINK,p->x);
        p->fire_cd=.34f;
        return 0;
    }
    if (trigger==PRIMARY && w==W_PLASMA && a->plasma<1) return 0;

    int overdrive = (g->overdrive_t > 0);
    int gold = overdrive || (trigger==PRIMARY && a->gold_mag[w] > 0);
    if (trigger==PRIMARY && a->gold_mag[w] > 0) a->gold_mag[w]--;

    static const Sound sounds[]={SFX_SHOT,SFX_RIFLE,SFX_SCATTER,SFX_LAUNCH,SFX_PLASMA,SFX_SPIN,SFX_MEGA};
    sound_play_at(trigger==CHARGED ? SFX_CHARGE : sounds[w],p->x);
    if (trigger==PRIMARY && !overdrive && capacity(g,w) && --a->rounds[w]==0) {
        a->reload[w]=arsenal[w].reload;
        a->reload_fumbled[w]=0;
        sound_play_at(SFX_RELOAD,p->x);
    }
    a->recoil=1;
    a->aim_x=p->x; a->aim_y=p->y;
    a->fired=trigger==CHARGED ? W_PLASMA : w;
    a->fired_gold=gold;
    a->plasma=0;
    p->flash=.066f;
    float base_cd = trigger==CHARGED ? .22f : arsenal[w].interval;
    if (overdrive && trigger==PRIMARY) base_cd /= 1.4f;
    p->fire_cd=fmaxf(p->fire_cd,base_cd);
    if (trigger==CHARGED) {
        game_rumble_pattern(g,i,0b111110011);
        game_shake(g,4);
        game_resolve_shot(g,i,p->x,p->y,46,8);
        return 1;
    }
    switch (w) {
    case W_DUAL:
        a->hand^=1;
        eject(g,a,a->hand?1:-1);
        game_rumble_pattern(g,i,0b1100);
        game_resolve_shot(g,i,p->x,p->y,7,1+(gold?1:0));
        break;
    case W_RIFLE:
        eject(g,a,1);
        game_rumble_pattern(g,i,0b1100);
        game_resolve_shot(g,i,p->x,p->y,8,2+(gold?1:0));
        break;
    case W_SHOTGUN:
        eject(g,a,1);
        game_shotgun(g,i,p->x,p->y,gold);
        game_rumble_pattern(g,i,0b111110011);
        break;
    case W_GRENADE:
        a->drum_step=(a->drum_step+1)%6;
        a->grenade_power=gold ? 9 : 7;
        a->grenade_t=.18f;
        a->grenade_x=p->x; a->grenade_y=p->y;
        game_rumble_pattern(g,i,0b11101100);
        break;
    case W_PLASMA:
        /* Wide shots pierce incoming projectiles and blast behind cover. */
        game_resolve_shot(g,i,p->x,p->y,40,6+(gold?2:0));
        game_rumble_pattern(g,i,0b11110010);
        break;
    case W_MINIGUN: {
        a->hand^=1;
        eject(g,a,1);
        int hot_zone = (a->heat >= 0.60f && a->heat <= 0.92f);
        if (hot_zone) a->fired_gold = 1;
        int mp = 1 + ((hot_zone || gold) ? 1 : 0);
        game_rumble_pattern(g,i,0b10101010);
        game_resolve_shot(g,i,p->x+frand(-8,8),p->y+frand(-6,6),8,mp);
        if (!overdrive) {
            a->heat=fminf(1,a->heat+.032f);
            if (a->heat>=1) { a->overheated=1; sound_play_at(SFX_VENT,p->x); }
        }
        break;
    }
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
    if (g->boss->interact && g->boss->interact(g,i,p->x,p->y,on_target)) return;
    if (a->selected==W_MEGA && p->mega<=0) weapons_cycle(g,i,1);
    if (a->selected==W_PLASMA && a->reload[W_PLASMA]<=0 && p->fire_cd<=.08f)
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
            float rrate = (w == (int)a->selected) ? (p->ducking ? 2.0f : 1.0f)
                        : (g->difficulty == DIFF_FAMILY ? 1.0f : 0.65f);
            a->reload[w]-=dt*rrate;
            if (a->reload[w]<=0) {
                a->reload[w]=0;
                a->reload_fumbled[w]=0;
                a->rounds[w]=arsenal[w].capacity;
                if (w==(int)a->selected) game_rumble_pattern(g,i,0b1010);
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
                game_resolve_shot(g,i,a->grenade_x,a->grenade_y,88,a->grenade_power);
            }
        }
    }
}

void weapons_hud(const Game *g,int i,float x,float y) {
    const Player *p=&g->pl[i];
    const Arsenal *a=&p->guns;
    Weapon w=a->selected;
    const WeaponSpec *s=&arsenal[w];
    int gold = a->gold_mag[w] > 0 || g->overdrive_t > 0;
    const char *label=a->overheated && w==W_MINIGUN ? "COOLING" : a->reload[w]>0 ? "RELOAD" : s->name;
    text_c(x+63,y+20,.42f,gold && a->reload[w]<=0 && !a->overheated ? 0xFFE848FF : s->accent,"%s",label);
    int n=capacity(g,w);
    if (n) magazine(x+30,y+35,66,a->rounds[w],n,clampf(a->reload[w]/s->reload,0,1),gold ? 0xFFE848FF : p->color);
    else if (w==W_MINIGUN) {
        rect(x+30,y+35,66,5,0x425068FF);
        rect(x+30,y+35,66*a->heat,5,a->heat>.92f?0xFF4422FF:0xFFC340FF);
        rect(x+30+66*.60f,y+33,66*.32f,2,0xFFE848FF);
    } else if (w==W_MEGA) magazine(x+30,y+35,66,p->mega,MEGA_MAX,0,s->accent);
    else rect(x+30,y+36,66,3,gold ? 0xFFE848FF : p->color);
}

void demo_weapon(Game *g,int i,float dt,int on_target) {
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
