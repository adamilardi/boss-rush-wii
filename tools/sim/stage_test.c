#include <assert.h>
#include <stdio.h>
#include "input.h"
#include "weapons.h"
#include <wiiuse/wpad.h>
#include "boss_bakery.c"
#include "boss_deli.c"

static Game game;

int main(void) {
    Game *g = &game;
    g->state = ST_FIGHT;
    g->boss = &BOSS_DELI;
    input_join(g, 0);
    game_clear_systems(g);
    g->pl[0].guns.selected = W_SHOTGUN;
    for (int i = 0; i < BAGEL_COUNT; ++i) {
        D.act = DL_ORDER_MENU;
        D.act_t = .6f;
        float x = card_x(i) + 4, y = CARD_Y + 50;
        Pad pad[MAX_PLAYERS] = {{.connected=1, .ir_valid=1, .ir_x=x, .ir_y=y, .held=WPAD_BUTTON_A}};
        g->pl[0].ir_had_pos = 0;
        handle_players(g, pad, .016f);
        assert(D.act == DL_ORDER_MENU);
        assert(deli_shoot(g, 0, x, y, 88, 9) == HIT_NONE && D.act == DL_ORDER_MENU);
        pad[0].held = 0;
        handle_players(g, pad, .016f);
        pad[0].held = pad[0].down = WPAD_BUTTON_A;
        handle_players(g, pad, .016f);
        assert(D.act == DL_POISON_CUT && D.bagel_type == i);
        assert(!g->score && !g->chain && !g->overdrive && !g->pl[0].shots);
    }
    g->boss = &BOSS_BAKERY;
    input_join(g, 1);
    g->boss_hp = g->boss_hp_max = 500;
    B.batch = BATCHES;
    B.jumbo_x = 320;
    B.jumbo_y = 240;
    game_shotgun(g, 0, 320, 240, 1);
    assert(g->boss_hp == 458 && g->chain == 1);
    g->boss_hp = 20;
    game_resolve_shot(g, 1, 320, 240, MEGA_RADIUS, MEGA_POWER);
    assert(g->boss_hp == 1 && !g->boss_dead && B.jumbo_served);
    puts("All four menu choices, Jumbo trigger cap and co-op HP floor passed");
}
