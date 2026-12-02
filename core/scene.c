/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: the screen's scenes. Each world draws its own generative particles above the page bar, with trails (the
 * framebuffer fades a little each frame instead of being cleared). The sound drives them:
 *
 *   a sparkle         the world's event: a sonar ring, a splash, a comet, a burst of embers...
 *   DENSITY           how many are born          MOTION, TAPE    how fast everything moves
 *   the cloud's level how bright they are        FREEZE          everything stops, the trails hold
 *
 *   AURORA curtains of falling light            ABYSS bubbles rising, sonar rings
 *   CATHEDRAL motes in shafts of light          TIDES waves, foam, splashes
 *   EMBERS sparks rising and dying              ORBIT bodies on ellipses, comets
 *   MONSOON rain, splashes, ripples             ELYSIUM pollen on a slow flow field
 *
 * Cost on the pedal: ~0.2 M instructions a frame (the fade is most of it): ~5 M a second at 25 frames. */

#define SC_H 102                                 /* the scene's rows; the page bar is below */
#define SC_NP 64
#define SC_NR 4

typedef struct { float x, y, vx, vy, life, k; } sc_part_t;
typedef struct { float x, y, r, life, sy; } sc_ring_t;

static struct {
    sc_part_t p[SC_NP];
    sc_ring_t ring[SC_NR];
    float t, born;
    uint32_t sparks;
    int world;
    pl_rng_t r;
} S = { .world = -1, .r = { 0x5CE7E5u } };

AINL uint16_t sc_rgb(int32_t r, int32_t g, int32_t b)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
/* the world's colour at brightness f (0 .. 1), whitened by w (0 .. 1) */
static uint16_t sc_col(uint16_t c, float f, float w)
{
    float r = (float)((c >> 11) & 31) * (255.0f / 31.0f), g = (float)((c >> 5) & 63) * (255.0f / 63.0f),
          b = (float)(c & 31) * (255.0f / 31.0f);
    r += (255.0f - r) * w, g += (255.0f - g) * w, b += (255.0f - b) * w;
    f = pl_clamp(f, 0.0f, 1.0f);
    return sc_rgb((int32_t)(r * f), (int32_t)(g * f), (int32_t)(b * f));
}
/* lighten: each channel keeps the brighter of what is there and what is drawn (glows add up softly) */
AINL void sc_px(int32_t x, int32_t y, uint16_t c)
{
    uint16_t o, r, g, b;
    if ((uint32_t)x >= SCR_W || (uint32_t)y >= SC_H)
        return;
    o = gfx_fb[y][x];
    r = (o & 0xF800u) > (c & 0xF800u) ? (o & 0xF800u) : (c & 0xF800u);
    g = (o & 0x07E0u) > (c & 0x07E0u) ? (o & 0x07E0u) : (c & 0x07E0u);
    b = (o & 0x001Fu) > (c & 0x001Fu) ? (o & 0x001Fu) : (c & 0x001Fu);
    gfx_fb[y][x] = (uint16_t)(r | g | b);
}
static void sc_dot(float x, float y, int32_t s, uint16_t c)
{
    int32_t i, j, x0 = (int32_t)x, y0 = (int32_t)y;
    for (j = 0; j < s; j++)
        for (i = 0; i < s; i++)
            sc_px(x0 + i, y0 + j, c);
}
/* trails: every pixel of the scene to 3/4, 13/16 or 7/8 of itself */
static void sc_fade(int keep)
{
    uint16_t *p = &gfx_fb[0][0], *e = p + SCR_W * SC_H;
    for (; p < e; p++) {
        uint16_t c = *p;
        if (!c)
            continue;
        if (keep == 0)
            *p = (uint16_t)(((c >> 1) & 0x7BEFu) + ((c >> 2) & 0x39E7u));
        else if (keep == 1)
            *p = (uint16_t)(((c >> 1) & 0x7BEFu) + ((c >> 2) & 0x39E7u) + ((c >> 4) & 0x0861u));
        else
            *p = (uint16_t)(((c >> 1) & 0x7BEFu) + ((c >> 2) & 0x39E7u) + ((c >> 3) & 0x18E3u));
    }
}

static sc_part_t *sc_spawn(float x, float y, float vx, float vy, float k)
{
    int i;
    for (i = 0; i < SC_NP; i++)
        if (S.p[i].life <= 0.0f) {
            sc_part_t *q = &S.p[i];
            q->x = x, q->y = y, q->vx = vx, q->vy = vy, q->life = 1.0f, q->k = k;
            return q;
        }
    return 0;
}
static void sc_ring(float x, float y, float sy)
{
    int i, best = 0;
    for (i = 1; i < SC_NR; i++)
        if (S.ring[i].life < S.ring[best].life)
            best = i;
    S.ring[best].x = x, S.ring[best].y = y, S.ring[best].r = 1.0f, S.ring[best].life = 1.0f, S.ring[best].sy = sy;
}
#define RND() pl_runi(&S.r)

