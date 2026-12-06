/* techniques.c - players' own actions (engine/techniques.h) in the game's tick.
 *
 *   0C:9B75  the players' state machine runs for player $34. While he does his
 *            technique the engine runs it instead, and the original is skipped.
 *
 * The knock-downs a technique makes are the game's own, made at the tackles' turn
 * of the next tick (moves.c). KUNZ_TECHNIQUE_TRACE=1 prints each tick
 * (tests/techniques_check.py).
 */
#include "registry.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"
#include "kunz_extras.h"

#include "ai_decide.h"
#include "techniques.h"

#include <stdlib.h>

enum { PLAYERS = 12, SELECT = 0x20, LOOK = 16, SPECIAL_Z = 12, KICKING = 0x94 };

static int      s_trace;
static EngAct   s_act[PLAYERS];
static uint8_t  s_look[PLAYERS];                        /* ticks until a CPU player thinks of it again */
static const EngBus BUS = { reg_bus_rd, reg_bus_wr, NULL };

static const EngTechnique *technique_of(int x)
{
    const RegTeam *t = reg_side_team(x >= 6);
    int m = t ? reg_slot_member(t, x) : -1;
    return m < 0 ? NULL : t->player[m].technique;
}

const EngTechnique *kunz_technique_now(int x, int *phase, int *tick)
{
    if (x >= PLAYERS || !s_act[x].t) return NULL;
    *phase = s_act[x].phase;
    *tick = s_act[x].tick;
    return s_act[x].t;
}

static bool wanted(const EngTechnique *t, int x, int pad)
{
    if (pad >= 0) return (reg_peek((uint16_t)(0xD1 + (reg_peek((uint16_t)(0x0439 + x)) & 1))) & SELECT) != 0;
    if (s_look[x]) { s_look[x]--; return false; }
    if (!eng_technique_when(t, &BUS, x)) return false;
    s_look[x] = LOOK - 1;
    EngRegs r = { 0 };
    return (unsigned)eng_rng(&BUS, &r) * 100 >> 8 < t->cpu;
}

static int axis(unsigned lo, unsigned hi) { return (int16_t)(reg_peek((uint16_t)lo) | reg_peek((uint16_t)hi) << 8); }
static int s_ball[2];                                   /* traces: where the ball was before the tick */

static void trace(int x, const char *what, const EngTechnique *t)
{
    fprintf(stderr, "technique: frame %lu %s %d %s phase %d tick %d state %02X air %d stamina %d pose %02X face %02X dir %02X human %d ball %d:%d", reg_frame(), what, x,
            t->key, s_act[x].phase, s_act[x].tick, reg_peek((uint16_t)(0x03FC + x)), reg_peek((uint16_t)(0x0439 + x)) >> 7,
            reg_peek((uint16_t)(0x0184 + x)), reg_peek((uint16_t)(0xC0 + x)), reg_peek((uint16_t)(0x0348 + x)), reg_peek((uint16_t)(0x0355 + x)),
            reg_peek((uint16_t)(0x0439 + x)) >> 6 & 1, s_ball[0], s_ball[1]);
    for (unsigned o = 0; o < 13; o++)
        fprintf(stderr, " %02X:%d:%d:%d", reg_peek((uint16_t)(o < 12 ? 0x03FCu + o : 0x0408u)) & 0x7F,
                axis(0x43u + o, 0x51u + o), axis(0x6Du + o, 0x7Bu + o), axis(0x97u + o, 0xA5u + o));
    fputc('\n', stderr);
}

static int s_kicker = -1, s_shot;                        /* who just kicked; the special shot it is, or 0 */

/* The game's own kick release (0D:AF61), at the step of his run in which it happens. It
 * writes to the mapper, so the machine runs it itself: the RTS from here goes there. */
