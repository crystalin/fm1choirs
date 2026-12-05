/* SPDX-License-Identifier: MIT
 * CHOIR-1 platform contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "CHOIR-1"
#define APP_SPLASH_RGB RGB(232, 108, 106)
#define APP_BLOCK 256u                 /* 5.8 ms stereo audio block at 44.1 kHz */
#define APP_CANVAS_PX (240u * 120u)    /* 57.6 KB in .pool: full 240x240 in 2 DMA strips */
#define APP_TOUCH                      /* stock silicone key velocity & pressure (lib/touch.h) */

/* Persistent flash map (0xE0000..0xFBFFF reserved for OTA update loader). */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u}

/* Platform entry points provided by app.c. */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* Host simulator inspection hook (tests/run_sim.sh). */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
