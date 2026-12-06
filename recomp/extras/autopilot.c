/* autopilot.c - a test driver that plays pad 1 and writes what it pressed as a route.
 *
 *   --autopilot FILE   play pad 1 from the game's RAM and write every change of
 *                      its buttons to FILE as `<frame> <buttons>` lines, the
 *                      format of --input.
 *
 * It exists to make routes that reach parts of the game random input does not
 * reach in reasonable time: tournament rounds need won matches. The route it
 * writes is ordinary input: a check replays it with --input and the autopilot
 * off, so nothing the autopilot does is part of what a check proves. Inert
 * unless the option is given.
 *
 * The buttons are set where --input sets them: the host's input callback
 * (cyc_host_extras.h `input`) before frame F runs, from RAM as frame F-1 left
 * it, so the pad holds one value for the whole frame and the written route
 * replays bit for bit. (A hook on the pad routine 0F:FE7A was not enough: the
 * game also latches the pad on frames where that hook does not run, and a
 * replay then read a different value; found by comparing per-frame hashes.)
 *
 * Policy (deterministic; a function of RAM and the frame number):
 *   outside a match  tap START, then A, every 40 frames: title cursor 0 is
 *                    tournament 1P, the password screen ends on START (0000 =
 *                    round 0), A confirms the lineup prompt (default いいえ), the
 *                    strategy screen and the retry prompt (default はい);
 *   in a match       never START (it pauses); at a kickoff ($0329 & 7 = 0) tap A
 *                    (the kick is a pass); the pad-1 player (slot X with
 *                    $0439+X = $40) runs to the ball; holding it, dribbles
 *                    towards the goal at x $380 (y grows up the screen) and,
 *                    past x $140 (KUNZ_AUTOPILOT_SHOOT_X), shoots (B) on the stride that gives Kunio
 *                    his special shot; while a team-mate holds it, calls for
 *                    the pass (A); when an opponent holds it within TACKLE_DX
 *                    by TACKLE_DY, tackles (B).
 *   The match test is the sprite banks $052E-$0530 = 60 61 62.
 *   The route also gets `#` notes: each change of the round $0506, of the
 *   score in a match, and the ending ($DD bit 0).
 *
 * KUNZ_AUTOPILOT_PASSWORD=R (0-11): on the password screen (up from frame 81,
 * after the title's START at 80) enter round R's code, read from the user's
 * ROM (07:A872 + 4R), with the screen's own keys (07:A8A2:
 * DOWN raises the digit under the cursor, UP lowers it, RIGHT moves on),
 * then START; the tournament starts at round R.
 *
 * KUNZ_AUTOPILOT_FROM=F: before frame F the pads are what --input gave (a
 * route to a practice match, say) and the written route records both; from F
 * the autopilot plays pad 1, and pad 2 only taps A at kickoffs (side 2's
 * captain in a 2P match must kick off after a goal). KUNZ_AUTOPILOT_STEP=S (hex): shoot on stride S
 * instead of 07 (a registry player's `shot_step`); KUNZ_AUTOPILOT_SHOOT_X=X
 * (hex): shoot from x X on. KUNZ_AUTOPILOT_LANE=Y (hex): shoot straight along y Y.
 * KUNZ_AUTOPILOT_ORDER=1: pass at once, and tell whoever has the ball to shoot (B).
 */
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "cyc_mod.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { B_A = 0x80, B_B = 0x40, B_SELECT = 0x20, B_START = 0x10, B_UP = 0x08, B_DOWN = 0x04, B_LEFT = 0x02, B_RIGHT = 0x01 };

static int s_shoot_x = 0x140;        /* KUNZ_AUTOPILOT_SHOOT_X */
#define TACKLE_DX 0x18
#define TACKLE_DY 0x0C

static FILE *s_out;
static int s_last_buttons = -1;
static uint8_t s_buttons;
static unsigned long s_presses[3];   /* frames in a match, frames holding the ball, shots */
static int s_debug;                  /* KUNZ_AUTOPILOT_DEBUG=N: one state line per N match frames */
static unsigned long s_from;         /* KUNZ_AUTOPILOT_FROM */
static int s_step = 7;               /* KUNZ_AUTOPILOT_STEP */
static int s_last_pad2 = -1;
static int s_order;                  /* KUNZ_AUTOPILOT_ORDER */
static int s_lane = 0xE8;            /* KUNZ_AUTOPILOT_LANE */

/* The password entry: one tap (3 frames down, 3 up) per step from PW_FIRST. */
#define PW_FIRST 88
static uint8_t s_pw[64];
static int s_pw_n;

