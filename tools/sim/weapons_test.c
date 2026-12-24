/* Host regression tests for the live arsenal and the first park supply. */
#include <assert.h>
#include <stdio.h>
#include "weapons.h"
#include "park_world.h"

extern const BossDef BOSS_PARK;
static Game g;
static int rays;
static float last_x, last_radius;
static int record(Game *game,int player,float x,float y,float radius,int power) {
    ++rays;
    last_x=x;
    last_radius=radius;
    return HIT_WEAK;
}

static void tick(int frames) {
    for (int f=0;f<frames;f++) {
        for (int i=0;i<MAX_PLAYERS;i++) g.pl[i].fire_cd-=1.f/60;
        weapons_update(&g,1.f/60);
    }
}

int main(void) {
    const BossDef target={.shoot=record,.rail=1};
    g.boss=&target;
    g.state=ST_FIGHT;
    g.boss_hp=g.boss_hp_max=1000;
    g.num_players=4;
    for (int i=0;i<4;i++) g.pl[i].joined=1;
    game_clear_systems(&g);
    Player *p=&g.pl[0];
    Arsenal *a=&p->guns;
    p->mega=1;
    assert(weapons_fire(&g,0,PRIMARY) && a->hand==1);
    assert(!weapons_fire(&g,0,PRIMARY));
    tick(10);
    assert(weapons_fire(&g,0,PRIMARY) && a->hand==0);
    weapons_cycle(&g,0,1);
    tick(10);
    assert(a->selected==W_RIFLE && g.pl[1].guns.selected==W_DUAL);
    for (int k=0;k<24;k++) { assert(weapons_fire(&g,0,PRIMARY)); tick(10); }
    assert(a->reload[W_RIFLE]>0 && !weapons_fire(&g,0,PRIMARY) && p->mega==1);
    /* Emergency Mega Laser & Active Reload work while reloading! */
    assert(weapons_fire(&g,0,LASER) && p->mega==0);
    p->mega=1;
    tick(22); /* advance into 52%..78% Active Reload sweet spot */
    assert(weapons_try_active_reload(&g,0) && a->reload[W_RIFLE]==0 && a->gold_mag[W_RIFLE]==24);
    weapons_cycle(&g,0,1);
    tick(10);
    int shots=p->shots, hits=p->hits;
    rays=0;
    assert(weapons_fire(&g,0,PRIMARY) && rays==5 && a->rounds[W_SHOTGUN]==4);
    assert(p->shots==shots+1 && p->hits==hits+1);
    tick(30);
    weapons_cycle(&g,0,1);
    tick(10);
    p->x=123;
    assert(weapons_fire(&g,0,PRIMARY));
    rays=0;
    p->x=321;
    weapons_cycle(&g,0,1);
    g.paused=1;
    weapons_update(&g,1);
    g.paused=0;
    tick(7);
    assert(!rays);
    tick(50);
    assert(rays==1 && last_x==123 && last_radius==88 && a->rounds[W_GRENADE]==5);
    assert(!weapons_fire(&g,0,PRIMARY));
    a->plasma=1;
    for (int k=0;k<2;k++)
        g.proj[k]=(Proj){.active=1,.x=p->x,.y=p->y,.hp=2};
    assert(weapons_fire(&g,0,PRIMARY) && rays==2 && p->saves==2);
    weapons_cycle(&g,0,1);
    tick(15);
    g.overdrive=0; g.overdrive_t=0; /* test normal minigun overheat outside Team Overdrive */
    for (int k=0;k<60 && !a->overheated;k++) {
        assert(weapons_fire(&g,0,PRIMARY));
        tick(4);
    }
    assert(a->overheated && !weapons_fire(&g,0,PRIMARY));
    tick(110);
    assert(!a->overheated && a->heat==0);
    weapons_cycle(&g,0,1);
    tick(10);
    g.boss_hp=1000;
    assert(a->selected==W_MEGA && weapons_fire(&g,0,PRIMARY));
    assert(!p->mega && last_radius==MEGA_RADIUS && g.boss_hp==960);
    tick(40);
    assert(!weapons_fire(&g,0,PRIMARY));
    weapons_cycle(&g,0,1);
    assert(a->selected==W_DUAL);
    weapons_cycle(&g,0,-1);
    assert(a->selected==W_MEGA);
    g.boss=&BOSS_PARK;
    game_clear_systems(&g);
    g.boss->init(&g);
    float scale=park_ground(park_camera(0,0),22,19,&p->x,&p->y);
    p->y-=17*scale;
    assert(weapons_fire(&g,0,PRIMARY) && a->selected==W_RIFLE);
    assert(!g.boss->pickup(&g,1,p->x,p->y));
    assert(g.pl[1].guns.selected==W_DUAL);
    puts("Weapon checks passed");
}
