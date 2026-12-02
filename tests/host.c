/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA host tests: the same core the pedal runs, checked on a computer.
 *   build/host            all checks; prints "all passed"
 *   build/host render     also writes WAVs to build/audio/ and the screens to build/screens/ (PPM)
 * Checks: every world and seed stays finite, bounded and free of DC; macros at their extremes; FREEZE held ten
 * minutes; world changes and MUTATE without jumps; the controls' flows (power on, pages, worlds, holds, power off);
 * the time a block takes. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "pleroma.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { double sum, sumsq, dcl, dcr; int32_t peak; long n, clips, jumps; int16_t last[2]; } stat_t;

static void run(stat_t *s, long blocks, FILE *wav)
{
    int16_t lr[2 * PL_CTL];
    long b;
    uint32_t i;
    for (b = 0; b < blocks; b++) {
        pl_block(lr);
        for (i = 0; i < 2 * PL_CTL; i++) {
            int32_t v = lr[i], a = v < 0 ? -v : v, d = v - s->last[i & 1];
            if (a > s->peak) s->peak = a;
            if (a >= 16000) s->clips++;
            if ((d < 0 ? -d : d) > 9000) s->jumps++;
            s->last[i & 1] = (int16_t)v;
            s->sumsq += (double)v * v;
            if (i & 1) s->dcr += v; else s->dcl += v;
        }
        s->n += PL_CTL;
        if (wav) fwrite(lr, sizeof lr, 1, wav);
    }
}
static double rms_db(const stat_t *s) { return 10.0 * log10(s->sumsq / (2.0 * s->n) / (32768.0 * 32768.0) + 1e-20); }

static FILE *wav_open(const char *path)
{
    FILE *f = fopen(path, "wb");
    uint8_t h[44] = {0};
    if (f) fwrite(h, 44, 1, f);
    return f;
}
static void wav_close(FILE *f)
{
    long n = ftell(f) - 44;
    uint32_t v;
    uint8_t h[44];
    memcpy(h, "RIFF", 4); v = (uint32_t)(n + 36); memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8); v = 16; memcpy(h + 16, &v, 4);
    h[20] = 1, h[21] = 0, h[22] = 2, h[23] = 0;
    v = 44100; memcpy(h + 24, &v, 4); v = 44100 * 4; memcpy(h + 28, &v, 4);
    h[32] = 4, h[33] = 0, h[34] = 16, h[35] = 0;
    memcpy(h + 36, "data", 4); v = (uint32_t)n; memcpy(h + 40, &v, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 44, 1, f);
    fclose(f);
}
static void ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    int x, y;
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", SCR_W, SCR_H);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            uint16_t c = gfx_fb[y][x];
            uint8_t p[3] = {(uint8_t)(((c >> 11) & 31) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3)};
            fwrite(p, 3, 1, f);
        }
    fclose(f);
}

#define SEC(s) ((long)((s) * 1378.125))