static void kick(int x, const EngTechniquePhase *p)
{
    if (reg_peek(0x032C) != x || (reg_peek(0x0408) & 0x7F) != 3) return;
    int kind = p->kick == KICK_SHOT;
    reg_poke((uint16_t)(0x03FC + x), (uint8_t)(KICKING + kind));        /* the release takes the ball's place from it */
    reg_poke((uint16_t)(0x0421 + x), (uint8_t)kind);
    reg_poke((uint16_t)(0x033B + x), reg_peek((uint16_t)(0xAFEF + kind)));
    CycModRegs r;
    cyc_mod_regs(&r);
    reg_poke((uint16_t)(0x0100 | r.s), 0xAF);
    reg_poke((uint16_t)(0x0100 | (uint8_t)(r.s - 1)), 0x60);
    r.s = (uint8_t)(r.s - 2);
    r.x = (uint8_t)x;
    cyc_mod_set_regs(&r);
    s_kicker = x;
    s_shot = kind ? p->shot : 0;
    if (s_trace) fprintf(stderr, "technique: frame %lu kick %d\n", reg_frame(), x);
}

/* The next tick begins: the ball flies after this. */
void techniques_turn(void)
{
    if (s_kicker < 0) return;
    if (s_act[s_kicker].t && (reg_peek((uint16_t)(0x03FC + s_kicker)) | 1) == (KICKING | 1)) reg_poke((uint16_t)(0x03FC + s_kicker), 0x80);
    s_kicker = -1;
    if (!s_shot) return;
    if ((reg_peek(0x0408) & 0x7F) >= 8) {
        reg_poke(0x017F, (uint8_t)s_shot);
        if (axis(0xA3, 0xB1) > SPECIAL_Z) reg_poke(0xA3, SPECIAL_Z);     /* they keep their height: above the bar they never land */
        reg_poke(0x0408, 8);
    }
    if (s_trace) fprintf(stderr, "technique: frame %lu shot %02X ball %02X\n", reg_frame(), reg_peek(0x017F), reg_peek(0x0408));
    s_shot = 0;
}

static int on_player(uint16_t addr)
{
    (void)addr;
    int x = reg_peek(0x34);
    if (x >= PLAYERS || cyc_mod_isolated()) return 0;
    if (kunz_shootout_watches(x)) return 1;
    const EngTechnique *t = technique_of(x);
    EngAct *a = &s_act[x];
    if (a->wait) a->wait--;
    if (!t) { a->t = NULL; return 0; }
    uint8_t flags = reg_peek((uint16_t)(0x0439 + x));
    int pad = flags & 0x40 ? reg_peek((uint16_t)(0xD3 + (flags & 1))) : -1;
    if (!a->t) {
        if (!eng_technique_ready(t, a, &BUS, x) || !wanted(t, x, pad)) return 0;
        if (s_trace) trace(x, "start", t);
        eng_technique_start(t, a, &BUS, x);
        if (t->sound[0]) kunz_audio_sound(t->sound, false);
    }
    const EngTechniquePhase *began;
    s_ball[0] = axis(0x4F, 0x5D);
    s_ball[1] = axis(0x79, 0x87);
    bool on = eng_technique_tick(a, &BUS, x, pad, &began);
    if (s_trace) trace(x, on ? "tick" : "end", t);
    if (began && began->kick) kick(x, began);
    if (began && began->strike) moves_strike(x, began->strike, began->move);
    return on;
}

/* A state was loaded: nobody is in the middle of one. */
void kunz_techniques_state_loaded(void)
{
    for (int x = 0; x < PLAYERS; x++) s_act[x] = (EngAct){ 0 };
}

/* Called when a loaded team has a player with a technique. */
bool techniques_enable(void)
{
    s_trace = getenv("KUNZ_TECHNIQUE_TRACE") != NULL;
    return nes_mod_set_function_hook_enabled("kunz.technique", 1);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_techniques(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_techniques_constructor)(void) = register_techniques;
#pragma comment(linker, "/include:register_techniques_constructor")
static void __cdecl register_techniques(void)
#else
static void register_techniques(void) __attribute__((constructor));
static void register_techniques(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.technique", 0x9B75, on_player))
        fprintf(stderr, "kunz: techniques registration failed\n");
}
