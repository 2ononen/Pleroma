/* SPDX-License-Identifier: GPL-3.0-only
 * PLEROMA: the controls and the screens. The power flow (POWER ON? / POWER OFF?, the cut) follows Molecular's
 * app.c, as the board needs it.
 *
 *   powering on       holding the encoder powers the chip and boots us: POWER ON?  NO / YES (NO first);
 *                     turn: choose; press: do it. NO, or nothing for 10 s: the power is cut again
 *   playing           encoder turn: TAPE, the speed of the whole world (-12 .. +7 semitones; slow turns 1/4, fast
 *                     turns whole semitones)
 *                     encoder held + turn: the page's value (VOLUME, DENSITY, TONE, SPACE, MOTION)
 *                     encoder press: the next page          encoder held 0.8 s, unturned: POWER OFF?
 *                     left button: the previous world       held 0.8 s: FREEZE on / off
 *                     right button: the next world          held 0.8 s: MUTATE (new weather, new key)
 *                     (the side buttons act at their release, or at 0.8 s held; both held: neither, as both held
 *                     3 s hand over to update mode, main.c)
 *
 * The platform feeds events (app_left .. app_release) and calls app_tick and app_draw from its main loop. app_tick
 * returns 1 when the power is to be cut. */

#define APP_HOLD_MS 800u
#define APP_OVERLAY_MS 1400u
#define APP_OFF_MS 900u
#define APP_WAKE_MS 10000u

enum { SC_ASLEEP, SC_WAKE, SC_MAIN, SC_CONFIRM, SC_OFF };

#define NPART 18
static struct {
    int screen;
    int page;                    /* M_* */
    int down, held_fired;
    uint32_t down_at, off_at, wake_at;
    int yes, cut;
    const char *ov_text;
    uint32_t ov_until;
    int side_down[2], side_fired[2];
    uint32_t side_at[2];
    pl_rng_t r;
    uint32_t sparks_seen, last_draw, last_turn;
    char tape_text[16];
    float drift;
    struct { float x, y, life; } part[NPART];
} app;

static void app_overlay(const char *text, uint32_t now)
{
    app.ov_text = text;
    app.ov_until = now + APP_OVERLAY_MS;
}

static void tape_str(char *s, float st)       /* "TAPE +2.25" / "TAPE -12" / "TAPE 0" */
{
    int32_t q = (int32_t)(pl_abs(st) * 4.0f + 0.5f), w = q / 4, f = q % 4, n = 0;
    const char *p = "TAPE ";
    while (*p) s[n++] = *p++;
    if (q) s[n++] = st > 0.0f ? '+' : '-';
    if (w >= 10) s[n++] = (char)('0' + w / 10);
    s[n++] = (char)('0' + w % 10);
    if (f) {
        s[n++] = '.';
        s[n++] = f == 2 ? '5' : f == 1 ? '2' : '7';
        if (f != 2) s[n++] = '5';
    }
    s[n] = 0;
}
static void app_tape_overlay(uint32_t now)
{
    tape_str(app.tape_text, pl_tape());
    app.ov_text = app.tape_text;
    app.ov_until = now + 900u;
}

static void app_ask_power_on(uint32_t now)
{
    app.screen = SC_WAKE;
    app.yes = 0;
    app.wake_at = now;
}

/* the chip has just been powered by a held encoder: ask before sounding. held: the encoder is still down */
static void app_init(uint32_t entropy, uint32_t now, int held)
{
    memset(&app, 0, sizeof app);
    app.r.s = entropy ^ 0x504C45u;
    if (!app.r.s)
        app.r.s = 1u;
    pl_init(entropy);
    pl_mute(1);                                      /* silent until YES */
    pl_set_world(pl_rbelow(&app.r, PL_NWORLDS));     /* a world to wake into */
    app.page = M_VOLUME;
    app_ask_power_on(now);
    app.down = held;
    app.held_fired = held;
}

