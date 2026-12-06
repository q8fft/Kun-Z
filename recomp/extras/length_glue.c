/* length_glue.c - a match on a pitch of another length (engine/length.h).
 *
 * The tick 0C:8000 in order, and how everybody's place reads meanwhile:
 *   8000  distances to the ball               true
 *   8006  contacts, tackles, the extras       true
 *   802A  the ball's turn                     true near the ball
 *   805B  each player's turn (to 8076)        true near him
 * The rest (zones, the phase, the goals, the minimap, the drawing) has the game's places. Passes and
 * directions ask for true ones themselves (engine_glue.c). At 0C:964B a formation's place has been
 * copied to the place aimed at, as the game knows it.
 * KUNZ_LENGTH_TRACE=1 prints true places every tick (tests/length_check.py).
 */
#include "registry.h"
#include "cyc_core.h"
#include "kunz_extras.h"
#include "mod_function_hooks.h"
#include "mod_savestate.h"
#include "ground.h"
#include "length.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DEPTH = 4 };
static struct { EngFrame frame[DEPTH]; int depth, more; } s;
static bool s_trace;
static const EngBus BUS = { reg_bus_rd, reg_bus_wr, NULL };

int kunz_length_more(void)
{
    const EngStadium *st = kunz_engine_match_stadium();
    return st ? st->more : 0;
}

static const EngFrame *now(void) { return s.depth ? &s.frame[s.depth - 1] : NULL; }

void kunz_length_begin(EngView view, int object)
{
    if (!s.depth) s.more = kunz_length_more();
    if (!s.more || cyc_mod_isolated() || s.depth == DEPTH) return;
    const EngFrame *outer = now();
    eng_frame_in(s.more, outer, &s.frame[s.depth++], &BUS, view, object);
}

void kunz_length_end(void)
{
    if (!s.depth || cyc_mod_isolated()) return;
    const EngFrame *f = &s.frame[--s.depth];
    eng_frame_out(s.more, now(), f, &BUS);
}

void kunz_length_point(void)            /* the place aimed at was given as the game knows it */
{
    if (!s.depth || cyc_mod_isolated()) return;
    int x = eng_frame_show(s.more, now(), eng_length_true(s.more, (reg_peek(0x50) | reg_peek(0x5E) << 8) * 256)) / 256;
    reg_poke(0x50, (uint8_t)x);
    reg_poke(0x5E, (uint8_t)(x >> 8));
}

int kunz_length_x(int x) { return eng_length_true(kunz_length_more(), x * 256) >> 8; }

/* The view keeps the ball where the game's does, and follows it as smoothly: the game's moves up to
 * 6 pixels a tick. */
enum { FOLLOW = 8, CUT = 256, PAUSE = 12 };
static int s_view;
static unsigned long s_view_frame;

static int view_wanted(void)
{
    int cam = reg_peek(0xD5) | reg_peek(0xD6) << 8, ball = reg_peek(0x4F) | reg_peek(0x5D) << 8;
    int at = ball < cam ? cam : ball > cam + 256 ? cam + 256 : ball;
    return kunz_length_x(at) - (at - cam);
}

static void follow(void)
{
    int go = view_wanted() - s_view;
    if (abs(go) < CUT && reg_frame() - s_view_frame < PAUSE) go = go > FOLLOW ? FOLLOW : go < -FOLLOW ? -FOLLOW : go;
    s_view += go;
    s_view_frame = reg_frame();
}

int kunz_length_camera(void) { return kunz_length_more() && reg_frame() - s_view_frame < PAUSE ? s_view : view_wanted(); }

