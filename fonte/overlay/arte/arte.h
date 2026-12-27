/* Made by arte/exporta.py from the 3D model: do not edit. One unit is 1/1040 of the drawing. */
#pragma once
#include <stdint.h>

struct Arte { const char* name; float x, y, w, h; const unsigned char* data; unsigned size; };

/* bottom first */
enum { ARTE_SOMBRA, ARTE_L2, ARTE_L2_ON, ARTE_R2, ARTE_R2_ON, ARTE_L1, ARTE_L1_ON, ARTE_R1, ARTE_R1_ON, ARTE_CORPO, ARTE_LUZ1_L, ARTE_LUZ1_R, ARTE_LUZ2_L, ARTE_LUZ2_R, ARTE_LUZ3_L, ARTE_LUZ3_R, ARTE_LUZ4_L, ARTE_LUZ4_R, ARTE_TOUCH_ON, ARTE_UP_ON, ARTE_RIGHT_ON, ARTE_DOWN_ON, ARTE_LEFT_ON, ARTE_TRIANGLE_ON, ARTE_CIRCLE_ON, ARTE_CROSS_ON, ARTE_SQUARE_ON, ARTE_CREATE_ON, ARTE_OPTIONS_ON, ARTE_PS_ON, ARTE_DEDO, ARTE_L3, ARTE_L3_ON, ARTE_R3, ARTE_R3_ON, ARTE_N };
enum { ARTE_LUZ = ARTE_LUZ1_L, ARTE_KEY = ARTE_TOUCH_ON, ARTE_KEYS = 12 };

#define ARTE_W 1040.0f
#define ARTE_H 780.0f
#define ARTE_TRIGGER_TRAVEL 13.0f
#define ARTE_BUMPER_TRAVEL 5.0f
#define ARTE_STICK_TRAVEL 27.0f
/* where the corner of the finger's mark goes: middle, top, height, and half widths */
#define ARTE_TOUCH_X 485.33f
#define ARTE_TOUCH_Y 116.33f
#define ARTE_TOUCH_H 162.00f
#define ARTE_TOUCH_TOP 155.70f
#define ARTE_TOUCH_END 134.13f

extern "C" const Arte k_arte[ARTE_N] __attribute__((visibility("hidden")));
extern "C" const uint32_t k_arte_key[ARTE_KEYS] __attribute__((visibility("hidden")));
