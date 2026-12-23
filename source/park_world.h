#ifndef PARK_WORLD_H
#define PARK_WORLD_H
#include "gfx.h"

/* Real South -> North route through Flushing Meadows-Corona Park. */
enum { WILLOW, MEADOW, FIELDS, SKATE, THEATRE, ZOO, SCIENCE, FOUNTAIN, SEC_COUNT };
extern const float SECTOR_Z[SEC_COUNT], SLOT_D[4], SLOT_WX[4];

typedef struct {
    float x, y, z, sn, cs;
} ParkCamera;

ParkCamera park_camera(float progress, float speed);
float park_ground(ParkCamera camera, float lateral, float z, float *x, float *y);
void park_draw(ParkCamera camera, float time);
#endif