/* straight to playing (an install: flash_boot started us, nobody holds the encoder) */
static void app_play(uint32_t now)
{
    pl_mute(0);
    app.screen = SC_MAIN;
    app_overlay(PL_WORLDS[pl_world()].name, now);
}

/* ------------------------------------------------------------- the keys --- */
static void app_side(int b, uint32_t now)
{
    app.side_down[b] = 1;
    app.side_fired[b] = 0;
    app.side_at[b] = now;
    if (app.side_down[b ^ 1])                        /* both: neither acts (update mode's gesture) */
        app.side_fired[0] = app.side_fired[1] = 1;
}
static void app_side_up(int b, uint32_t now)
{
    int fired = app.side_fired[b];
    app.side_down[b] = 0;
    if (fired || app.screen != SC_MAIN)
        return;
    pl_set_world(pl_world() + (b ? 1 : -1));
    app_overlay(0, now);
    app.ov_until = 0;
}
static void app_side_held(int b, uint32_t now)
{
    if (b == 0) {
        pl_freeze(!pl_frozen());
        app_overlay(pl_frozen() ? "FREEZE" : "THAW", now);
    } else {
        pl_mutate();
        app_overlay("MUTATE", now);
    }
}
static void app_left(uint32_t now) { app_side(0, now); }
static void app_right(uint32_t now) { app_side(1, now); }
static void app_left_up(uint32_t now) { app_side_up(0, now); }
static void app_right_up(uint32_t now) { app_side_up(1, now); }

static void app_turn(int32_t d, uint32_t now)
{
    (void)now;
    switch (app.screen) {
    case SC_WAKE:
    case SC_CONFIRM:
        app.yes = d > 0;
        break;
    case SC_MAIN:
        if (app.down) {                              /* held: the page; and the press neither pages nor powers off */
            pl_set_macro(app.page, pl_macro(app.page) + 0.02f * (float)d);
            app.held_fired = 1;
        } else {                                     /* TAPE: quarter semitones, whole ones when turned fast */
            float st = pl_tape(), step = now - app.last_turn < 60u ? 1.0f : 0.25f;
            float t = st + step * (float)d;
            if ((st > 0.0f && t < 0.0f) || (st < 0.0f && t > 0.0f))
                t = 0.0f;                            /* (a stop at normal speed on the way through) */
            if (step == 1.0f)
                t = (float)pl_floor(t + 0.5f);       /* fast turns land on whole semitones */
            pl_set_tape(t);
            app.last_turn = now;
            app_tape_overlay(now);
        }
        break;
    default:
        break;
    }
}
static void app_press(uint32_t now)
{
    app.down = 1;
    app.held_fired = 0;
    app.down_at = now;
}
static void app_release(uint32_t now)
{
    int fired = app.held_fired;
    app.down = 0;
    if (fired)
        return;
    switch (app.screen) {
    case SC_WAKE:
        if (app.yes)
            app_play(now);
        else
            app.cut = 1;
        break;
    case SC_MAIN:
        app.page = (app.page + 1) % M_N;
        break;
    case SC_CONFIRM:
        if (app.yes) {
            app.screen = SC_OFF;
            app.off_at = now;
            pl_mute(1);
        } else
            app.screen = SC_MAIN;
        break;
    default:
        break;
    }
}

static int app_tick(uint32_t now)
{
    if (app.down && !app.held_fired && now - app.down_at >= APP_HOLD_MS) {
        app.held_fired = 1;
        if (app.screen == SC_ASLEEP)
            app_ask_power_on(now);
        else if (app.screen == SC_MAIN) {
            app.screen = SC_CONFIRM;
            app.yes = 0;
        } else if (app.screen == SC_CONFIRM)
            app.screen = SC_MAIN;
    }
    {
        int b;
        for (b = 0; b < 2; b++)
            if (app.side_down[b] && !app.side_fired[b] && now - app.side_at[b] >= APP_HOLD_MS) {
                app.side_fired[b] = 1;
                if (app.screen == SC_MAIN)
                    app_side_held(b, now);
            }
    }
    if (app.screen == SC_WAKE && !app.down && now - app.wake_at >= APP_WAKE_MS)
        app.cut = 1;
    if (app.ov_text && (int32_t)(now - app.ov_until) >= 0)
        app.ov_text = 0;
    /* never silent (the audio stopped: no fade ends) still powers off, 2 s later */
    if (app.screen == SC_OFF && (pl_silent() ? now - app.off_at >= APP_OFF_MS : now - app.off_at >= APP_OFF_MS + 2000u))
        app.cut = 1;
    if (!app.cut)
        return 0;
    app.cut = 0;
    app.screen = SC_ASLEEP;
    app.ov_text = 0;
    pl_mute(1);
    return 1;
}