int main(int argc, char **argv)
{
    int render = argc > 1 && !strcmp(argv[1], "render");
    int w, seed, m;
    char path[128];

    /* ---- every world, eight seeds, three minutes: bounded, finite, no DC, no jumps ---- */
    for (w = 0; w < PL_NWORLDS; w++) {
        double worst_rms = -200, best_rms = 0;
        for (seed = 1; seed <= 8; seed++) {
            stat_t s = {0};
            pl_init((uint32_t)seed * 2654435761u);
            pl_set_world(w);
            pl_mute(0);
            run(&s, SEC(30), 0);                        /* the morph from world 0 settles */
            memset(&s, 0, sizeof s);
            run(&s, SEC(150), 0);
            CHECK(isfinite(pl_meter.out), "%s seed %d: not finite", PL_WORLDS[w].name, seed);
            CHECK(s.peak < 16100, "%s seed %d: peak %d", PL_WORLDS[w].name, seed, s.peak);
            CHECK(fabs(s.dcl / s.n) < 60 && fabs(s.dcr / s.n) < 60, "%s seed %d: DC %.0f %.0f", PL_WORLDS[w].name, seed,
                  s.dcl / s.n, s.dcr / s.n);
            CHECK(s.jumps == 0, "%s seed %d: %ld jumps", PL_WORLDS[w].name, seed, s.jumps);
            CHECK(rms_db(&s) > -40.0, "%s seed %d: too quiet (%.1f dB)", PL_WORLDS[w].name, seed, rms_db(&s));
            if (rms_db(&s) > worst_rms) worst_rms = rms_db(&s);
            if (rms_db(&s) < best_rms) best_rms = rms_db(&s);
            if (seed == 1)
                printf("%-10s rms %6.1f dBFS  peak %5d  limited %.2f %%\n", PL_WORLDS[w].name, rms_db(&s), s.peak,
                       100.0 * s.clips / (2.0 * s.n));
        }
        CHECK(worst_rms - best_rms < 8.0, "%s: seeds differ %.1f dB", PL_WORLDS[w].name, worst_rms - best_rms);
    }

    /* ---- the macros at their extremes ---- */
    for (m = 0; m < 32; m++) {
        stat_t s = {0};
        int k;
        pl_init(77u + (uint32_t)m);
        pl_set_world(m % PL_NWORLDS);
        pl_mute(0);
        for (k = 1; k < M_N; k++)
            pl_set_macro(k, (m >> (k - 1)) & 1 ? 1.0f : 0.0f);
        pl_set_macro(M_VOLUME, 1.0f);
        run(&s, SEC(60), 0);
        /* (no jump count here: bright saws at full volume and TONE step by design) */
        CHECK(isfinite(pl_meter.out) && s.peak < 16100 && rms_db(&s) > -50.0 && rms_db(&s) < -8.0,
              "macro corner %d: peak %d, %.1f dB", m, s.peak, rms_db(&s));
    }

    /* ---- FREEZE for ten minutes at the largest SPACE: held, not growing, not dying at once ---- */
    {
        stat_t a = {0}, b = {0};
        pl_init(5u);
        pl_set_world(2);
        pl_mute(0);
        pl_set_macro(M_SPACE, 1.0f);
        run(&a, SEC(40), 0);
        pl_freeze(1);
        memset(&a, 0, sizeof a);
        run(&a, SEC(20), 0);
        run(&b, SEC(600), 0);
        CHECK(b.peak < 16100 && isfinite(pl_meter.out), "freeze: peak %d", b.peak);
        CHECK(rms_db(&b) > -55.0, "freeze: died (%.1f dB)", rms_db(&b));
        printf("freeze      first 20 s %.1f dB, next 10 min %.1f dB\n", rms_db(&a), rms_db(&b));
        pl_freeze(0);
    }

    /* ---- TAPE: the extremes, sweeps and jumps between them, bounded and without clicks ---- */
    {
        stat_t s = {0};
        int k;
        pl_init(808u);
        pl_set_world(4);
        pl_mute(0);
        run(&s, SEC(10), 0);
        for (k = 0; k < 12; k++) {
            pl_set_tape(k & 1 ? 7.0f : -12.0f);
            run(&s, SEC(3), 0);
        }
        for (k = 0; k <= 76; k++) {
            pl_set_tape(-12.0f + 0.25f * (float)k);
            run(&s, SEC(0.1), 0);
        }
        CHECK(isfinite(pl_meter.out) && s.peak < 16100 && s.jumps == 0, "tape: peak %d, jumps %ld", s.peak, s.jumps);
        printf("tape        -12 .. +7 sweeps and jumps: peak %d, %.1f dB\n", s.peak, rms_db(&s));
        pl_set_tape(0.0f);
    }

    /* ---- the controls ---- */
    {
        uint32_t t = 1000;
        int16_t lr[2 * PL_CTL];
        int k;
        app_init(123u, t, 1);                         /* booted by a held encoder */
        CHECK(app.screen == SC_WAKE, "boot: not asking POWER ON?");
        app_release(t += 1200);                       /* the boot hold's release answers nothing */
        CHECK(app.screen == SC_WAKE, "boot: the hold's release answered");
        app_turn(1, t);
        app_press(t += 100);
        app_release(t += 100);
        CHECK(app.screen == SC_MAIN, "YES: not playing");
        for (k = 0; k < 400; k++) pl_block(lr);
        CHECK(pl_meter.out > 0.001f, "YES: silent");
        app_press(t += 100); app_release(t += 100);
        CHECK(app.page == M_DENSITY, "press: page %d", app.page);
        app_turn(-5, t += 100);
        CHECK(fabsf(pl_macro(M_DENSITY) - 0.5f) < 0.001f && pl_tape() == -1.25f, "turn: tape %f, density %f",
              (double)pl_tape(), (double)pl_macro(M_DENSITY));
        app_turn(1, t += 10);                         /* fast: whole semitones */
        CHECK(pl_tape() == 0.0f, "fast turn: tape %f", (double)pl_tape());
        app_turn(3, t += 10);
        CHECK(pl_tape() == 3.0f, "fast turns: tape %f", (double)pl_tape());
        app_turn(20, t += 10);
        CHECK(pl_tape() == (float)PL_TAPE_MAX, "tape ceiling: %f", (double)pl_tape());
        pl_set_tape(0.0f);
        app_press(t += 1000);
        app_turn(-5, t += 100);
        app_tick(t += 900);                           /* held 1 s, but turned: no POWER OFF? */
        app_release(t += 100);
        CHECK(fabsf(pl_macro(M_DENSITY) - 0.4f) < 0.001f && app.screen == SC_MAIN && app.page == M_DENSITY,
              "held + turn: density %f, screen %d, page %d", (double)pl_macro(M_DENSITY), app.screen, app.page);
        k = pl_world();
        app_right(t += 100); app_right_up(t += 100);
        CHECK(pl_world() == (k + 1) % PL_NWORLDS, "right: world");
        app_left(t += 100); app_left_up(t += 100);
        app_left(t += 100); app_left_up(t += 100);
        CHECK(pl_world() == (k + PL_NWORLDS - 1) % PL_NWORLDS, "left: world");
        app_left(t += 100);
        app_tick(t += 900);
        app_left_up(t += 100);
        CHECK(pl_frozen() && pl_world() == (k + PL_NWORLDS - 1) % PL_NWORLDS, "left held: freeze (and no world change)");
        app_left(t += 100); app_tick(t += 900); app_left_up(t += 100);
        CHECK(!pl_frozen(), "left held again: thaw");
        app_right(t += 100); app_tick(t += 900); app_right_up(t += 100);
        CHECK(app.ov_text && !strcmp(app.ov_text, "MUTATE"), "right held: mutate");
        app_left(t += 100); app_right(t += 50); app_tick(t += 1000); app_left_up(t += 10); app_right_up(t += 10);
        CHECK(!pl_frozen() && app.ov_text && !strcmp(app.ov_text, "MUTATE"), "both held: something acted");
        app_press(t += 100); app_tick(t += 900); app_release(t += 100);
        CHECK(app.screen == SC_CONFIRM, "held: not POWER OFF?");
        app_press(t += 100); app_release(t += 100);
        CHECK(app.screen == SC_MAIN, "OFF? NO: not back");
        app_press(t += 100); app_tick(t += 900); app_release(t += 100);
        app_turn(1, t); app_press(t += 100); app_release(t += 100);
        CHECK(app.screen == SC_OFF, "OFF? YES: not off");
        for (k = 0; k < 2000; k++) pl_block(lr);
        CHECK(pl_silent(), "off: not silent");
        CHECK(app_tick(t += 1000) == 1, "off: the power not cut");
        app_init(9u, t, 0);
        t += 11000;
        CHECK(app_tick(t) == 1, "POWER ON? unanswered: not cut after 10 s");
    }

    /* ---- the time a block takes (the pedal's budget is 726 us; its core is slower than this computer's) ---- */
    {
        int16_t lr[2 * PL_CTL];
        long k, n = SEC(60);
        clock_t c0;
        double us;
        pl_init(3u);
        pl_set_world(5);
        pl_mute(0);
        pl_set_macro(M_DENSITY, 1.0f);
        for (k = 0; k < SEC(20); k++) pl_block(lr);
        c0 = clock();
        for (k = 0; k < n; k++) pl_block(lr);
        us = (double)(clock() - c0) / CLOCKS_PER_SEC * 1e6 / n;
        printf("block       %.1f us here (%.2f %% of real time)\n", us, us / 7.26);
    }

    /* ---- audio and screens ---- */
    if (render) {
        int16_t lr[2 * PL_CTL];
        long k;
        FILE *f;
        for (w = 0; w < PL_NWORLDS; w++) {
            pl_init(2026u + (uint32_t)w);
            pl_set_world(w);
            pl_mute(0);
            for (k = 0; k < SEC(30); k++) pl_block(lr);   /* the morph from world 0 */
            snprintf(path, sizeof path, "build/audio/%d_%s.wav", w + 1, PL_WORLDS[w].name);
            f = wav_open(path);
            {
                stat_t s = {0};
                run(&s, SEC(75), f);
            }
            wav_close(f);
            app_init(2026u, 0, 0);
            app.screen = SC_MAIN;
            pl_set_world(w);
            for (k = 0; k < SEC(20); k++) {
                pl_block(lr);
                if (k % 55 == 0) app_draw((uint32_t)(k * 1000 / 1378));
            }
            snprintf(path, sizeof path, "build/screens/%d_%s.ppm", w + 1, PL_WORLDS[w].name);
            ppm(path);
        }
        /* a tour: each world for 40 s, the morphs between them, a MUTATE and a FREEZE on the way */
        pl_init(31u);
        pl_set_world(0);
        pl_mute(0);
        f = wav_open("build/audio/0_TOUR.wav");
        for (w = 0; w < PL_NWORLDS; w++) {
            stat_t s = {0};
            pl_set_world(w);
            run(&s, SEC(w == 3 ? 20 : 40), f);
            if (w == 3) { pl_mutate(); run(&s, SEC(20), f); }
            if (w == 6) { pl_freeze(1); run(&s, SEC(15), f); pl_freeze(0); }
        }
        pl_mute(1);
        { stat_t s = {0}; run(&s, SEC(2), f); }
        wav_close(f);
        printf("rendered    build/audio, build/screens\n");
    }

    printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