/* a sparkle sounded: the world's event */
static void sc_event(int w, float pitch)
{
    int i;
    float x = 12.0f + 136.0f * RND();
    switch (w) {
    case 0: for (i = 0; i < 6; i++) sc_spawn(x + 8.0f * pl_rbi(&S.r), 10.0f + 6.0f * RND(), 0, 10.0f + 6.0f * RND(), 2.0f); break;
    case 1: sc_ring(x, 20.0f + 60.0f * (1.0f - pitch), 1.0f); break;
    case 2: { sc_part_t *q = sc_spawn(x, 24.0f + 60.0f * RND(), 0, 0, 3.0f); (void)q; break; }
    case 3: for (i = 0; i < 9; i++) sc_spawn(x, 64.0f, 25.0f * pl_rbi(&S.r), -30.0f - 30.0f * RND(), 1.0f); break;
    case 4: for (i = 0; i < 10; i++) sc_spawn(x, (float)SC_H - 4.0f, 14.0f * pl_rbi(&S.r), -25.0f - 25.0f * RND(), 1.0f); break;
    case 5: { float y = 14.0f + 70.0f * RND(), d = RND() < 0.5f ? 1.0f : -1.0f;
              sc_spawn(d > 0 ? -4.0f : 164.0f, y, d * (70.0f + 40.0f * RND()), 8.0f * pl_rbi(&S.r), 2.0f); break; }
    case 6: sc_ring(x, (float)SC_H - 10.0f - 10.0f * RND(), 0.3f); break;
    default: for (i = 0; i < 12; i++) {
                 float a = (float)i / 12.0f;
                 sc_spawn(x, 30.0f + 50.0f * (1.0f - pitch), 22.0f * pl_cos1(a), 22.0f * pl_sin1(a), 1.0f);
             }
             break;
    }
}

