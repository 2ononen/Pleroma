/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: the engine. Four layers make a world, then its air:
 *
 *   DRONE    three voices (root, fifth, octave) under one low filter, each swelling on its own slow walk
 *   CLOUD    a chord progression over eight pad voices: each chord's notes strummed in over a second or so, with
 *            long attacks and releases, so chords overlap and dissolve into one another; now and then a rest
 *   SPARKS   Poisson-timed notes from the scale, mostly chord tones: FM bells, Karplus-Strong plucks or glass
 *   TEXTURE  filtered noise as weather: wind, rain, surf, fire, or a station's hum
 *
 *   air      chorus on the drone and cloud -> half-rate ping-pong echoes (sparks mostly) -> an 8-line FDN reverb
 *            with an octave shimmer in its loop -> soft limit -> DC block
 *
 * A slow "weather" walks brightness, density and the drone/cloud balance every half minute or so; MUTATE draws a new
 * one and a new transposition. Changing world morphs every number over ~5 s; the drone glides to the new root.
 *
 * Then TAPE (pl_block, below): the whole result read faster or slower, as from a tape machine.
 *
 * Memory (static, .bss): echoes 57 KB, reverb 37 KB, plucks 12 KB, chorus 8 KB, shimmer 8 KB, tape 2 KB: ~124 KB. */

/* ------------------------------------------------------------- primitives --- */
float pl_sine[PL_SINE_N + 1];
pl_meter_t pl_meter;
const char *const PL_MACRO_NAMES[M_N] = {"VOLUME", "DENSITY", "TONE", "SPACE", "MOTION"};

static float poly_sin(float x)                       /* x in [-pi, pi]: used once, to fill the table */
{
    float x2;
    if (x > 1.57079633f)
        x = 3.14159265f - x;
    else if (x < -1.57079633f)
        x = -3.14159265f - x;
    x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f)))));
}

