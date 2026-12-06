/* Host-side stand-in for libogc so game logic can be balance-tested natively. */
#ifndef SIM_GCCORE_H
#define SIM_GCCORE_H
#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef float f32;
typedef struct { float x, y, z; } guVector;
#endif
