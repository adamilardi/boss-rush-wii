#ifndef WEAPONS_H
#define WEAPONS_H
#define RELOAD_START 0.45f
#define RELOAD_END 0.85f
#include "game.h"

typedef enum { PRIMARY, CHARGED, LASER } Trigger;
typedef struct {
    const char *name;
    int capacity;
    float interval, reload;
    u32 accent;
} WeaponSpec;
extern const WeaponSpec arsenal[W_COUNT];

void weapons_refill(Player *p);
void weapons_reset(Player *p);
void weapons_refill_keep_selected(Player *p);
void weapons_cycle(Game *g,int i,int direction);
void weapons_grant(Game *g,int i,Weapon w);
void weapons_grant_overclock(Game *g,int i,Weapon w);
int weapons_start_reload(Game *g,int i);
int weapons_try_active_reload(Game *g,int i);
void weapons_update(Game *g,float dt);
void demo_weapon(Game *g,int i,float dt,int on_target);
void weapons_bot(Game *g,int i,float dt,int on_target);
int weapons_fire(Game *g,int i,Trigger trigger);
void weapons_draw(Game *g);
void weapons_hud(const Game *g,int i,float x,float y);
float weapon_grip_offset(const Game *g,Weapon w);
#endif
