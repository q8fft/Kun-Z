/* storms.c - a stadium's weather (engine/weather.h) in a match.
 *
 * Runs in the tackles' turn of every logic tick (moves.c, 09:BCA2), where players can
 * be felled the game's own way, and is drawn by the presentation over the players.
 * The stadium's zones (engine/zones.h) have their turn here too.
 * KUNZ_STORM_TRACE=1 prints what it did (tests/weather_check.py, tests/zones_check.py).
 */
#include "registry.h"
#include "cyc_core.h"
#include "cyc_render.h"
#include "kunz_extras.h"
#include "ground.h"
#include "weather.h"

#include <math.h>
#include <stdlib.h>

static EngStorm s_storm;
static EngZones s_zones;
static const EngStadium *s_in;
static const EngBus BUS = { reg_bus_rd, reg_bus_wr, NULL };

static void trace(const char *what)
{
    fprintf(stderr, "storm: frame %lu %s kind %d tick %d at %d %d go %d %d ball %02X screen %d %d |", reg_frame(), what, s_storm.kind, s_storm.tick,
            s_storm.x, s_storm.y, s_storm.vx, s_storm.vy, reg_peek(0x0408),
            reg_peek(0xD5) | reg_peek(0xD6) << 8, reg_peek(0xD7) | reg_peek(0xD8) << 8);
    for (uint16_t i = 0; i < 13; i++)
        fprintf(stderr, " %d:%d:%d:%02X", reg_peek((uint16_t)(0x43 + i)) | reg_peek((uint16_t)(0x51 + i)) << 8,
                reg_peek((uint16_t)(0x6D + i)) | reg_peek((uint16_t)(0x7B + i)) << 8,
                i < 12 ? reg_peek((uint16_t)(0x0439 + i)) >> 7 : 1, i < 12 ? reg_peek((uint16_t)(0x03FC + i)) : 0);
    fputc('\n', stderr);
}

void storms_turn(void)
{
    const EngStadium *st = kunz_engine_match_stadium();
    if (!st || !(st->weather.tornado | st->weather.lightning | st->weather.rain | st->nzones | st->field.keep | st->goal.width)) { s_in = NULL; return; }
    if (st != s_in) { s_storm = (EngStorm){ .seed = 1 }; s_zones.on = false; }
    s_in = st;
    static int on = -1;
    if (on < 0) on = getenv("KUNZ_STORM_TRACE") != NULL;
    kunz_length_begin(ENG_AS_GAME, 0);                  /* the lines are the game's */
    if (st->field.keep) eng_walls_hold(&st->field, &BUS);
    kunz_length_end();
    if (on) trace("before");
    if (on && (st->nzones || st->field.keep)) {
        fprintf(stderr, "heights: frame %lu phase %02X |", reg_frame(), reg_peek(0x0329));
        for (uint16_t i = 0; i < 13; i++) fprintf(stderr, " %d", (int16_t)(reg_peek((uint16_t)(0x97 + i)) | reg_peek((uint16_t)(0xA5 + i)) << 8));
        fputc(10, stderr);
    }
    if (st->nzones) {
        if (eng_zones_tick(st->zone, st->nzones, &s_zones, &BUS)) kunz_audio_play(0x25);
        if (on) trace("zones");
    }
    const uint8_t cam[2] = { reg_peek(0xD5), reg_peek(0xD6) };          /* a storm comes where the view is */
    if (st->more) { reg_poke(0xD5, (uint8_t)kunz_length_camera()); reg_poke(0xD6, (uint8_t)(kunz_length_camera() >> 8)); }
    bool strikes = eng_storm_tick(&st->weather, &s_storm, &BUS);
    reg_poke(0xD5, cam[0]); reg_poke(0xD6, cam[1]);
    if (on) trace(strikes ? "strike" : "after");
    if (s_storm.kind == STORM_TORNADO && s_storm.tick % 16 == 1) kunz_audio_play(0x41);
    if (!strikes) return;
    kunz_audio_play(0x2C);
    moves_lightning(s_storm.x, s_storm.y, BOLT_REACH);
}

