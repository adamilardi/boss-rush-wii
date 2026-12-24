#ifndef PARK_WORLD_H
#define PARK_WORLD_H
#include "gfx.h"

/* Real South -> North route through Flushing Meadows-Corona Park. */
enum { WILLOW, MEADOW, FIELDS, SKATE, THEATRE, ZOO, SCIENCE, FOUNTAIN, SEC_COUNT };
extern const float SECTOR_Z[SEC_COUNT], SLOT_D[4], SLOT_WX[4];

typedef struct {
    float x, y, z, sn, cs;
    float yaw, pitch, roll;
    float focal;
    float sky_y;
    float sky_mood; /* 0 = bright afternoon, 1 = golden storm Unisphere climax */
} ParkCamera;

enum {
    PROP_COVER = 0,    /* degrading area-themed cover barrier */
    PROP_CART,         /* explosive propane hot-dog cart */
    PROP_HYDRANT,      /* NYC fire hydrant -> 3D water launch geyser */
    PROP_COIL,         /* NYSCI Tesla console -> chain lightning stun */
    PROP_SIGN_DROP,    /* LIE I-495 overhead dangling sign bolt */
    PROP_CHANDELIER,   /* Theatre rigging sandbag -> drops chandelier */
    PROP_F1_VALVE,     /* Saturn V F-1 engine ignition valve */
    PROP_POOL_VALVE,   /* Unisphere Pool geyser pressure valve */
    PROP_EMBLEM,       /* Hidden Golden Unisphere Emblem collectible */
    PROP_FORK_SIGN,    /* Shoot-to-choose West/East NYC Parks directional sign */
    PROP_SECRET_LOCK,  /* Golden Carousel Padlock / NYSCI bonus room switch */
    PROP_DRAGON_BOAT,  /* Meadow Lake Dragon Boat golden prow lantern */
};

typedef struct {
    int active, kind, area, hp, hp_max, triggered, reward, tag;
    float wx, wy, wz, w, h;
    float hit_t, break_t, fx_t;
} WorldProp;

float park_path(float z);
ParkCamera park_camera(float progress, float speed);
ParkCamera park_camera_ex(float progress, float speed, float yaw_off, float pitch,
                          float roll, float y_off, float focal, float branch_x);
ParkCamera park_camera_orbit(float angle, float radius, float y, float pitch, float focal);
float park_project3d(ParkCamera camera, float wx, float wy, float wz, float *x, float *y);
float park_ground(ParkCamera camera, float lateral, float z, float *x, float *y);
void park_draw(ParkCamera camera, float time);
void park_draw_ex(ParkCamera camera, float time, const WorldProp *props, int nprops);
#endif
