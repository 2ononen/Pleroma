/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: the core in one unit (as Molecular builds): the engine, the worlds, the screen, the controls. The same
 * code runs on the pedal (device/main.c) and in the host tests (tests/host.c). */
#include <stdint.h>
#include <string.h>
#include "pl.h"
#include "worlds.c"
#include "engine.c"
AINL int32_t absi(int32_t x) { return x < 0 ? -x : x; }
#include "gfx.c"
#include "scene.c"
#include "app.c"