static void dot(uint32_t *out, int x, int y, uint32_t c)
{
    if (x >= 8 && x < 256 && y >= 0 && y < 240 && stadium_art_line(y)) out[y * 256 + x] = c;
}

#define GOAL_NEAR (eng_goal_y(&s_in->goal, 0xBC))       /* the posts, and how high the bar is */
#define GOAL_FAR  (eng_goal_y(&s_in->goal, 0xFF))
#define GOAL_HIGH (0x40 * s_in->goal.height / 100)

static int post_at(int wy) { return 0x03FF - (((wy - 0x48) >> 3) + 0x76); }     /* the right goal line */

/* Goals are drawn in places of the right one; the left one is its mirror image. */
typedef struct { uint32_t *out, white, black; int x0, y0; bool left; } GoalView;

static int  goal_x(const GoalView *g, int u) { return g->x0 + (g->left ? 0x03FF - u : u + s_in->more); }
static void goal_dot(const GoalView *g, int u, int up, uint32_t c) { dot(g->out, goal_x(g, u), g->y0 - up, c); }

/* A post and the net behind it, deeper on the ground; the far one ends where the roof or the
 * near one hides it. */
static void goal_side(const GoalView *g, int wy, int near_y, int high, uint32_t shade)
{
    for (int h = -3; h < high; h++) {
        int deep = 36 - h / 8, top = high - 1 - h, up = wy + h, seen = deep;
        if (wy != near_y) seen = post_at(up < near_y + high ? near_y : up - high) - post_at(wy);
        for (int i = 0; i < deep && i < seen; i++) {
            if (h < 0) { if (shade) goal_dot(g, post_at(wy) + i, up, shade); continue; }
            bool edge = !i || i == 4 || i == deep - 1 || !h, frame = i < 4 || i > deep - 5 || h < 4 || top < 3;
            if (edge || frame || i % 4 == 1 || h % 4 == 0) goal_dot(g, post_at(wy) + i, up, edge || !frame ? g->black : g->white);
        }
    }
}

/* Grass over the game's own goals, then these, as it draws them: the far side, the roof behind
 * the bar, the near side. */
static void goals_draw(uint32_t *out)
{
    static uint32_t shade;
    GoalView g = { out, cyc_render_color_value(0x30), cyc_render_color_value(0x0F), 0, 0, false };
    int near_y = GOAL_NEAR, far_y = GOAL_FAR, high = GOAL_HIGH;
    static unsigned long net_since;                         /* since when the game's net moves */
    if (!(reg_peek(0x0525) & 0x40)) net_since = 0;
    else if (!net_since) net_since = reg_frame();
    for (int side = 0; side < 2; side++) {
        if (!stadium_art_screen(0, 0, &g.x0, &g.y0)) return;
        g.left = side;
        if (goal_x(&g, 0x0380) < -0x40 || goal_x(&g, 0x0380) > 0x0140) continue;
        int sx = goal_x(&g, post_at(0xBC) + 2), sy = g.y0 - 0xBA;
        if (sx >= 8 && sx < 256 && sy >= 0 && sy < 240 && stadium_art_line(sy)) shade = out[sy * 256 + sx];             /* the goal's shadow */
        for (int up = 0xB6; up <= 0x0138; up++) {       /* the ground inside the line, but not the box's lines */
            int y = g.y0 - up, from = y - ((up >= 0xB9 && up < 0xC1) || (up >= 0x0102 && up < 0x010A) || (up >= 0x011A && up < 0x0122) ? 8 : 0);
            if (from < 0 || y >= 240) continue;
            for (int u = post_at(up < 0xBC ? up : up < 0xF9 ? 0xBC : 0xFF); u < 0x03B0; u++) {
                int x = goal_x(&g, u - (u - post_at(up) + 37) / 32 * 32);
                if (x >= 8 && x < 256) dot(out, goal_x(&g, u), y, out[from * 256 + x]);
            }
        }
        goal_side(&g, far_y, near_y, high, shade);
        for (int up = near_y + high; up < far_y + high; up++) {
            int end = far_y + high - 1 - up;
            for (int i = 0; i < 30; i++) {
                bool edge = !i || i == 3 || i == 26 || i == 29 || !end || end == 3, frame = i < 3 || i > 26 || end < 3;
                if (edge || frame || i % 4 == 3 || up % 4 == 0) goal_dot(&g, post_at(up - high) + i, up, edge || !frame ? g.black : g.white);
            }
        }
        goal_side(&g, near_y, near_y, high, shade);
        int bulge = !net_since || (reg_peek(0x0525) & 2) != (side ? 0 : 2) ? 0 : reg_frame() - net_since < 5 ? 11 : 6;
        for (int up = near_y, all = far_y + high - near_y; bulge && up < near_y + all; up++) {          /* the ball in the net */
            int back = up < near_y + high ? post_at(near_y) + 36 - (up - near_y) / 8 : post_at(up - high) + 30;
            int out_by = (int)(bulge * sin(3.1416 * (up - near_y) / all) + 0.5);
            for (int i = 0; i < out_by; i++)
                if (i == out_by - 1 || i % 4 == 3 || up % 4 == 0) goal_dot(&g, back + i, up, g.black);
        }
    }
}