static bool password_plan(int round)
{
    size_t n = cyc_mod_copy_cart_payload(NULL, 0);
    uint8_t *cart = n ? malloc(n) : NULL;
    size_t o = 7u * 0x2000u + (0xA872u & 0x1FFFu) + 4u * (unsigned)round;
    bool ok = cart && round >= 0 && round < 12 && cyc_mod_copy_cart_payload(cart, n) == n && o + 4 <= n;
    for (int i = 0; ok && i < 4; i++) {
        int d = cart[o + i];
        if (d > 9) { ok = false; break; }
        for (int k = 0; k < (d <= 5 ? d : 10 - d); k++) s_pw[s_pw_n++] = d <= 5 ? B_DOWN : B_UP;
        s_pw[s_pw_n++] = B_RIGHT;
    }
    s_pw[s_pw_n++] = B_START;
    free(cart);
    if (!ok) fprintf(stderr, "autopilot: no password for round %d in this ROM\n", round);
    return ok;
}

static uint16_t w16(const uint8_t *ram, uint16_t hi, uint16_t lo) { return (uint16_t)(ram[hi] << 8 | ram[lo]); }

static int in_match(const uint8_t *ram)
{
    return ram[0x052E] == 0x60 && ram[0x052F] == 0x61 && ram[0x0530] == 0x62;
}
bool kunz_in_match(void) { return in_match(cyc_cpu_ram()); }

static uint8_t toward(int dx, int dy, int dead)
{
    uint8_t b = 0;
    if (dx > dead) b |= B_RIGHT; else if (dx < -dead) b |= B_LEFT;
    if (dy > dead) b |= B_UP; else if (dy < -dead) b |= B_DOWN;    /* y grows up the screen */
    return b;
}

static uint8_t decide(const uint8_t *ram, unsigned long f)
{
    if (s_pw_n && f >= PW_FIRST && f < PW_FIRST + 6u * (unsigned)s_pw_n) {
        unsigned long k = (f - PW_FIRST) / 6;
        return (f - PW_FIRST) % 6 < 3 ? s_pw[k] : 0;
    }
    if (!in_match(ram) || kunz_scene_on() == 1) {
        unsigned long t = f % 40;
        return t < 3 ? B_START : (t >= 20 && t < 23) ? B_A : 0;
    }
    s_presses[0]++;
    int me = 2;
    for (int x = 0; x < 6; x++)
        if (ram[0x0439 + x] == 0x40) { me = x; break; }
    int px = w16(ram, (uint16_t)(0x51 + me), (uint16_t)(0x43 + me)), py = w16(ram, (uint16_t)(0x7B + me), (uint16_t)(0x6D + me));
    int bx = w16(ram, 0x5D, 0x4F), by = w16(ram, 0x87, 0x79);
    int state = ram[0x0408] & 0x7F, owner = ram[0x032C];
    int pulse = (f & 3) < 2;
    if (s_debug && f % (unsigned long)s_debug == 0)
        fprintf(stderr, "autopilot: frame %lu phase %02X state %02X owner %02X me %d %03X,%03X ball %03X,%03X score %02X-%02X step %02X\n",
                f, ram[0x0329], ram[0x0408], owner, me, px, py, bx, by, ram[0x050B], ram[0x050C], ram[0x0180]);
    if ((ram[0x0329] & 7) == 0)                  /* kickoff phase: the kick is a pass (A) */
        return pulse ? B_A : 0;
    if (state == 3 && owner == me) {
        s_presses[1]++;
        uint8_t b = (uint8_t)(B_RIGHT | toward(0, s_lane - py, 6));
        if (s_order) return (uint8_t)(b | (f % 40 < 3 ? B_A : 0));
        /* Kunio's special shot: B while half his running step counter ($0180,
         * pad 0) equals 0D:B392[class 0] = 07 */
        if (px > s_shoot_x && ram[0x0180] == s_step && !(s_buttons & B_B)) { b |= B_B; s_presses[2]++; }
        return b;
    }
    if (state == 3 && owner < 6 && s_order) return (uint8_t)(B_RIGHT | (f % 30 < 3 ? B_B : 0));
    if (state == 3 && owner < 6)
        return (uint8_t)(toward(bx - px, by - py, 6) | (pulse ? B_A : 0));
    if (state == 3 && owner >= 6 && abs(bx - px) < TACKLE_DX && abs(by - py) < TACKLE_DY && !(s_buttons & B_B))
        return (uint8_t)(toward(bx - px, by - py, 2) | B_B);           /* an opponent holds it: tackle */
    return toward(bx - px, by - py, 3);
}

