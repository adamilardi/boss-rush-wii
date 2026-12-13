#ifndef MEGAJAW_MESH_H
#define MEGAJAW_MESH_H
#include "gfx.h"

/* Camera looks down -Z. Local +X runs from the tail to the nose, +Y down. */
typedef struct {
    float x, y, distance, dir, roll_c, roll_s, yaw_c, yaw_s;
    float gape, beat, tail_amp;
} SharkPose;

enum { SHARK_EYE, SHARK_GILLS, SHARK_MOUTH, SHARK_TARGET_COUNT };
float shark_target(const SharkPose *pose, int target, float *x, float *y);
void shark_shadow(const SharkPose *pose, float ground);
void shark_mesh_draw(const SharkPose *pose, int flash);
#endif