/* Boards on the lines, with the game's goals between them. */
static void walls_draw(uint32_t *out)
{
    const EngLines *f = &s_in->field;
    int near_y = f->near_line, far_y = 0x0100 + f->far_line;
    uint32_t top = cyc_render_color_value(0x30), face = cyc_render_color_value(0x16), low = cyc_render_color_value(0x06);
    for (int wy = near_y; wy <= far_y; wy++) {
        int line = ((wy - 0x48) >> 3) + 0x76, x, y;
        if (!stadium_art_screen(line, wy, &x, &y)) return;
        if (s_in->goal.width ? wy >= GOAL_NEAR - 12 && wy < GOAL_FAR + 35 : wy >= 0xB0 && wy < 0x122) continue;    /* the goalmouth and its posts */
        for (int i = 0; i < 4; i++) {
            dot(out, x - 1 - i, y, i ? face : top);
            dot(out, x + s_in->more + 0x0400 - 2 * line + i, y, i ? face : top);
        }
    }
    for (int k = 0; k < 2; k++) {
        int wy = k ? far_y : near_y, line = ((wy - 0x48) >> 3) + 0x76, x, y;
        if (!stadium_art_screen(line, wy, &x, &y)) return;
        for (int i = -4; i < s_in->more + 0x0400 - 2 * line + 4; i++)
            for (int h = 0; h < 10; h++) dot(out, x + i, y - h + (k ? 0 : 9), h > 7 ? top : (i + x) % 32 == 0 || !h ? low : face);
    }
}