typedef struct { float ic1, ic2, a1, a2, a3, k; } svf_t;
static void svf_set(svf_t *f, float fc, float q)
{
    float x, g;
    fc = pl_clamp(fc, 20.0f, PL_SR * 0.45f);
    x = fc * PL_ISR * 0.5f;
    g = pl_sin1(x) / pl_cos1(x);                     /* tan(pi fc / fs) */
    f->k = 1.0f / pl_clamp(q, 0.5f, 25.0f);
    f->a1 = 1.0f / (1.0f + g * (g + f->k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}
AINL void svf_tick(svf_t *f, float v0, float *lp, float *bp)
{
    float v3 = v0 - f->ic2, v1 = f->a1 * f->ic1 + f->a2 * v3, v2 = f->ic2 + f->a2 * f->ic1 + f->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    *lp = v2;
    *bp = v1;
}
AINL float svf_lp(svf_t *f, float x) { float l, b; svf_tick(f, x, &l, &b); return l; }
AINL float svf_bp(svf_t *f, float x) { float l, b; svf_tick(f, x, &l, &b); return b; }

typedef struct { float y, a; } op_t;                 /* one-pole */
static void op_set(op_t *o, float fc) { o->a = 1.0f - pl_expf(-6.28318531f * pl_clamp(fc, 5.0f, PL_SR * 0.45f) * PL_ISR); }
AINL float op_lp(op_t *o, float x) { o->y += o->a * (x - o->y); return o->y; }
AINL float op_hp(op_t *o, float x) { return x - op_lp(o, x); }

typedef struct { float x1, y1; } dc_t;
AINL float dc_tick(dc_t *d, float x) { float y = x - d->x1 + 0.9975f * d->y1; d->x1 = x; d->y1 = y; return y; }

AINL float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

typedef struct { int16_t *b; int32_t n, w; } l16_t;  /* int16 line: half the RAM of float */
AINL void l16_write(l16_t *l, float x)
{
    x = pl_clamp(x, -0.99997f, 0.99997f);
    l->b[l->w] = (int16_t)(x * 32767.0f);
    if (++l->w >= l->n)
        l->w = 0;
}
AINL float l16_tap(const l16_t *l, int32_t d)
{
    int32_t i = l->w - d;
    if (i < 0)
        i += l->n;
    return (float)l->b[i] * (1.0f / 32767.0f);
}
AINL float l16_tapf(const l16_t *l, float d)
{
    int32_t di = (int32_t)d;
    float a = l16_tap(l, di), b = l16_tap(l, di + 1);
    return a + (b - a) * (d - (float)di);
}
typedef struct { float *b; int32_t n, w; } lf_t;
AINL void lf_write(lf_t *l, float x) { l->b[l->w] = x; if (++l->w >= l->n) l->w = 0; }
AINL float lf_tapf(const lf_t *l, float d)
{
    int32_t di = (int32_t)d, i = l->w - di, j;
    float fr = d - (float)di;
    if (i < 0)
        i += l->n;
    j = i - 1;
    if (j < 0)
        j += l->n;
    return l->b[i] + (l->b[j] - l->b[i]) * fr;
}

/* -------------------------------------------------------------- the state --- */
#ifndef PL_NPAD
#define PL_NPAD 12                                   /* pad voices: make PL_NPAD=8 trims the CPU */
#endif
#define NPAD PL_NPAD
#define NDRONE 3
#define NSPARK 6
#define KS_MAX 512
#define DLY_N 14336                                  /* half rate: 650 ms */
#define CHO_N 1024
#define SHIM_N 2048
static const int32_t FDN_BASE[8] = {1291, 1601, 1867, 2113, 2389, 2647, 2953, 3229};
#define FDN_PAD 24
#define FDN_TOTAL (1291 + 1601 + 1867 + 2113 + 2389 + 2647 + 2953 + 3229 + 8 * FDN_PAD)

typedef struct {
    float drone_lvl, drone_morph, drone_cut;
    float pad_lvl, pad_morph, pad_cut, pad_atk, pad_rel, pad_detune;
    float spark_lvl, spark_rate, spark_decay, spark_ratio;
    float tex_lvl, tex_freq, tex_q, tex_gust;
    float chorus, dly_ms, dly_fb, dly_mix, verb_size, verb_decay, verb_damp, verb_mix, shimmer, motion, trim;
} params_t;
#define P_N ((int)(sizeof(params_t) / sizeof(float)))

typedef struct {
    uint8_t on;
    int32_t wait;                                    /* samples before it begins (the strum) */
    float pitch, freq, ph1, ph2, ph3, env, tgt, atk_k, rel_k, pl, pr, lfo, lfo_rate;
    svf_t f;
} pad_t;

typedef struct {
    float pitch, target, freq, ph1, ph2, amp, amp_t, lfo, lfo_rate, pl, pr;
    int32_t swell;                                   /* blocks to the next swell target */
    svf_t f;
} drone_t;

typedef struct {
    uint8_t on, type;
    float freq, ph, mph, ratio, amp, amp_k, atk, atk_k, idx, idx_k, pl, pr;
    float *ks;
    int32_t ks_len, ks_pos;
    float ks_fb, ap_c, ap_x1, ap_y1;
} spark_t;

static struct {
    pl_rng_t r;
    int world, tex_type, want_tex;
    const pl_world_t *w;
    params_t p, t;                                   /* live, target */
    float macro[M_N], msm[M_N];
    int frozen, muted;
    float fade, gen_gain, tex_fade;

    pad_t pad[NPAD];
    drone_t drone[NDRONE];
    spark_t spark[NSPARK];

    /* harmony */
    int32_t chord_root, chord_timer, resting, transpose;
    /* weather */
    float bright, bright_t, dens, dens_t, bal, bal_t, swell, swell_t;
    int32_t scene_timer;

    /* texture */
    svf_t tf_l, tf_r, rumble;
    op_t t_hp, t_lpl, t_lpr;
    float gust, gust_t, wander, wander_t, wave_ph, wave_rate, crack, crack_k;
    int32_t gust_timer;

    /* air */
    lf_t cho_l, cho_r;
    float cho_ph;
    l16_t d_l, d_r;
    op_t d_lp_l, d_lp_r, d_hp;
    float d_len, d_acc, d_prev_l, d_prev_r, d_cur_l, d_cur_r;
    int d_phase;
    l16_t v_line[8];
    float v_len[8], v_g[8], v_mod;
    op_t v_damp[8];
    lf_t sh;
    float sh_ph, sh_fb;
    op_t sh_lp, sh_hp;
    dc_t dc_l, dc_r;

    /* per block, derived */
    float g_drone, g_pad, g_spark, g_tex, s_dly, dly_mix, verb_mix, vol, shim, cho_amt, cho_rate, dly_fb, tone_mul,
        mot_mul, dens_mul;
} E;

static float ks_mem[NSPARK][KS_MAX];
static int16_t dly_mem[2][DLY_N];
static int16_t fdn_mem[FDN_TOTAL];
static float cho_mem[2][CHO_N];
static float shim_mem[SHIM_N];

static void params_from(params_t *p, const pl_world_t *w)
{
    p->drone_lvl = w->drone_lvl, p->drone_morph = w->drone_morph, p->drone_cut = w->drone_cut;
    p->pad_lvl = w->pad_lvl, p->pad_morph = w->pad_morph, p->pad_cut = w->pad_cut;
    p->pad_atk = w->pad_atk, p->pad_rel = w->pad_rel, p->pad_detune = w->pad_detune;
    p->spark_lvl = w->spark_lvl, p->spark_rate = w->spark_rate, p->spark_decay = w->spark_decay;
    p->spark_ratio = w->spark_ratio;
    p->tex_lvl = w->tex_lvl, p->tex_freq = w->tex_freq, p->tex_q = w->tex_q, p->tex_gust = w->tex_gust;
    p->chorus = w->chorus, p->dly_ms = pl_clamp(w->dly_ms, 20.0f, 640.0f), p->dly_fb = w->dly_fb;
    p->dly_mix = w->dly_mix, p->verb_size = w->verb_size, p->verb_decay = w->verb_decay;
    p->verb_damp = w->verb_damp, p->verb_mix = w->verb_mix, p->shimmer = w->shimmer, p->motion = w->motion;
    p->trim = pl_exp2(w->trim_db * 0.16609640f);
}

/* ---------------------------------------------------------------- harmony --- */
static float deg_midi(int32_t deg, int32_t oct)
{
    const pl_world_t *w = E.w;
    int32_t n = w->scale_n, o = deg >= 0 ? deg / n : -((-deg + n - 1) / n);
    return w->root + (float)E.transpose + 12.0f * (float)(oct + o) + (float)w->scale[deg - o * n];
}

static void pad_start(pad_t *v, float pitch, float pan, int32_t wait)
{
    float carry = v->on ? v->env : 0.0f;             /* a stolen voice: its level carried on, no step */
    float atk = E.p.pad_atk * (0.7f + 0.6f * pl_runi(&E.r)), rel = E.p.pad_rel * (0.8f + 0.4f * pl_runi(&E.r));
    v->on = 1;
    v->wait = wait;
    v->pitch = pitch;
    v->freq = pl_mtof(pitch);
    if (carry == 0.0f)
        v->ph1 = pl_runi(&E.r), v->ph2 = pl_runi(&E.r), v->ph3 = pl_runi(&E.r);
    v->env = carry;
    v->tgt = 1.0f;
    v->atk_k = 1.0f - pl_expf(-1.0f / (atk * PL_SR));
    v->rel_k = 1.0f - pl_expf(-1.0f / (rel * PL_SR));
    v->pl = pl_cos1(pan * 0.25f), v->pr = pl_sin1(pan * 0.25f);   /* equal power, pan 0 .. 1 */
    v->lfo = pl_runi(&E.r);
    v->lfo_rate = (0.03f + 0.07f * pl_runi(&E.r));
    if (carry == 0.0f)
        v->f.ic1 = v->f.ic2 = 0.0f;
    if (carry > 0.0f)
        v->wait = 0;                                 /* (it is sounding: no gap) */
}

static void change_chord(int force)
{
    const pl_world_t *w = E.w;
    float tones[4], centre, period;
    int32_t k, n = w->chord_size, root, tries;
    if (!force && pl_runi(&E.r) < 0.12f && !E.resting) {   /* a rest: the cloud breathes out */
        E.resting = 1;
        for (k = 0; k < NPAD; k++)
            E.pad[k].tgt = 0.0f;
        E.chord_timer = (int32_t)(w->chord_period * (0.5f + 0.4f * pl_runi(&E.r)) * PL_BPS);
        return;
    }
    E.resting = 0;
    root = E.chord_root;
    for (tries = 0; tries < 4 && root == E.chord_root; tries++)
        root = w->chord_deg[pl_rbelow(&E.r, w->chord_deg_n)];
    E.chord_root = root;
    centre = w->root + (float)E.transpose + 12.0f * (float)w->pad_oct + 7.0f;
    for (k = 0; k < n; k++) {
        float m = deg_midi(root + 2 * k, w->pad_oct);
        while (m > centre + 14.0f) m -= 12.0f;
        while (m < centre - 9.0f) m += 12.0f;
        tones[k] = m;
    }
    if (n >= 3 && pl_runi(&E.r) < 0.4f)             /* now and then an open voicing: the middle note up */
        tones[1] += 12.0f;
    for (k = 0; k < NPAD; k++)                       /* the last chord lets go */
        E.pad[k].tgt = 0.0f;
    for (k = 0; k < n; k++) {
        int32_t i, best = -1;
        float quiet = 2.0f;
        for (i = 0; i < NPAD; i++)                   /* a free voice, else the quietest releasing one */
            if (!E.pad[i].on) { best = i; break; }
        if (best < 0)
            for (i = 0; i < NPAD; i++)
                if (E.pad[i].tgt == 0.0f && E.pad[i].env < quiet) { quiet = E.pad[i].env; best = i; }
        if (best < 0)
            break;
        pad_start(&E.pad[best], tones[k], 0.15f + 0.7f * ((float)k + 0.5f * pl_runi(&E.r)) / (float)n,
                  (int32_t)(pl_runi(&E.r) * 1.4f * PL_SR) + k * 2205);
    }
    period = w->chord_period / pl_exp2(0.5f * ((E.msm[M_DENSITY] - 0.5f) * 2.4f));
    E.chord_timer = (int32_t)(period * (0.6f + 0.8f * pl_runi(&E.r)) * PL_BPS);
}

/* ---------------------------------------------------------------- sparks --- */
static void spark_trigger(void)
{
    const pl_world_t *w = E.w;
    spark_t *v = 0;
    int32_t i, deg;
    float pitch, quiet = 9.0f, pan, d;
    for (i = 0; i < NSPARK; i++)
        if (!E.spark[i].on) { v = &E.spark[i]; break; }
    if (!v)
        for (i = 0; i < NSPARK; i++)
            if (E.spark[i].amp < quiet) { quiet = E.spark[i].amp; v = &E.spark[i]; }
    if (pl_runi(&E.r) < 0.65f)
        deg = E.chord_root + 2 * pl_rbelow(&E.r, w->chord_size);
    else
        deg = pl_rbelow(&E.r, w->scale_n * 2);
    pitch = deg_midi(deg, w->spark_oct + (pl_runi(&E.r) < 0.25f ? 1 : 0));
    while (pitch > 98.0f)
        pitch -= 12.0f;
    v->type = w->spark_type;
    if (v->type == SPARK_PLUCK)
        while (pitch < 52.0f)                        /* the string's line is 512 samples: above 86 Hz */
            pitch += 12.0f;
    v->freq = pl_mtof(pitch);
    v->ph = 0.0f, v->mph = 0.0f;
    v->ratio = E.p.spark_ratio;
    d = E.p.spark_decay * (0.7f + 0.6f * pl_runi(&E.r));
    v->amp = 0.6f + 0.4f * pl_runi(&E.r);
    v->amp_k = pl_exp2(-9.966f / (d * PL_SR));       /* -60 dB over d */
    v->atk = 0.0f;
    v->atk_k = v->type == SPARK_GLASS ? 0.0015f : 0.05f;
    v->idx = 1.5f + 2.0f * pl_runi(&E.r);
    v->idx_k = pl_exp2(-9.966f / (d * 0.3f * PL_SR));
    pan = 0.1f + 0.8f * pl_runi(&E.r);
    v->pl = pl_cos1(pan * 0.25f), v->pr = pl_sin1(pan * 0.25f);
    if (v->type == SPARK_PLUCK) {
        float P = PL_SR / v->freq - 0.5f, fr, lp = 0.0f, a = 0.3f + 0.5f * pl_runi(&E.r);
        int32_t n = (int32_t)P;
        fr = P - (float)n;
        if (fr < 0.1f) { n--; fr += 1.0f; }
        if (n > KS_MAX) n = KS_MAX;
        v->ks_len = n, v->ks_pos = 0;
        v->ap_c = (1.0f - fr) / (1.0f + fr);
        v->ap_x1 = v->ap_y1 = 0.0f;
        v->ks_fb = pl_exp2(-9.966f / (v->freq * d));
        for (i = 0; i < n; i++) {                    /* a soft pick: lowpassed noise */
            lp += a * (pl_rbi(&E.r) - lp);
            v->ks[i] = lp;
        }
        v->amp_k = pl_exp2(-9.966f / (d * 1.5f * PL_SR));
    }
    v->on = 1;
    pl_meter.spark_count++;
    pl_meter.spark_pitch = pl_clamp((pitch - 48.0f) / 50.0f, 0.0f, 1.0f);
}

AINL float spark_tick(spark_t *v)
{
    float y;
    v->atk += (1.0f - v->atk) * v->atk_k;
    if (v->type == SPARK_BELL) {
        float m = pl_sin1(v->mph) * v->idx;
        v->mph += v->freq * v->ratio * PL_ISR;
        if (v->mph >= 1.0f) v->mph -= 1.0f;
        y = pl_sin1(v->ph + m * 0.159155f);
        v->idx *= v->idx_k;
    } else if (v->type == SPARK_GLASS) {
        y = pl_sin1(v->ph) + 0.3f * pl_sin1(v->mph);
        v->mph += v->freq * 2.756f * PL_ISR;
        if (v->mph >= 1.0f) v->mph -= 1.0f;
    } else {
        int32_t nx = v->ks_pos + 1;
        float a, o;
        if (nx >= v->ks_len) nx = 0;
        y = v->ks[v->ks_pos];
        a = 0.5f * (y + v->ks[nx]);
        o = v->ap_c * a + v->ap_x1 - v->ap_c * v->ap_y1;
        v->ap_x1 = a, v->ap_y1 = o;
        v->ks[v->ks_pos] = o * v->ks_fb;
        v->ks_pos = nx;
        y *= 1.6f;
    }
    v->ph += v->freq * PL_ISR;
    if (v->ph >= 1.0f) v->ph -= 1.0f;
    y *= v->amp * v->atk;
    v->amp *= v->amp_k;
    return y;
}

/* --------------------------------------------------------------- texture --- */
static void tex_control(void)
{
    const params_t *p = &E.p;
    float mot = p->motion * E.mot_mul, f;
    if (--E.gust_timer <= 0) {                       /* a new gust target, every 0.5 .. 4 s (faster with MOTION) */
        E.gust_t = 0.25f + 0.75f * pl_runi(&E.r);
        E.wander_t = 0.6f + 0.9f * pl_runi(&E.r);
        E.gust_timer = (int32_t)((0.5f + 3.5f * pl_runi(&E.r)) / mot * PL_BPS);
    }
    E.gust += (E.gust_t - E.gust) * p->tex_gust * mot * 0.02f;
    E.wander += (E.wander_t - E.wander) * p->tex_gust * mot * 0.01f;
    E.wave_ph += E.wave_rate * mot * PL_CTL * PL_ISR;
    if (E.wave_ph >= 1.0f) {
        E.wave_ph -= 1.0f;
        E.wave_rate = 0.08f + 0.08f * pl_runi(&E.r);  /* a breaker every 6 .. 12 s */
    }
    f = p->tex_freq * E.wander * (0.55f + 0.45f * E.tone_mul);   /* (tone touches the weather less) */
    switch (E.tex_type) {
    case TEX_WIND:
        svf_set(&E.tf_l, f, p->tex_q * 1.6f);
        svf_set(&E.tf_r, f * 1.13f, p->tex_q * 1.6f);
        break;
    case TEX_RAIN:
        svf_set(&E.tf_l, f, 1.2f);
        svf_set(&E.tf_r, f * 0.87f, 1.2f);
        op_set(&E.t_lpl, 900.0f * E.tone_mul);
        op_set(&E.t_lpr, 1000.0f * E.tone_mul);
        break;
    case TEX_SURF: {
        float wv = pl_sin1(E.wave_ph * 0.5f);         /* 0 .. 1 .. 0 */
        op_set(&E.t_lpl, pl_clamp(f * (0.6f + 2.5f * wv * wv), 60.0f, 4500.0f));   /* surf, never hiss */
        op_set(&E.t_lpr, pl_clamp(f * (0.7f + 2.3f * wv * wv), 60.0f, 4500.0f));
        break;
    }
    case TEX_FIRE:
        svf_set(&E.rumble, 160.0f, 0.7f);
        op_set(&E.t_hp, f * 0.5f);
        op_set(&E.t_lpl, f * 2.0f);
        break;
    default:                                         /* HUM: narrow, tonal */
        svf_set(&E.tf_l, f, 9.0f);
        svf_set(&E.tf_r, f * 1.5f, 9.0f);
        break;
    }
}

AINL void tex_tick(float *L, float *R)
{
    float n1 = pl_rbi(&E.r), n2 = pl_rbi(&E.r), l = 0.0f, r = 0.0f, g = E.gust;
    switch (E.tex_type) {
    case TEX_WIND:
        l = svf_bp(&E.tf_l, n1) * 1.8f * g;
        r = svf_bp(&E.tf_r, n2) * 1.8f * g;
        break;
    case TEX_RAIN: {
        float drop = 0.0f;
        if (pl_runi(&E.r) < 0.004f + 0.01f * g) {   /* drops */
            drop = pl_rbi(&E.r);
            drop *= drop * drop * 3.0f;
        }
        E.crack = drop;
        l = svf_bp(&E.tf_l, drop * (0.5f + 0.5f * n2)) + op_lp(&E.t_lpl, n1) * 0.25f * g;
        r = svf_bp(&E.tf_r, drop * (0.5f - 0.5f * n2)) + op_lp(&E.t_lpr, n2) * 0.25f * g;
        break;
    }
    case TEX_SURF: {
        float wv = pl_sin1(E.wave_ph * 0.5f), a = (0.15f + wv * wv) * (0.5f + 0.5f * g);
        l = op_lp(&E.t_lpl, n1) * a * 1.6f;
        r = op_lp(&E.t_lpr, n2) * a * 1.6f;
        break;
    }
    case TEX_FIRE: {
        float c, rb;
        if (pl_runi(&E.r) < 0.0006f + 0.0015f * g) { /* a crackle: a short burst */
            E.crack = 0.4f + 0.6f * pl_runi(&E.r);
            E.crack_k = 0.97f + 0.025f * pl_runi(&E.r);
        }
        c = op_hp(&E.t_hp, n1 * E.crack) * 1.5f;
        E.crack *= E.crack_k;
        rb = svf_lp(&E.rumble, n2) * 0.8f * g;
        l = c + rb;
        r = c * 0.6f + rb * 0.9f + op_lp(&E.t_lpl, n1) * 0.05f;
        break;
    }
    default:
        l = svf_bp(&E.tf_l, n1) * 3.0f * (0.6f + 0.4f * g);
        r = svf_bp(&E.tf_r, n2) * 2.0f * (0.6f + 0.4f * g);
        break;
    }
    *L = l;
    *R = r;
}

/* ------------------------------------------------------------------- air --- */
static void verb_control(float size, float decay, float damp, int frozen)
{
    int32_t i;
    for (i = 0; i < 8; i++) {
        float len = (float)FDN_BASE[i] * size;
        E.v_len[i] += (len - E.v_len[i]) * 0.002f;   /* (a slow glide: no clicks as SPACE turns) */
        if (frozen) {
            E.v_g[i] = 0.9998f;
            op_set(&E.v_damp[i], 16000.0f);
        } else {
            float g = pl_exp2(-9.966f * E.v_len[i] / (PL_SR * decay));
            E.v_g[i] = pl_clamp(g, 0.0f, 0.985f);
            op_set(&E.v_damp[i], 1200.0f + 11000.0f * (1.0f - damp));
        }
    }
}

AINL void verb_tick(float il, float ir, float *ol, float *or_)
{
    float y[8], a, b, m;
    int32_t i;
    E.v_mod += 0.6f * PL_ISR;                        /* 0.6 Hz wobble on two lines: no metallic ring */
    if (E.v_mod >= 1.0f) E.v_mod -= 1.0f;
    m = pl_sin1(E.v_mod) * 7.0f;
    for (i = 0; i < 8; i++) {
        float d = E.v_len[i] + (i == 1 ? m : i == 6 ? -m : 0.0f);
        y[i] = op_lp(&E.v_damp[i], l16_tapf(&E.v_line[i], d));
    }
    *ol = (y[0] + y[2] + y[4] + y[6]) * 0.5f;
    *or_ = (y[1] + y[3] + y[5] + y[7]) * 0.5f;
    for (i = 0; i < 8; i += 2) { a = y[i], b = y[i + 1]; y[i] = a + b; y[i + 1] = a - b; }   /* Hadamard 8 */
    for (i = 0; i < 8; i += 4) {
        a = y[i], b = y[i + 2]; y[i] = a + b; y[i + 2] = a - b;
        a = y[i + 1], b = y[i + 3]; y[i + 1] = a + b; y[i + 3] = a - b;
    }
    for (i = 0; i < 4; i++) { a = y[i], b = y[i + 4]; y[i] = a + b; y[i + 4] = a - b; }
    for (i = 0; i < 8; i++)
        l16_write(&E.v_line[i], (i & 1 ? ir : il) + y[i] * 0.35355339f * E.v_g[i]);
}

AINL float shim_tick(float x)                        /* an octave up: two crossfaded taps sweeping the line */
{
    const float W = 1800.0f;
    float p2, y;
    lf_write(&E.sh, x);
    E.sh_ph += 1.0f / W;
    if (E.sh_ph >= 1.0f) E.sh_ph -= 1.0f;
    p2 = E.sh_ph + 0.5f;
    if (p2 >= 1.0f) p2 -= 1.0f;
    y = lf_tapf(&E.sh, 2.0f + W * (1.0f - E.sh_ph)) * pl_sin1(E.sh_ph * 0.5f)
      + lf_tapf(&E.sh, 2.0f + W * (1.0f - p2)) * pl_sin1(p2 * 0.5f);
    return op_lp(&E.sh_lp, op_hp(&E.sh_hp, y)) * 0.7f;
}

/* ---------------------------------------------------------------- control --- */
static void scene_new(int now)
{
    E.bright_t = 0.7f + 0.7f * pl_runi(&E.r);
    E.dens_t = 0.6f + 0.9f * pl_runi(&E.r);
    E.bal_t = 0.2f + 0.6f * pl_runi(&E.r);
    E.swell_t = 0.5f + 0.9f * pl_runi(&E.r);
    E.scene_timer = (int32_t)((25.0f + 45.0f * pl_runi(&E.r)) / (E.p.motion * E.mot_mul) * PL_BPS);
    if (now)
        E.bright = pl_lerp(E.bright, E.bright_t, 0.5f), E.dens = pl_lerp(E.dens, E.dens_t, 0.5f);
}

static void control_block(void)
{
    const pl_world_t *w = E.w;
    params_t *p = &E.p;
    float *pp = (float *)&E.p, *tp = (float *)&E.t, k, d_morph, d_pad, vol;
    int32_t i;

    for (i = 0; i < M_N; i++)                        /* the macros: ~80 ms */
        E.msm[i] += (E.macro[i] - E.msm[i]) * 0.09f;
    for (i = 0; i < P_N; i++)                        /* the world's numbers: ~5 s to a new world */
        pp[i] += (tp[i] - pp[i]) * 0.00015f;

    E.dens_mul = pl_exp2((E.msm[M_DENSITY] - 0.5f) * 2.4f);
    E.tone_mul = pl_exp2((E.msm[M_TONE] - 0.5f) * 2.5f) * E.bright;
    E.mot_mul = pl_exp2((E.msm[M_MOTION] - 0.5f) * 3.0f);
    k = 0.00004f * p->motion * E.mot_mul;            /* weather: tens of seconds */
    E.bright += (E.bright_t - E.bright) * k;
    E.dens += (E.dens_t - E.dens) * k;
    E.bal += (E.bal_t - E.bal) * k;
    E.swell += (E.swell_t - E.swell) * k;
    if (--E.scene_timer <= 0)
        scene_new(0);

    E.gen_gain += ((E.frozen ? 0.25f : 1.0f) - E.gen_gain) * 0.0015f;
    E.fade += ((E.muted ? 0.0f : 1.0f) - E.fade) * 0.006f;   /* ~0.5 s */
    if (E.muted && E.fade < 0.0005f)
        E.fade = 0.0f;
    if (E.want_tex != E.tex_type) {                  /* a new world's weather: the old fades, then the new rises */
        E.tex_fade -= 0.0005f;
        if (E.tex_fade <= 0.0f) {
            E.tex_fade = 0.0f;
            E.tex_type = E.want_tex;
            E.tf_l.ic1 = E.tf_l.ic2 = E.tf_r.ic1 = E.tf_r.ic2 = 0.0f;
        }
    } else if (E.tex_fade < 1.0f)
        E.tex_fade = pl_clamp(E.tex_fade + 0.0005f, 0.0f, 1.0f);

    E.g_drone = p->drone_lvl * (0.6f + 0.8f * (1.0f - E.bal)) * E.gen_gain;
    E.g_pad = p->pad_lvl * (0.6f + 0.8f * E.bal) * (0.7f + 0.6f * E.msm[M_DENSITY]) * E.gen_gain;
    E.g_spark = p->spark_lvl * E.gen_gain;
    E.g_tex = p->tex_lvl * (0.5f + E.msm[M_DENSITY]) * E.swell * E.tex_fade * E.gen_gain;
    {
        float sp = E.msm[M_SPACE];
        E.verb_mix = pl_clamp(p->verb_mix * (0.4f + 1.2f * sp), 0.0f, 0.92f);
        E.dly_mix = p->dly_mix * (0.5f + sp);
        E.dly_fb = pl_clamp(p->dly_fb * (0.85f + 0.3f * sp), 0.0f, 0.8f);
        E.shim = pl_clamp(p->shimmer, 0.0f, 0.6f);
        verb_control(pl_clamp(p->verb_size * (0.75f + 0.5f * sp), 0.35f, 1.0f),
                     pl_clamp(p->verb_decay * (0.5f + sp), 1.0f, 20.0f), pl_clamp(p->verb_damp / E.tone_mul * 0.8f, 0.0f, 1.0f),
                     E.frozen);
    }
    E.cho_amt = p->chorus;
    E.cho_rate = 0.12f * p->motion * E.mot_mul;
    vol = E.msm[M_VOLUME];
    E.vol = vol * vol * E.fade * p->trim;
    op_set(&E.d_lp_l, 3200.0f * E.tone_mul);
    op_set(&E.d_lp_r, 2800.0f * E.tone_mul);

    /* harmony */
    if (--E.chord_timer <= 0)
        change_chord(0);
    for (i = 0; i < NDRONE; i++) {
        drone_t *v = &E.drone[i];
        float cut;
        v->target = w->root + (float)E.transpose - 12.0f + (float)w->drone_iv[i];
        v->pitch += (v->target - v->pitch) * 0.0012f;   /* ~2.5 s glide */
        v->freq = pl_mtof(v->pitch);
        if (--v->swell <= 0) {
            v->amp_t = (i == 0 ? 0.5f : 0.15f) + 0.5f * pl_runi(&E.r);
            v->swell = (int32_t)((3.0f + 9.0f * pl_runi(&E.r)) / (p->motion * E.mot_mul) * PL_BPS);
        }
        v->amp += (v->amp_t - v->amp) * 0.0006f;
        v->lfo += v->lfo_rate * p->motion * E.mot_mul * PL_CTL * PL_ISR;
        if (v->lfo >= 1.0f) v->lfo -= 1.0f;
        cut = p->drone_cut * E.tone_mul * (1.0f + 0.35f * pl_sin1(v->lfo));
        svf_set(&v->f, cut, 0.9f);
    }
    d_morph = p->pad_morph;
    d_pad = p->pad_cut * E.tone_mul;
    for (i = 0; i < NPAD; i++) {
        pad_t *v = &E.pad[i];
        if (!v->on)
            continue;
        v->lfo += v->lfo_rate * p->motion * E.mot_mul * PL_CTL * PL_ISR;
        if (v->lfo >= 1.0f) v->lfo -= 1.0f;
        svf_set(&v->f, d_pad * (0.5f + 0.5f * v->env) * (1.0f + 0.3f * pl_sin1(v->lfo)), 0.8f + 0.2f * d_morph);
        if (v->wait > 0)
            v->wait -= (int32_t)PL_CTL;
        if (v->tgt == 0.0f && v->env < 0.0003f && v->wait <= 0)
            v->on = 0;
    }
    (void)d_morph;

    /* sparks: Poisson */
    if (pl_runi(&E.r) < p->spark_rate * E.dens_mul * E.dens * (1.0f / PL_BPS) && !E.frozen)
        spark_trigger();
    for (i = 0; i < NSPARK; i++)
        if (E.spark[i].on && E.spark[i].amp < 0.0002f)
            E.spark[i].on = 0;

    tex_control();
}

/* ----------------------------------------------------------------- block --- */
static void render(float *out_l, float *out_r)
{
    const params_t *p = &E.p;
    float det, mdrone, mpad, mspark, mtex, mout = 0.0f, fb, dlen_t;
    uint32_t n;
    int32_t i;
    control_block();
    det = pl_exp2(p->pad_detune * (1.0f / 1200.0f));
    mdrone = mpad = mspark = mtex = 0.0f;
    dlen_t = p->dly_ms * 22.05f;
    fb = E.dly_fb;
    for (n = 0; n < PL_CTL; n++) {
        float dl = 0.0f, dr = 0.0f, pl_ = 0.0f, pr = 0.0f, sl = 0.0f, sr = 0.0f, tl, tr, bl, br, cl, cr, vl, vr, ol, or_,
              send, wl, wr;
        /* drone */
        for (i = 0; i < NDRONE; i++) {
            drone_t *v = &E.drone[i];
            float dt = v->freq * PL_ISR, saw, s, y;
            v->ph1 += dt;
            if (v->ph1 >= 1.0f) v->ph1 -= 1.0f;
            v->ph2 += dt * 1.0015f;
            if (v->ph2 >= 1.0f) v->ph2 -= 1.0f;
            saw = 2.0f * v->ph1 - 1.0f - blep(v->ph1, dt);
            s = pl_sin1(v->ph2);
            y = svf_lp(&v->f, s + p->drone_morph * (saw - s)) * v->amp;
            dl += y * v->pl;
            dr += y * v->pr;
        }
        /* cloud */
        for (i = 0; i < NPAD; i++) {
            pad_t *v = &E.pad[i];
            float dt, s1, s2, sn, o;
            if (!v->on || v->wait > 0)
                continue;
            dt = v->freq * PL_ISR;
            v->ph1 += dt * det;
            if (v->ph1 >= 1.0f) v->ph1 -= 1.0f;
            v->ph2 += dt / det;
            if (v->ph2 >= 1.0f) v->ph2 -= 1.0f;
            v->ph3 += dt;
            if (v->ph3 >= 1.0f) v->ph3 -= 1.0f;
            s1 = 2.0f * v->ph1 - 1.0f - blep(v->ph1, dt * det);
            s2 = 2.0f * v->ph2 - 1.0f - blep(v->ph2, dt / det);
            sn = pl_sin1(v->ph3);
            v->env += (v->tgt - v->env) * (v->tgt > v->env ? v->atk_k : v->rel_k);
            o = svf_lp(&v->f, sn + p->pad_morph * ((s1 + s2) * 0.5f - sn)) * v->env;
            pl_ += o * v->pl;
            pr += o * v->pr;
        }
        /* sparks */
        for (i = 0; i < NSPARK; i++) {
            spark_t *v = &E.spark[i];
            float y;
            if (!v->on)
                continue;
            y = spark_tick(v);
            sl += y * v->pl;
            sr += y * v->pr;
        }
        tex_tick(&tl, &tr);

        dl *= E.g_drone, dr *= E.g_drone;
        pl_ *= E.g_pad, pr *= E.g_pad;
        sl *= E.g_spark, sr *= E.g_spark;
        tl *= E.g_tex, tr *= E.g_tex;
        mdrone += pl_abs(dl) + pl_abs(dr);
        mpad += pl_abs(pl_) + pl_abs(pr);
        mspark += pl_abs(sl) + pl_abs(sr);
        mtex += pl_abs(tl) + pl_abs(tr);

        /* chorus on drone + cloud */
        bl = dl + pl_, br = dr + pr;
        {
            float m = pl_sin1(E.cho_ph), m2 = pl_cos1(E.cho_ph * 0.83f);
            E.cho_ph += E.cho_rate * PL_ISR;
            if (E.cho_ph >= 1.0f) E.cho_ph -= 1.0f;
            lf_write(&E.cho_l, bl);
            lf_write(&E.cho_r, br);
            cl = lf_tapf(&E.cho_l, 330.0f + 180.0f * m);
            cr = lf_tapf(&E.cho_r, 360.0f + 180.0f * m2);
            bl += (cl - bl) * E.cho_amt * 0.5f;
            br += (cr - br) * E.cho_amt * 0.5f;
        }
        bl += sl + tl;
        br += sr + tr;

        /* echoes at half rate (sparks mostly) */
        send = (sl + sr) * 0.5f + (pl_ + pr) * 0.15f + (tl + tr) * 0.05f;
        E.d_acc += send;
        if (E.d_phase) {
            float x = E.d_acc * 0.5f, yl, yr;
            E.d_acc = 0.0f;
            E.d_len += (dlen_t - E.d_len) * 0.0004f;
            yl = l16_tapf(&E.d_l, E.d_len);
            yr = l16_tapf(&E.d_r, E.d_len);
            l16_write(&E.d_l, op_lp(&E.d_lp_l, op_hp(&E.d_hp, x + yr * fb)));
            l16_write(&E.d_r, op_lp(&E.d_lp_r, yl * fb));
            E.d_prev_l = E.d_cur_l, E.d_prev_r = E.d_cur_r;
            E.d_cur_l = yl, E.d_cur_r = yr;
            wl = 0.5f * (E.d_prev_l + E.d_cur_l), wr = 0.5f * (E.d_prev_r + E.d_cur_r);
        } else
            wl = E.d_cur_l, wr = E.d_cur_r;
        E.d_phase ^= 1;
        wl *= E.dly_mix * 2.0f, wr *= E.dly_mix * 2.0f;

        /* reverb, with an octave shimmer fed back into it */
        {
            float in_l = E.frozen ? 0.0f : (bl + wl * 0.6f) * 0.3f, in_r = E.frozen ? 0.0f : (br + wr * 0.6f) * 0.3f;
            in_l += E.sh_fb * E.shim, in_r += E.sh_fb * E.shim;
            verb_tick(in_l, in_r, &vl, &vr);
            E.sh_fb = E.frozen ? 0.0f : shim_tick((vl + vr) * 0.5f);
        }
        ol = bl * (1.0f - 0.5f * E.verb_mix) + wl + vl * E.verb_mix * 1.6f;
        or_ = br * (1.0f - 0.5f * E.verb_mix) + wr + vr * E.verb_mix * 1.6f;
        ol = pl_soft(dc_tick(&E.dc_l, ol * E.vol) * 0.9f);
        or_ = pl_soft(dc_tick(&E.dc_r, or_ * E.vol) * 0.9f);
        mout += pl_abs(ol) + pl_abs(or_);
        out_l[n] = ol;
        out_r[n] = or_;
    }
    {
        const float k = 0.02f, s = 1.0f / (2.0f * PL_CTL);
        pl_meter.drone += (mdrone * s * 4.0f - pl_meter.drone) * k;
        pl_meter.pad += (mpad * s * 4.0f - pl_meter.pad) * k;
        pl_meter.spark += (mspark * s * 6.0f - pl_meter.spark) * k * 4.0f;
        pl_meter.tex += (mtex * s * 6.0f - pl_meter.tex) * k;
        pl_meter.out += (mout * s * 2.0f - pl_meter.out) * k;
        pl_meter.transpose = (int8_t)E.transpose;
        pl_meter.resting = (uint8_t)E.resting;
    }
}

/* ------------------------------------------------------------------ tape --- */
/* TAPE: the whole world played back faster or slower, as from a tape machine: pitch, echoes, reverb and time all
 * together. The engine renders blocks into a short line at its own rate; the output reads it at TAPE's rate
 * (Hermite, 4 points), gliding to a new speed over ~0.25 s, as a reel would. At +7 semitones the engine renders
 * 1.5 blocks a block: the CPU's ceiling (the reason for the range). */
#define TAPE_N 256
static float tape_l[TAPE_N], tape_r[TAPE_N];
static struct { uint32_t w, rd; float frac, rate, st; } T;

static void tape_fill(void)
{
    float bl[PL_CTL], br[PL_CTL];
    uint32_t i;
    render(bl, br);
    for (i = 0; i < PL_CTL; i++, T.w++) {
        tape_l[T.w & (TAPE_N - 1)] = bl[i];
        tape_r[T.w & (TAPE_N - 1)] = br[i];
    }
}

AINL float herm(const float *b, uint32_t i, float t)
{
    float xm = b[(i - 1) & (TAPE_N - 1)], x0 = b[i & (TAPE_N - 1)], x1 = b[(i + 1) & (TAPE_N - 1)],
          x2 = b[(i + 2) & (TAPE_N - 1)];
    float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

void pl_block(int16_t *lr)
{
    const float want = pl_exp2(T.st * (1.0f / 12.0f));
    uint32_t n;
    for (n = 0; n < PL_CTL; n++) {
        float l, r;
        while ((int32_t)(T.w - T.rd) < 3)           /* the frames this read needs (wraps after 27 h: fine) */
            tape_fill();
        l = herm(tape_l, T.rd, T.frac);
        r = herm(tape_r, T.rd, T.frac);
        lr[2 * n] = (int16_t)(pl_clamp(l, -1.0f, 1.0f) * 16000.0f);   /* peaks at -6 dBFS: the hal adds no gain */
        lr[2 * n + 1] = (int16_t)(pl_clamp(r, -1.0f, 1.0f) * 16000.0f);
        T.rate += (want - T.rate) * 0.00009f;          /* ~0.25 s of inertia */
        T.frac += T.rate;
        while (T.frac >= 1.0f) {
            T.frac -= 1.0f;
            T.rd++;
        }
    }
}

#ifndef PL_TAPE_MAX
#define PL_TAPE_MAX 7                                /* semitones up: make PL_TAPE_MAX=5 if the pedal's log shows late */
#endif
void pl_set_tape(float semitones) { T.st = pl_clamp(semitones, -12.0f, (float)PL_TAPE_MAX); }
float pl_tape(void) { return T.st; }

/* ------------------------------------------------------------------- api --- */
void pl_init(uint32_t seed)
{
    int32_t i, off = 0;
    for (i = 0; i <= PL_SINE_N; i++)
        pl_sine[i] = poly_sin(6.28318531f * (float)i / (float)PL_SINE_N - (i * 2 > PL_SINE_N ? 6.28318531f : 0.0f));
    memset(&E, 0, sizeof E);
    memset(&pl_meter, 0, sizeof pl_meter);
    memset(dly_mem, 0, sizeof dly_mem);
    memset(fdn_mem, 0, sizeof fdn_mem);
    memset(cho_mem, 0, sizeof cho_mem);
    memset(shim_mem, 0, sizeof shim_mem);
    E.r.s = seed ? seed : 0x9E3779B9u;
    for (i = 0; i < 8; i++)
        pl_rnext(&E.r);
    for (i = 0; i < NSPARK; i++)
        E.spark[i].ks = ks_mem[i];
    E.d_l.b = dly_mem[0], E.d_l.n = DLY_N;
    E.d_r.b = dly_mem[1], E.d_r.n = DLY_N;
    for (i = 0; i < 8; i++) {
        E.v_line[i].b = fdn_mem + off;
        E.v_line[i].n = FDN_BASE[i] + FDN_PAD;
        off += FDN_BASE[i] + FDN_PAD;
        E.v_len[i] = (float)FDN_BASE[i] * 0.8f;
    }
    E.cho_l.b = cho_mem[0], E.cho_l.n = CHO_N;
    E.cho_r.b = cho_mem[1], E.cho_r.n = CHO_N;
    E.sh.b = shim_mem, E.sh.n = SHIM_N;
    op_set(&E.d_hp, 150.0f);
    op_set(&E.sh_hp, 300.0f);
    op_set(&E.sh_lp, 5000.0f);
    for (i = 0; i < M_N; i++)
        E.macro[i] = E.msm[i] = 0.5f;
    E.macro[M_VOLUME] = E.msm[M_VOLUME] = 0.75f;
    E.bright = E.bright_t = E.dens = E.dens_t = E.swell = E.swell_t = 1.0f;
    E.bal = E.bal_t = 0.5f;
    E.gen_gain = 1.0f;
    E.gust = E.gust_t = 0.5f;
    E.wander = E.wander_t = 1.0f;
    E.wave_rate = 0.1f;
    E.crack_k = 0.97f;
    E.fade = 0.0f;                                   /* rises from silence */
    E.world = -1;
    pl_set_world(0);
    params_from(&E.p, E.w);                          /* the first world at once */
    E.tex_type = E.want_tex;
    E.tex_fade = 1.0f;
    for (i = 0; i < NDRONE; i++) {
        drone_t *v = &E.drone[i];
        v->pitch = v->target = E.w->root - 12.0f + (float)E.w->drone_iv[i];
        v->amp = 0.0f;
        v->amp_t = 0.5f;
        v->lfo_rate = 0.02f + 0.03f * pl_runi(&E.r);
        v->pl = pl_cos1((0.5f + 0.3f * (float)(i - 1)) * 0.25f);
        v->pr = pl_sin1((0.5f + 0.3f * (float)(i - 1)) * 0.25f);
        v->swell = 1;
    }
    E.mot_mul = 1.0f;
    scene_new(0);
    E.chord_timer = 1;
    memset(&T, 0, sizeof T);
    memset(tape_l, 0, sizeof tape_l);
    memset(tape_r, 0, sizeof tape_r);
    T.rate = 1.0f;
    T.rd = 1u;                                       /* one frame of history behind the first read */
}

void pl_set_world(int w)
{
    w = ((w % PL_NWORLDS) + PL_NWORLDS) % PL_NWORLDS;
    if (w == E.world)
        return;
    E.world = w;
    E.w = &PL_WORLDS[w];
    E.transpose = 0;
    params_from(&E.t, E.w);
    E.want_tex = E.w->tex_type;
    E.chord_root = E.w->chord_deg[0];
    if (E.p.pad_atk > 0.0f)                          /* (not at init: pl_init sets the rest) */
        change_chord(1);
}
int pl_world(void) { return E.world; }
void pl_set_macro(int m, float v) { if (m >= 0 && m < M_N) E.macro[m] = pl_clamp(v, 0.0f, 1.0f); }
float pl_macro(int m) { return m >= 0 && m < M_N ? E.macro[m] : 0.0f; }
void pl_mutate(void)
{
    static const int8_t TR[7] = {0, -2, 2, -5, 5, 3, -3};
    int32_t t = E.transpose, n;
    for (n = 0; n < 4 && t == E.transpose; n++)
        t = TR[pl_rbelow(&E.r, 7)];
    E.transpose = t;
    scene_new(1);
    change_chord(1);
    for (n = 0; n < NDRONE; n++)
        E.drone[n].swell = 1;
}
void pl_freeze(int on) { E.frozen = on ? 1 : 0; }
int pl_frozen(void) { return E.frozen; }
void pl_mute(int on) { E.muted = on ? 1 : 0; }
int pl_silent(void) { return E.muted && E.fade == 0.0f; }
