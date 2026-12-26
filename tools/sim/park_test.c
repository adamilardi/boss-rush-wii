/* Exercise internal encounter state without requiring graphics or a Wii. */
#include <assert.h>
#include "boss_park.c"

static Game game;

static void settle(int area, int route, float offset) {
    memset(&R, 0, sizeof R);
    R.mode = R_STOP;
    R.sector = area;
    R.route_bits = route;
    R.cam_z = SECTOR_Z[area];
    R.target_branch_x = offset;
    R.cam_focal = 480;
    for (int t = 0; t < 180; ++t) update_camera_choreo(&game, 1.f/60);
    spawn_sector_props(area);
}

int main(void) {
    game.boss = &BOSS_PARK;
    game.state = ST_FIGHT;
    game.num_players = 2;
    game.pl[0].joined = game.pl[1].joined = 1;
    game.boss_hp = game.boss_hp_max = 1000;
    for (int route = 0; route < 8; ++route) {
        int stops[] = {WILLOW, MEADOW, FIELDS, route & 2 ? SKATE : THEATRE,
                       route & 4 ? SCIENCE : ZOO};
        for (int j = 0; j < 5; ++j) {
            int branch = j <= 2 ? 1 : j == 3 ? 2 : 4;
            settle(stops[j], route, !j ? 0 : route & branch ? 5 : -5);
            for (int slot = 0; slot < 4; ++slot) {
                int i = spawn_enemy_ex(&game, T_MOB, ROLE_POPPER, slot);
                Enemy *e = &R.en[i];
                e->state = E_AIM;
                e->expose = 1;
                update_hand(e);
                assert(e->x > 36 && e->x < 604 && e->hand_x > 16 && e->hand_x < 624);
                assert(e->hand_y > 80 && e->hand_y < 420);
            }
        }
    }
    settle(WILLOW, 0, 0);
    start_fork(&game, 0);
    for (int side = 0; side < 2; ++side) {
        float x, y;
        WorldProp *p = &R.props[side];
        park_project3d(current_cam(), p->wx, 3, p->wz, &x, &y);
        for (int n = 0; n < 5; ++n) park_interact(&game, 0, x, y, 1);
        game_shotgun(&game, 1, x, y, 0);
    }
    assert(R.fork_votes[0] == 1 && !R.fork_votes[1] && !game.chain && !game.score);
    settle(SCIENCE, 7, 5);
    int i = spawn_enemy_ex(&game, T_HEAVY, ROLE_MIDBOSS, 1);
    R.en[i].hp = 9;
    R.prop_n = 0;
    add_prop(PROP_F1_VALVE, SCIENCE, park_path(318), 0, 318, 2, 0);
    float x, y;
    park_project3d(current_cam(), park_path(318), 3, 318, &x, &y);
    shoot_props(&game, 0, x, y, 7, 2);
    assert(R.en[i].state == E_KO && !R.midboss_active);
    settle(WILLOW, 0, 0);
    i = spawn_enemy_ex(&game, T_MOB, ROLE_POPPER, 1);
    Enemy *e = &R.en[i];
    enemy_center(e, &x, &y);
    int hp = e->hp;
    rail_shoot(&game, 0, x, y, 7, 1);
    assert(e->hp == hp && R.props[1].hp < R.props[1].hp_max);
    R.props[1].triggered = 1;
    rail_shoot(&game, 0, x, y, 7, 1);
    assert(e->hp < hp);
    puts("Park routes, disarm poses, voting, cover and environmental KO passed");
}