/* one frame: dt seconds since the last */
static void scene_draw(float dt)
{
    const int w = pl_world();
    const uint16_t acc = PL_WORLDS[w].colour;
    const int frozen = pl_frozen();
    float sp = frozen ? 0.0f : (0.5f + pl_macro(M_MOTION)) * pl_exp2(pl_tape() * (1.0f / 12.0f));
    float bri = pl_clamp(0.75f + pl_meter.pad * 1.5f, 0.75f, 1.0f), rate, dts;
    static const uint8_t KEEP[8] = {2, 1, 1, 0, 1, 2, 0, 2};
    static const float RATE[8] = {30.0f, 10.0f, 9.0f, 14.0f, 20.0f, 0.6f, 55.0f, 18.0f};
    int i;

    if (w != S.world) {                          /* a new world: its particles; the old trails fade away */
        S.world = w;
        for (i = 0; i < SC_NP; i++) S.p[i].life = 0.0f;
        for (i = 0; i < SC_NR; i++) S.ring[i].life = 0.0f;
        S.sparks = pl_meter.spark_count;
        if (w == 5)                              /* ORBIT: its bodies at once */
            for (i = 0; i < 14; i++) sc_spawn(RND(), 20.0f + 22.0f * (float)(i % 3) + 2.0f * pl_rbi(&S.r), 0, 0, 1.0f);
    }
    dts = dt * sp;
    S.t += dts;
    if (!frozen)
        sc_fade(KEEP[w]);
    while (S.sparks != pl_meter.spark_count) {
        S.sparks++;
        if (!frozen)
            sc_event(w, pl_meter.spark_pitch);
    }
    rate = RATE[w] * (0.3f + 1.4f * pl_macro(M_DENSITY));
    S.born += dts * rate;
    while (S.born >= 1.0f) {
        S.born -= 1.0f;
        switch (w) {
        case 0: sc_spawn(12.0f + 136.0f * RND(), 4.0f + 30.0f * RND(), 0, 10.0f + 12.0f * RND(), RND()); break;
        case 1: sc_spawn(8.0f + 144.0f * RND(), (float)SC_H, 0, -(4.0f + 7.0f * RND()), RND()); break;
        case 2: sc_spawn(160.0f * RND(), (float)SC_H * RND(), 3.0f * pl_rbi(&S.r), 2.0f * pl_rbi(&S.r), RND()); break;
        case 3: sc_spawn(-2.0f, 60.0f + 4.0f * pl_rbi(&S.r), 12.0f + 10.0f * RND(), 0, 0.0f); break;
        case 4: sc_spawn(20.0f + 120.0f * RND(), (float)SC_H - 1.0f, 4.0f * pl_rbi(&S.r), -(8.0f + 14.0f * RND()), RND()); break;
        case 5: break;
        case 6: sc_spawn(170.0f * RND(), -4.0f, -10.0f, 95.0f + 40.0f * RND(), 0.0f); break;
        default: sc_spawn(160.0f * RND(), 10.0f + (float)(SC_H - 20) * RND(), 0, 0, RND()); break;
        }
    }

    /* a horizon glow that breathes with the drone */
    {
        int32_t y, x;
        float g = pl_clamp(pl_meter.drone * 1.2f, 0.05f, 0.5f);
        for (y = SC_H - 18; y < SC_H; y += 1) {
            uint16_t c = sc_col(acc, g * 0.35f * (float)(y - (SC_H - 18)) / 18.0f, 0.0f);
            for (x = (y & 1); x < SCR_W; x += 2) sc_px(x, y, c);
        }
    }
    /* the world's still things, drawn every frame */
    if (w == 5) {                                /* ORBIT: faint paths */
        int32_t k, j;
        for (j = 0; j < 3; j++) {
            float r = 20.0f + 22.0f * (float)j;
            for (k = 0; k < 64; k++) {
                float a = (float)k / 64.0f;
                sc_px((int32_t)(80.0f + r * 1.5f * pl_cos1(a)), (int32_t)(52.0f + r * 0.55f * pl_sin1(a)), sc_col(acc, 0.16f, 0.0f));
            }
        }
    }
    if (w == 2) {                                /* CATHEDRAL: three shafts of light */
        int32_t y, b;
        for (b = 0; b < 3; b++) {
            float x0 = 18.0f + 52.0f * (float)b + 6.0f * pl_sin1(S.t * 0.01f + 0.3f * (float)b);
            uint16_t c = sc_col(acc, 0.09f + 0.04f * pl_sin1(S.t * 0.03f + (float)b), 0.4f);
            for (y = 0; y < SC_H; y += 2) {
                int32_t x, xs = (int32_t)(x0 + (float)y * 0.45f);
                for (x = xs + (y & 2); x < xs + 14; x += 3) sc_px(x, y, c);
            }
        }
    } else if (w == 3) {                         /* TIDES: three swells */
        int32_t x, j;
        for (j = 0; j < 3; j++)
            for (x = 0; x < SCR_W; x++) {
                float u = (float)x * (1.0f / SCR_W);
                float y = 62.0f + 12.0f * (float)j + (4.0f - (float)j) * pl_sin1(u * (1.2f + 0.5f * (float)j) - S.t * (0.05f + 0.03f * (float)j));
                sc_px(x, (int32_t)y, sc_col(acc, (0.6f - 0.15f * (float)j) * bri, 0.0f));
            }
    } else if (w == 5) {                         /* ORBIT: the star */
        sc_dot(78.0f, 50.0f, 4, sc_col(acc, 0.9f, 0.6f));
    }

    /* the particles */
    for (i = 0; i < SC_NP; i++) {
        sc_part_t *q = &S.p[i];
        if (q->life <= 0.0f)
            continue;
        switch (w) {
        case 0: /* AURORA: falling, swaying, a short bright streak */
            q->x += 10.0f * pl_sin1(S.t * 0.05f + q->k + q->y * 0.01f) * dts;
            q->y += q->vy * dts;
            q->life -= dts * (q->k > 1.5f ? 0.3f : 0.16f);
            {
                int32_t j;
                for (j = 0; j < 6; j++)
                    sc_px((int32_t)q->x, (int32_t)q->y - j, sc_col(acc, q->life * bri * (1.0f - 0.15f * (float)j), j ? 0.0f : (q->k > 1.5f ? 0.7f : 0.25f)));
            }
            break;
        case 1: /* ABYSS: bubbles, wobbling up */
            q->x += 6.0f * pl_sin1(S.t * 0.08f + q->k) * dts;
            q->y += q->vy * dts;
            if (q->y < 0.0f) q->life = 0.0f;
            sc_dot(q->x, q->y, q->k > 0.7f ? 2 : 1, sc_col(acc, 0.8f * bri, 0.35f));
            break;
        case 2: /* CATHEDRAL: motes; an event's mote flares and fades */
            q->x += q->vx * dts, q->y += q->vy * dts;
            if (q->k > 2.0f) {
                q->life -= dts * 0.5f;
                sc_dot(q->x - 1.0f, q->y - 1.0f, 3, sc_col(acc, q->life, 0.7f));
            } else {
                q->life -= dts * 0.08f;
                sc_dot(q->x, q->y, q->k > 0.8f ? 2 : 1, sc_col(acc, (0.45f + 0.4f * pl_sin1(S.t * 0.1f + q->k)) * bri, 0.5f));
            }
            break;
        case 3: /* TIDES: foam rides the first swell; splash drops fall */
            if (q->k == 0.0f) {
                float u = q->x * (1.0f / SCR_W);
                q->x += q->vx * dts;
                q->y = 61.0f + 4.0f * pl_sin1(u * 1.2f - S.t * 0.05f);
                if (q->x > SCR_W) q->life = 0.0f;
                sc_px((int32_t)q->x, (int32_t)q->y, sc_col(acc, 0.8f * bri, 0.7f));
            } else {
                q->vy += 70.0f * dts;
                q->x += q->vx * dts, q->y += q->vy * dts;
                if (q->y > 66.0f && q->vy > 0.0f) q->life = 0.0f;
                sc_px((int32_t)q->x, (int32_t)q->y, sc_col(acc, 1.0f, 0.8f));
            }
            break;
        case 4: /* EMBERS: rising, curling, yellow to red to dark, flickering */
            q->x += (q->vx + 6.0f * pl_sin1(S.t * 0.07f + q->k)) * dts;
            q->y += q->vy * dts;
            q->life -= dts * 0.33f;
            if (RND() < 0.85f)
                sc_dot(q->x, q->y, q->life > 0.6f ? 2 : 1, sc_col(acc, q->life * bri * 1.3f, q->life > 0.7f ? (q->life - 0.7f) * 2.0f : 0.0f));
            break;
        case 5: /* ORBIT: bodies (x: the angle, 0 .. 1) on ellipses; comets crossing */
            if (q->k == 1.0f) {
                float r = q->y, a;
                q->x += dts * 1.4f / (r + 8.0f);
                a = q->x;
                sc_dot(79.0f + r * 1.5f * pl_cos1(a), 51.0f + r * 0.55f * pl_sin1(a), r > 40.0f ? 3 : 2,
                       sc_col(acc, 0.9f * bri, 0.3f));
            } else {
                q->x += q->vx * dts, q->y += q->vy * dts;
                q->life -= dts * 0.25f;
                if (q->x < -10.0f || q->x > 170.0f) q->life = 0.0f;
                sc_dot(q->x, q->y, 2, sc_col(acc, q->life, 0.8f));
            }
            break;
        case 6: /* MONSOON: rain streaks; at the bottom, a splash */
            q->x += q->vx * dts, q->y += q->vy * dts;
            if (q->y >= (float)SC_H - 3.0f) {
                q->life = 0.0f;
                sc_px((int32_t)q->x - 1, SC_H - 3, sc_col(acc, 0.7f, 0.6f));
                sc_px((int32_t)q->x + 1, SC_H - 3, sc_col(acc, 0.7f, 0.6f));
                break;
            }
            sc_px((int32_t)q->x, (int32_t)q->y, sc_col(acc, 0.55f * bri, 0.5f));
            sc_px((int32_t)(q->x + 0.3f), (int32_t)q->y - 2, sc_col(acc, 0.3f * bri, 0.3f));
            break;
        default: /* ELYSIUM: pollen on a slow flow field (and an event's bloom, flying out) */
            if (q->k >= 1.0f) {
                q->x += q->vx * dts, q->y += q->vy * dts;
                q->vx *= 0.98f, q->vy *= 0.98f;
                q->life -= dts * 0.4f;
                sc_px((int32_t)q->x, (int32_t)q->y, sc_col(acc, q->life, 0.7f));
            } else {
                float a = 0.5f * (pl_sin1(q->x * 0.006f + S.t * 0.004f) + pl_cos1(q->y * 0.009f - S.t * 0.003f));
                q->x += 9.0f * pl_cos1(a) * dts;
                q->y += 9.0f * pl_sin1(a) * dts;
                q->life -= dts * 0.12f;
                sc_dot(q->x, q->y, q->k > 0.85f ? 2 : 1, sc_col(acc, q->life * bri, 0.35f));
            }
            break;
        }
        if (q->x < -20.0f || q->x > 180.0f || q->y < -20.0f || q->y > (float)SC_H + 10.0f)
            if (w != 5) q->life = 0.0f;
    }

    /* rings: sonar (ABYSS), ripples (MONSOON) */
    for (i = 0; i < SC_NR; i++) {
        sc_ring_t *g = &S.ring[i];
        int32_t k;
        if (g->life <= 0.0f)
            continue;
        g->r += 24.0f * dts;
        g->life -= dts * 0.4f;
        for (k = 0; k < 48; k++) {
            float a = (float)k / 48.0f;
            sc_px((int32_t)(g->x + g->r * pl_cos1(a)), (int32_t)(g->y + g->r * g->sy * pl_sin1(a)),
                  sc_col(acc, g->life * 0.9f, 0.4f));
        }
    }
}
