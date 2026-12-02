/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA in the browser: the same core the pedal runs (core/pleroma.c), compiled to WebAssembly. The page's
 * AudioWorklet calls web_block 4 times per 128-frame quantum and forwards the keys; every 40 ms it draws the
 * screen and copies the framebuffer out. Freestanding: no libc, so memset/memcpy are here. */
#include <stdint.h>
#include <stddef.h>

void *memset(void *d, int c, size_t n) { uint8_t *p = d; while (n--) *p++ = (uint8_t)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { uint8_t *p = d; const uint8_t *q = s; while (n--) *p++ = *q++; return d; }

#include "pleroma.c"

#define EXPORT __attribute__((visibility("default")))
static int16_t web_lr[2 * PL_CTL];

EXPORT int16_t *web_buf(void) { return web_lr; }
EXPORT uint16_t *web_fb(void) { return &gfx_fb[0][0]; }
/* skip: straight to playing (the page's own START button already asked) */
EXPORT void web_init(uint32_t seed, uint32_t now) { app_init(seed, now, 0); app_play(now); }
EXPORT void web_block(void) { pl_block(web_lr); }
EXPORT void web_draw(uint32_t now) { app_draw(now); }
/* returns 1 when the firmware would cut the power: the page shows the pedal as off */
EXPORT int web_tick(uint32_t now) { return app_tick(now); }
EXPORT void web_key(int key, int down, uint32_t now)
{
    switch (key) {
    case 0: if (down) app_left(now); else app_left_up(now); break;
    case 1: if (down) app_right(now); else app_right_up(now); break;
    case 2: if (down) app_press(now); else app_release(now); break;
    default: break;
    }
}
EXPORT void web_turn(int32_t d, uint32_t now) { app_turn(d, now); }
EXPORT int web_world(void) { return pl_world(); }
EXPORT int web_nworlds(void) { return PL_NWORLDS; }
