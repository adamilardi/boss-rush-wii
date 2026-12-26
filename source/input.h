#ifndef INPUT_H
#define INPUT_H
#include "game.h"

extern const u32 PLAYER_COLORS[MAX_PLAYERS];
typedef struct { u32 down, held, up; int ir_valid; float ir_x, ir_y, accel_mag; int connected; } Pad;

void input_join(Game *g, int i);
void handle_players(Game *g, Pad pads[MAX_PLAYERS], float dt);
#endif
