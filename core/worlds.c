
/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: the worlds. Each is a whole soundscape on its own: a drone, a cloud of chords, sparkles over it, a
 * texture under it, and its own air (chorus, ping-pong echoes, a large reverb with shimmer).
 *
 * pad_detune is in cents; verb_damp 0 (bright) .. 1 (dark); dly_ms at most 640 (the line's length). */

#define WRGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define IONIAN    {0, 2, 4, 5, 7, 9, 11}, 7
#define DORIAN    {0, 2, 3, 5, 7, 9, 10}, 7
#define PHRYGIAN  {0, 1, 3, 5, 7, 8, 10}, 7
#define LYDIAN    {0, 2, 4, 6, 7, 9, 11}, 7
#define AEOLIAN   {0, 2, 3, 5, 7, 8, 10}, 7
#define PENTA_MAJ {0, 2, 4, 7, 9}, 5
#define PENTA_MIN {0, 3, 5, 7, 10}, 5
#define HIRAJOSHI {0, 2, 3, 7, 8}, 5

const pl_world_t PL_WORLDS[] = {
    /* AURORA: bright Lydian veils, bells high up, thin polar wind */
    {"AURORA", WRGB(120, 255, 200), 50.0f, LYDIAN, {0, 4, 1, 5, 2}, 5, 4, 14.0f,
     0.20f, 0.15f, 900.0f, {0, 7, 12},
     0.30f, 0.55f, 2400.0f, 5.0f, 7.0f, 9.0f, 0,
     0.27f, 0.35f, 4.0f, 3.5f, SPARK_BELL, 2,
     0.07f, 2200.0f, 0.7f, 0.08f, TEX_WIND,
     0.50f, 520.0f, 0.45f, 0.22f, 0.85f, 8.0f, 0.35f, 0.45f, 0.30f, 1.0f, 5.6f},

    /* ABYSS: Phrygian depths, sonar glass, slow surf far above */
    {"ABYSS", WRGB(40, 110, 255), 38.0f, PHRYGIAN, {0, 5, 3, 6}, 4, 3, 22.0f,
     0.34f, 0.35f, 320.0f, {0, 7, -12},
     0.18f, 0.80f, 700.0f, 9.0f, 12.0f, 6.0f, -1,
     0.17f, 0.08f, 6.0f, 1.0f, SPARK_GLASS, 1,
     0.11f, 280.0f, 1.2f, 0.04f, TEX_SURF,
     0.30f, 610.0f, 0.55f, 0.22f, 1.00f, 14.0f, 0.65f, 0.55f, 0.00f, 0.5f, 6.0f},

    /* CATHEDRAL: Dorian choir of sines, stone air, a held octave of shimmer */
    {"CATHEDRAL", WRGB(255, 215, 120), 45.0f, DORIAN, {0, 3, 6, 4, 2}, 5, 4, 12.0f,
     0.18f, 0.10f, 1200.0f, {0, 7, 12},
     0.36f, 0.25f, 1800.0f, 4.0f, 8.0f, 5.0f, 0,
     0.10f, 0.15f, 5.0f, 1.0f, SPARK_GLASS, 2,
     0.03f, 900.0f, 0.6f, 0.03f, TEX_HUM,
     0.40f, 340.0f, 0.30f, 0.10f, 1.00f, 11.0f, 0.45f, 0.60f, 0.45f, 0.6f, 1.7f},

    /* TIDES: major pentatonic plucks over breaking surf */
    {"TIDES", WRGB(80, 220, 255), 52.0f, PENTA_MAJ, {0, 3, 1, 4}, 4, 3, 10.0f,
     0.14f, 0.20f, 700.0f, {0, 7, 12},
     0.24f, 0.45f, 2000.0f, 3.0f, 6.0f, 7.0f, 0,
     0.24f, 0.48f, 2.2f, 1.0f, SPARK_PLUCK, 1,
     0.24f, 600.0f, 0.5f, 0.10f, TEX_SURF,
     0.60f, 410.0f, 0.40f, 0.25f, 0.70f, 5.5f, 0.40f, 0.38f, 0.10f, 1.0f, 8.6f},

    /* EMBERS: Aeolian warmth, a crackling fire, dark plucks */
    {"EMBERS", WRGB(255, 120, 40), 43.0f, AEOLIAN, {0, 5, 3, 6, 2}, 5, 3, 16.0f,
     0.26f, 0.45f, 600.0f, {0, 7, 12},
     0.24f, 0.65f, 1100.0f, 6.0f, 9.0f, 8.0f, 0,
     0.14f, 0.19f, 2.8f, 1.0f, SPARK_PLUCK, 1,
     0.16f, 2800.0f, 1.5f, 0.15f, TEX_FIRE,
     0.70f, 600.0f, 0.50f, 0.18f, 0.75f, 6.5f, 0.55f, 0.40f, 0.00f, 0.8f, 7.3f},

    /* ORBIT: minor pentatonic FM bells drifting in long echoes, the hum of a station */
    {"ORBIT", WRGB(200, 140, 255), 48.0f, PENTA_MIN, {0, 2, 3, 1}, 4, 3, 18.0f,
     0.20f, 0.05f, 1500.0f, {0, 7, 12},
     0.20f, 0.35f, 2600.0f, 7.0f, 10.0f, 4.0f, 0,
     0.31f, 0.56f, 5.5f, 2.0f, SPARK_BELL, 2,
     0.06f, 120.0f, 0.8f, 0.02f, TEX_HUM,
     0.30f, 640.0f, 0.62f, 0.32f, 0.95f, 12.0f, 0.30f, 0.50f, 0.25f, 1.4f, 5.1f},

    /* MONSOON: Hirajoshi glass in warm rain */
    {"MONSOON", WRGB(120, 255, 120), 47.0f, HIRAJOSHI, {0, 3, 4, 1}, 4, 3, 13.0f,
     0.16f, 0.30f, 800.0f, {0, 7, 12},
     0.26f, 0.50f, 1600.0f, 5.0f, 8.0f, 6.0f, 0,
     0.20f, 0.32f, 3.2f, 1.41f, SPARK_GLASS, 2,
     0.22f, 3500.0f, 0.6f, 0.12f, TEX_RAIN,
     0.50f, 470.0f, 0.42f, 0.20f, 0.80f, 7.0f, 0.50f, 0.42f, 0.05f, 1.1f, 4.7f},

    /* ELYSIUM: Ionian light, wide chords, shimmer like sunlight on water */
    {"ELYSIUM", WRGB(255, 255, 160), 53.0f, IONIAN, {0, 4, 5, 3, 1}, 5, 4, 15.0f,
     0.16f, 0.20f, 1000.0f, {0, 7, 12},
     0.34f, 0.40f, 2200.0f, 6.0f, 10.0f, 6.0f, 0,
     0.19f, 0.22f, 4.5f, 3.0f, SPARK_BELL, 2,
     0.05f, 1600.0f, 0.5f, 0.05f, TEX_WIND,
     0.50f, 560.0f, 0.50f, 0.18f, 0.95f, 10.0f, 0.40f, 0.52f, 0.55f, 0.7f, 1.7f},
};
const int PL_NWORLDS = (int)(sizeof PL_WORLDS / sizeof PL_WORLDS[0]);