/* ------------------------------------------------------------ screens --- */
static uint16_t dim(uint16_t c, float f)             /* an RGB565 colour scaled by f, 0 .. 1 */
{
    int32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31, k = (int32_t)(pl_clamp(f, 0.0f, 1.0f) * 256.0f);
    return (uint16_t)(((r * k >> 8) << 11) | ((g * k >> 8) << 5) | (b * k >> 8));
}

/* the world as a landscape: three drifting ridges (drone, cloud, weather) and sparks rising as stars */
static void draw_main(uint32_t now)
{
    const pl_world_t *w = &PL_WORLDS[pl_world()];
    uint16_t acc = w->colour;
    const char *name = w->name;
    int32_t x, i, sc;
    float t, dt = (float)(now - app.last_draw) * 0.001f;
    if (dt > 0.2f || dt < 0.0f)
        dt = 0.04f;
    app.last_draw = now;
    app.drift += dt * (0.04f + 0.08f * pl_macro(M_MOTION));
    t = app.drift;
    gfx_clear(C_BLACK);

    /* stars: one per sparkle, rising by pitch, fading over two seconds */
    while (app.sparks_seen != pl_meter.spark_count) {
        app.sparks_seen++;
        for (i = 0; i < NPART; i++)
            if (app.part[i].life <= 0.0f) {
                app.part[i].x = 8.0f + 144.0f * pl_runi(&app.r);
                app.part[i].y = 86.0f - 50.0f * pl_meter.spark_pitch;
                app.part[i].life = 1.0f;
                break;
            }
    }
    for (i = 0; i < NPART; i++)
        if (app.part[i].life > 0.0f) {
            int32_t s = app.part[i].life > 0.6f ? 3 : 2;
            gfx_rect((int32_t)app.part[i].x, (int32_t)app.part[i].y, s, s, dim(C_WHITE, app.part[i].life));
            app.part[i].y -= dt * 4.0f;
            app.part[i].life -= dt * 0.5f;
        }

    /* ridges, back to front: cloud (high, faint), drone (middle), weather (low, grainy) */
    for (x = 0; x < SCR_W; x += 2) {
        float u = (float)x * (1.0f / SCR_W);
        float a = pl_clamp(pl_meter.pad * 1.4f, 0.05f, 1.0f), b = pl_clamp(pl_meter.drone * 1.4f, 0.05f, 1.0f);
        float c = pl_clamp(pl_meter.tex * 2.0f, 0.03f, 1.0f);
        int32_t y1 = 66 - (int32_t)(20.0f * a * (0.6f * pl_sin1(u * 1.3f + t) + 0.4f * pl_sin1(u * 2.7f - t * 0.7f)));
        int32_t y2 = 84 - (int32_t)(14.0f * b * (0.7f * pl_sin1(u * 0.9f - t * 0.5f) + 0.3f * pl_sin1(u * 3.1f + t)));
        int32_t y3 = 94 - (int32_t)(5.0f * c * pl_sin1(u * 6.0f + t * 2.3f)) - (int32_t)(3.0f * c * pl_rbi(&app.r));
        gfx_rect(x, y1, 2, 2, dim(acc, 0.35f + 0.5f * a));
        gfx_rect(x, y2, 2, 98 - y2, dim(acc, 0.12f + 0.2f * b));
        gfx_rect(x, y2, 2, 2, dim(acc, 0.5f + 0.5f * b));
        gfx_rect(x, y3, 2, 1, dim(C_WHITE, 0.25f + 0.5f * c));
    }

    /* the world's name, and what it is doing */
    sc = gfx_fit(name, SCR_W - 8, 3);
    gfx_text_c(SCR_W / 2, 6, name, sc, acc);
    {
        static char line[40];
        int n = 0, tr = pl_meter.transpose;
        if (tr) {
            line[n++] = tr > 0 ? '+' : '-';
            line[n++] = (char)('0' + (tr < 0 ? -tr : tr));
            line[n++] = ' ';
        }
        if (pl_frozen()) {
            const char *f = "FROZEN ";
            while (*f) line[n++] = *f++;
        }
        if (pl_meter.resting) {
            const char *f = "REST ";
            while (*f) line[n++] = *f++;
        }
        if (pl_tape() != 0.0f) {
            char t[16];
            const char *f = t;
            tape_str(t, pl_tape());
            while (*f) line[n++] = *f++;
        }
        while (n && line[n - 1] == ' ') n--;
        line[n] = 0;
        if (n)
            gfx_text_c(SCR_W / 2, 32, line, 1, pl_frozen() ? C_WHITE : C_GREY);
    }

    /* the page: its name and a bar */
    {
        float v = pl_macro(app.page);
        gfx_rect(0, 102, SCR_W, 26, C_BLACK);
        gfx_text(6, 108, PL_MACRO_NAMES[app.page], 2, C_WHITE);
        gfx_frame(102, 108, 52, 14, 1, C_GREY);
        gfx_rect(104, 110, (int32_t)(48.0f * v), 10, acc);
    }
}