static void write_step(unsigned long frame, uint8_t b, const char *port)
{
    static const struct { uint8_t bit; const char *name; } N[] = {
        { B_A, "A" }, { B_B, "B" }, { B_SELECT, "SELECT" }, { B_START, "START" },
        { B_UP, "UP" }, { B_DOWN, "DOWN" }, { B_LEFT, "LEFT" }, { B_RIGHT, "RIGHT" },
    };
    char line[64];
    size_t n = 0;
    line[0] = 0;
    for (unsigned i = 0; i < sizeof(N) / sizeof(N[0]); i++)
        if (b & N[i].bit) n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", n ? "+" : "", N[i].name);
    fprintf(s_out, "%lu %s%s\n", frame, port, n ? line : "-");
}

/* The host's input callback, before frame reg_frame() runs. */
void kunz_autopilot_input(uint8_t buttons[2])
{
    if (!s_out) return;
    const uint8_t *ram = cyc_cpu_ram();
    unsigned long f = reg_frame();
    static int round = -1, ending = 0;
    if (ram[0x0506] != round) {                  /* notes for the reader; --input skips '#' lines */
        round = ram[0x0506];
        fprintf(s_out, "# frame %lu: round $0506 = %02X\n", f, round);
    }
    if ((ram[0xDD] & 1) && !ending) { ending = 1; fprintf(s_out, "# frame %lu: ending ($DD bit 0 set)\n", f); }
    static int score = -1;
    if (in_match(ram) && (ram[0x050B] << 8 | ram[0x050C]) != score) {
        score = ram[0x050B] << 8 | ram[0x050C];
        fprintf(s_out, "# frame %lu: score %02X-%02X\n", f, ram[0x050B], ram[0x050C]);
    }
    if (f < s_from) {                            /* the route's part: record both pads as given */
        if (buttons[1] != s_last_pad2) { write_step(f, buttons[1], "2:"); s_last_pad2 = buttons[1]; }
        s_buttons = buttons[0];
    } else {
        /* pad 2 (side 2's captain in a 2P match) only kicks off, or the match
         * would wait for it after every goal */
        buttons[1] = (in_match(ram) && (ram[0x0329] & 7) == 0 && (f & 3) < 2) ? B_A : 0;
        if (buttons[1] != s_last_pad2) { write_step(f, buttons[1], "2:"); s_last_pad2 = buttons[1]; }
        s_buttons = decide(ram, f);
    }
    if (s_buttons != s_last_buttons) { write_step(f, s_buttons, ""); s_last_buttons = s_buttons; }
    buttons[0] = s_buttons;
}

static void report(void)
{
    if (!s_out) return;
    fprintf(s_out, "# autopilot: %lu match frames, %lu holding the ball, %lu shot presses\n",
            s_presses[0], s_presses[1], s_presses[2]);
    fclose(s_out);
    s_out = NULL;
}

bool kunz_autopilot_open(const char *path)
{
    s_out = fopen(path, "w");
    if (!s_out) { fprintf(stderr, "autopilot: cannot write %s\n", path); return false; }
    fprintf(s_out, "# written by --autopilot (recomp/extras/autopilot.c): pad 1 only\n");
    atexit(report);
    if (getenv("KUNZ_AUTOPILOT_DEBUG")) { s_debug = atoi(getenv("KUNZ_AUTOPILOT_DEBUG")); if (s_debug <= 0) s_debug = 30; }
    if (getenv("KUNZ_AUTOPILOT_FROM")) s_from = strtoul(getenv("KUNZ_AUTOPILOT_FROM"), NULL, 10);
    if (getenv("KUNZ_AUTOPILOT_SHOOT_X")) s_shoot_x = (int)strtol(getenv("KUNZ_AUTOPILOT_SHOOT_X"), NULL, 16);
    if (getenv("KUNZ_AUTOPILOT_LANE")) s_lane = (int)strtol(getenv("KUNZ_AUTOPILOT_LANE"), NULL, 16);
    s_order = getenv("KUNZ_AUTOPILOT_ORDER") != NULL;
    if (getenv("KUNZ_AUTOPILOT_STEP")) s_step = (int)strtol(getenv("KUNZ_AUTOPILOT_STEP"), NULL, 16);
    if (getenv("KUNZ_AUTOPILOT_PASSWORD") && !password_plan(atoi(getenv("KUNZ_AUTOPILOT_PASSWORD")))) return false;
    return true;
}