static void trace(void)
{
    fprintf(stderr, "length: frame %lu more %d phase %02X ball %02X owner %d view %d %d |", reg_frame(), kunz_length_more(), reg_peek(0x0329), reg_peek(0x0408),
            reg_peek(0x032C), kunz_length_camera(), reg_peek(0xD7) | reg_peek(0xD8) << 8);
    for (uint16_t i = 0; i < 13; i++) {
        int x = (int16_t)(reg_peek((uint16_t)(0x43 + i)) | reg_peek((uint16_t)(0x51 + i)) << 8) * 256 + reg_peek((uint16_t)(0x35 + i));
        fprintf(stderr, " %d:%d:%d:%d:%02X:%d", x, eng_length_true(kunz_length_more(), x), reg_peek((uint16_t)(0x6D + i)) | reg_peek((uint16_t)(0x7B + i)) << 8,
                (int8_t)reg_peek((uint16_t)(0x03A1 + i)) * 256 + reg_peek((uint16_t)(0x0394 + i)), i < 12 ? reg_peek((uint16_t)(0x03FC + i)) : reg_peek(0x0408),
                (int16_t)(reg_peek((uint16_t)(0x97 + i)) | reg_peek((uint16_t)(0xA5 + i)) << 8));
    }
    fputc('\n', stderr);
}

static int on_tick(uint16_t a)
{
    (void)a;
    if (cyc_mod_isolated()) return 0;
    s.depth = 0;
    follow();
    if (s_trace) trace();
    kunz_length_begin(ENG_AS_TRUE, 0);
    return 0;
}
static int on_contacts(uint16_t a)  { (void)a; kunz_length_begin(ENG_AS_TRUE, 0); return 0; }
static int on_ball(uint16_t a)      { (void)a; kunz_length_begin(ENG_ABOUT, 12); return 0; }
static int on_player(uint16_t a)    { (void)a; kunz_length_begin(ENG_ABOUT, reg_peek(0x34)); return 0; }
static int on_end(uint16_t a)       { (void)a; kunz_length_end(); return 0; }
static int on_place(uint16_t a)     { (void)a; kunz_length_point(); return 0; }

static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } R[] = {
    { "kunz.length.tick", 0x8000, on_tick },
    { "kunz.length.zones", 0x8003, on_end },
    { "kunz.length.contacts", 0x8006, on_contacts },
    { "kunz.length.phase", 0x800F, on_end },
    { "kunz.length.ball", 0x802A, on_ball },
    { "kunz.length.players", 0x8056, on_end },
    { "kunz.length.player", 0x805B, on_player },
    { "kunz.length.drawing", 0x8076, on_end },
    { "kunz.length.place", 0x964B, on_place },
};
enum { HOOKS = sizeof R / sizeof R[0] };

/* A state may be saved in the middle of a tick, while places are read another way. */
static int state_get(uint8_t *buf, int cap)
{
    if (cap < (int)sizeof s) return -1;
    memcpy(buf, &s, sizeof s);
    return (int)sizeof s;
}

static int state_ok(const uint8_t *buf, int len) { (void)buf; return len == 0 || len == (int)sizeof s; }
static int state_set(const uint8_t *buf, int len)
{
    if (len != (int)sizeof s) return 0;
    memcpy(&s, buf, sizeof s);
    return 1;
}

/* Called when a loaded stadium has a length of its own. */
bool length_enable(void)
{
    if (!nes_mod_register_savestate_hook("kunz.length", state_get, state_set) || !nes_mod_register_savestate_validator("kunz.length", state_ok)) return false;
    s_trace = getenv("KUNZ_LENGTH_TRACE") != NULL;
    for (int i = 0; i < HOOKS; i++) if (!nes_mod_set_function_hook_enabled(R[i].id, 1)) return false;
    return length_kicks_enable();
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_length(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_length_constructor)(void) = register_length;
#pragma comment(linker, "/include:register_length_constructor")
static void __cdecl register_length(void)
#else
static void register_length(void) __attribute__((constructor));
static void register_length(void)
#endif
{
    for (int i = 0; i < HOOKS; i++)
        if (!nes_mod_register_function_entry_plugin(R[i].id, R[i].addr, R[i].fn)) fprintf(stderr, "kunz: length registration failed\n");
}