static void draw_overlay(void)
{
    int32_t sc = gfx_fit(app.ov_text, SCR_W - 16, 3), h = 7 * sc + 16, w = gfx_text_w(app.ov_text, sc) + 20;
    int32_t x = (SCR_W - w) / 2, y = 48;
    gfx_rect(x, y, w, h, C_BLACK);
    gfx_frame(x, y, w, h, 2, PL_WORLDS[pl_world()].colour);
    gfx_text_c(SCR_W / 2, y + 8, app.ov_text, sc, C_WHITE);
}

/* a choice: the chosen one filled, the other outlined */
#define CH_W 68
#define CH_H 42
#define CH_Y (SCR_H - CH_H - 6)
static void draw_choice(int32_t x, const char *s, int on)
{
    if (on) {
        gfx_rect(x, CH_Y, CH_W, CH_H, C_WHITE);
        gfx_text_c(x + CH_W / 2, CH_Y + 11, s, 3, C_BLACK);
    } else {
        gfx_frame(x, CH_Y, CH_W, CH_H, 2, C_WHITE);
        gfx_text_c(x + CH_W / 2, CH_Y + 11, s, 3, C_WHITE);
    }
}
static void draw_question(const char *word)
{
    gfx_clear(C_BLACK);
    gfx_text_c(SCR_W / 2, 6, "POWER", 3, C_WHITE);
    gfx_text_c(SCR_W / 2, 34, word, 4, C_WHITE);
    draw_choice(SCR_W / 2 - CH_W - 6, "NO", !app.yes);
    draw_choice(SCR_W / 2 + 6, "YES", app.yes);
}

static void app_draw(uint32_t now)
{
    switch (app.screen) {
    case SC_WAKE:
        draw_question("ON?");
        break;
    case SC_MAIN:
        draw_main(now);
        if (app.ov_text)
            draw_overlay();
        break;
    case SC_CONFIRM:
        draw_question("OFF?");
        break;
    case SC_OFF:
        gfx_clear(C_BLACK);
        gfx_text_c(SCR_W / 2, SCR_H / 2 - 17, "OFF", 5, C_WHITE);
        break;
    default:
        gfx_clear(C_BLACK);
    }
}
