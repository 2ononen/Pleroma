/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: generative ambient worlds for the Sonicake Pocket Master. Shared definitions.
 *
 * Single precision throughout: the BP10xx FPU (d1088-spu) has no double, and a double instruction is an exception
 * on the pedal. Every literal carries its f; no libm (own exp2/sin/tan below), so nothing pulls in a double. */
#pragma once
#include <stdint.h>
#include <string.h>

#define AINL static inline __attribute__((always_inline))

#define PL_SR   44100.0f
#define PL_ISR  (1.0f / 44100.0f)
#define PL_CTL  32u                 /* frames a block (= HAL_BLOCK): 1378 blocks a second */
#define PL_BPS  1378.125f

/* the screen: the Pocket Master's 1.77" ST7735S, landscape (as the stock firmware drives it) */
#define SCR_W 160
#define SCR_H 128

/* ------------------------------------------------------------------ fast math --- */
AINL float pl_clamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
AINL float pl_lerp(float a, float b, float t) { return a + (b - a) * t; }
AINL float pl_abs(float x) { return x < 0.0f ? -x : x; }
AINL int32_t pl_floor(float x) { int32_t i = (int32_t)x; return (x < (float)i) ? i - 1 : i; }

/* 2^x (Taylor to f^5 on the fraction: < 0.3 cent as a pitch) */
AINL float pl_exp2(float x)
{
    union { float f; uint32_t u; } v;
    int32_t i;
    float f, p;
    x = pl_clamp(x, -126.0f, 126.0f);
    i = pl_floor(x);
    f = x - (float)i;
    p = 1.0f + f * (0.693147f + f * (0.240227f + f * (0.0555041f + f * (0.00961813f + f * 0.00133336f))));
    v.u = (uint32_t)(i + 127) << 23;
    return v.f * p;
}
AINL float pl_expf(float x) { return pl_exp2(x * 1.44269504f); }
AINL float pl_mtof(float m) { return 440.0f * pl_exp2((m - 69.0f) * (1.0f / 12.0f)); }

#define PL_SINE_N 1024
extern float pl_sine[PL_SINE_N + 1];
AINL float pl_sin1(float ph)        /* sin(2 pi ph), any ph */
{
    float f;
    int32_t i;
    ph -= (float)pl_floor(ph);
    f = ph * (float)PL_SINE_N;
    i = (int32_t)f;
    f -= (float)i;
    return pl_sine[i] + (pl_sine[i + 1] - pl_sine[i]) * f;
}
AINL float pl_cos1(float ph) { return pl_sin1(ph + 0.25f); }

AINL float pl_soft(float x)          /* smooth limit: unity slope at 0, 1 at |x| >= 1.5 */
{
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - 0.148148148f * x * x * x;
}

/* ------------------------------------------------------------------- random --- */
typedef struct { uint32_t s; } pl_rng_t;
AINL uint32_t pl_rnext(pl_rng_t *r) { uint32_t s = r->s; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return r->s = s; }
AINL float pl_runi(pl_rng_t *r) { return (float)(pl_rnext(r) >> 8) * (1.0f / 16777216.0f); }   /* [0, 1) */
AINL float pl_rbi(pl_rng_t *r) { return pl_runi(r) * 2.0f - 1.0f; }                              /* [-1, 1) */
AINL int32_t pl_rbelow(pl_rng_t *r, int32_t n) { return (int32_t)((pl_rnext(r) >> 8) % (uint32_t)n); }

/* ------------------------------------------------------------------- worlds --- */
enum { SPARK_BELL, SPARK_PLUCK, SPARK_GLASS };
enum { TEX_WIND, TEX_RAIN, TEX_SURF, TEX_FIRE, TEX_HUM };

typedef struct {
    const char *name;
    uint16_t colour;                 /* the screen's accent, RGB565 */
    float root;                      /* MIDI note of the tonic */
    int8_t scale[8]; uint8_t scale_n;
    int8_t chord_deg[6]; uint8_t chord_deg_n;   /* scale degrees used as chord roots */
    uint8_t chord_size;              /* 3 or 4 */
    float chord_period;              /* seconds between chords (+-40 % jitter) */
    float drone_lvl, drone_morph, drone_cut; int8_t drone_iv[3];
    float pad_lvl, pad_morph, pad_cut, pad_atk, pad_rel, pad_detune; int8_t pad_oct;
    float spark_lvl, spark_rate, spark_decay, spark_ratio; uint8_t spark_type; int8_t spark_oct;
    float tex_lvl, tex_freq, tex_q, tex_gust; uint8_t tex_type;
    float chorus, dly_ms, dly_fb, dly_mix, verb_size, verb_decay, verb_damp, verb_mix, shimmer, motion;
    float trim_db;                   /* the world's level, so all sit alike */
} pl_world_t;

extern const pl_world_t PL_WORLDS[];
extern const int PL_NWORLDS;

/* ------------------------------------------------------------------- engine --- */
enum { M_VOLUME, M_DENSITY, M_TONE, M_SPACE, M_MOTION, M_N };
extern const char *const PL_MACRO_NAMES[M_N];

void pl_init(uint32_t seed);
void pl_block(int16_t *lr);          /* PL_CTL frames, interleaved stereo; audio side */
void pl_set_world(int w);            /* morphs there over a few seconds */
int pl_world(void);
void pl_set_macro(int m, float v);   /* 0 .. 1 */
float pl_macro(int m);
void pl_mutate(void);                /* a new scene and transposition in the same world */
void pl_freeze(int on);
int pl_frozen(void);
void pl_mute(int on);                /* fade to silence (power off) / back */
void pl_set_tape(float semitones);   /* TAPE speed: -12 (half) .. +7 (1.5x); glides there */
float pl_tape(void);
int pl_silent(void);                 /* faded out for good */

/* for the screen: smoothed layer levels 0 .. ~1, and the last few sparkle events */
typedef struct {
    float drone, pad, spark, tex, out;
    uint32_t spark_count;            /* increments on every sparkle */
    float spark_pitch;               /* 0 .. 1 of the last one */
    int8_t transpose;
    uint8_t resting;
} pl_meter_t;
extern pl_meter_t pl_meter;