/* On the ground, under everybody: what each zone does can be seen. */
void zones_draw(uint32_t *out)
{
    if (!s_in) return;
    if (s_in->goal.width) goals_draw(out);
    if (s_in->field.keep) walls_draw(out);
    int t = (int)(reg_frame() % 4096);
    for (int k = 0; k < s_in->nzones; k++) {
        const EngZone *z = &s_in->zone[k];
        int x0, y0;                                     /* its far left corner on the screen */
        if (!stadium_art_screen(z->x, z->y + z->h - 1, &x0, &y0)) return;
        uint32_t light = cyc_render_color_value(z->kind == ZONE_SPRING ? 0x27 : z->kind == ZONE_BELT ? 0x28 : z->a < 100 ? 0x18 : 0x21);
        uint32_t dark = cyc_render_color_value(z->kind == ZONE_SPRING ? 0x16 : z->kind == ZONE_BELT ? 0x0F : z->a < 100 ? 0x08 : 0x11);
        bool along = z->kind == ZONE_BELT && abs(z->a) >= abs(z->b);
        int push = along ? z->a : z->b, run = push * t / 512;           /* half a pixel of pattern per pixel of belt and frame */
        for (int y = 0; y < z->h; y++)
            for (int x = 0; x < z->w; x++) {
                bool edge = !x || !y || x == z->w - 1 || y == z->h - 1;
                int on;
                if (z->kind == ZONE_BELT) {             /* arrow heads that move its way */
                    int u = along ? x : -y, v = (along ? y : x) % 16, d = abs(v - 8);
                    on = d < 6 && ((u - run + (push > 0 ? d : -d)) & 31) < 3;
                } else if (z->kind == ZONE_SPEED) on = z->a < 100 ? (x / 2 * 7 + y / 2 * 13) % 31 == 0 : (x + 2 * y) % 32 < 2 && x % 32 < 20;
                else { int dx = x % 32 - 16, dy = y % 24 - 12, r = dx * dx + dy * dy * 2; on = r < 20 || (r > 90 && r < 150); }
                if (edge || on) dot(out, x0 + x, y0 + y, edge ? dark : light);
            }
    }
}

bool storms_active(void)
{
    return s_in && (s_storm.kind || s_in->weather.rain || s_in->nzones || s_in->field.keep || s_in->goal.width) && stadium_art_screen(0, 0, NULL, NULL);
}

void storms_draw(uint32_t *out)
{
    int x, y;
    if (!s_in || !stadium_art_screen(s_storm.x, s_storm.y, &x, &y)) return;
    unsigned long t = reg_frame();
    for (int i = 0; i < s_in->weather.rain * 14; i++) {          /* drops fall for 12 frames each, with the wind */
        unsigned long life = t + (unsigned long)i * 5, drop = life / 12 * 7919 + (unsigned long)i * 104729;
        int fall = (int)(life % 12), slant = s_in->air.wind_x > 0 ? 1 : s_in->air.wind_x < 0 ? -1 : 0;
        for (int k = 0; k < 6; k++) {
            int up = (11 - fall) * 8 + k;
            dot(out, (int)(drop % 256) - slant * up / 2, (int)(drop / 256 % 186) - up, cyc_render_color_value(0x21));
        }
    }
    if (!s_storm.kind) return;
    uint32_t white = cyc_render_color_value(0x30), grey = cyc_render_color_value(0x10), dark = cyc_render_color_value(0x00);
    if (s_storm.kind == STORM_TORNADO) {
        for (int h = 0; h < 96; h++) {
            int mid = x + (int)(4 * sin(h / 11.0 + t / 5.0)), half = 4 + h * h / 420 + h / 8;
            for (int i = -half; i <= half; i++) {
                int band = (h * 2 + i * 3 + (int)t * 3) / 12 % 3;
                if ((i + h) & 1 || abs(i) > half - 2) dot(out, mid + i, y - h, band == 0 ? white : band == 1 ? grey : dark);
            }
        }
        return;
    }
    if (s_storm.tick < BOLT_WARNING) {                  /* a shadow that closes in */
        int r = BOLT_REACH - s_storm.tick;
        if (t & 4) return;
        for (int i = -r; i <= r; i++) {
            int h = (int)(sqrt((double)(r * r - i * i)) / 2);
            dot(out, x + i, y - h, dark);
            dot(out, x + i, y + h, dark);
        }
        return;
    }
    uint32_t seed = (uint32_t)(s_storm.tick / 2) * 7919u + 1;
    for (int h = 0, px = x; y - h >= 0; h++) {
        if (h % 8 == 7) { seed = seed * 1103515245u + 12345u; px += (int)(seed >> 16 & 15) - 7; }
        for (int i = -2; i <= 2; i++) dot(out, px + i, y - h, abs(i) == 2 ? cyc_render_color_value(0x28) : white);
    }
}
