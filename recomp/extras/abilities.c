/* abilities.c - players' own abilities (a team file's [player N] keys).
 *
 * The original game has none of these: every player controls the ball at the
 * same distance, shoots at the same speed and is knocked down by any shot.
 *
 *   reach = N   the ball is his N pixels further away on every side
 *   power = N   speed of his ordinary shots (the game: 38 for everyone)
 *   trap  = N   chance in percent to stop a shot dead and keep the ball
 *               instead of being knocked down
 *   curve = N   his ordinary shots turn up or down the pitch in flight, N of
 *               a circle's 256 steps per tick: a person holds up or down, the
 *               computer takes the side of the goal the keeper left
 *
 * They act inside the game's own contact and kick code, for
 * registry players with the key only:
 *   09:B518 CMP #$05      |dy| to the ball, pre-filter of the body test: reach
 *   09:B670 JSR $B7B2     body against ball: the player's box grows by reach
 *   09:B68E JSR $B800     sliding, jumping...: the action's box grows by reach
 *   09:B952 LDX $0100     a contact is handled: trap
 *   0D:A919 LDA #$60      an ordinary shot starts: power
 *   0D:A95D JSR $AC6F     a shot is about to advance along its direction: curve
 * A field player's reach does not help a shot to hit him.
 * KUNZ_ABILITY_TRACE=1 prints every test and roll (tests/abilities_check.py).
 */
#include "registry.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"

#include "ai_decide.h"

#include <stdlib.h>

enum { DOWN = 0x04, UP = 0x08 };       /* pad bits */

static int s_trace;

static uint8_t ram(unsigned a) { return cyc_cpu_ram()[a & 0x7FF]; }
static bool shot_flying(void) { uint8_t b = ram(0x0408) & 0x7F; return b == 8 || b == 9; }

static const RegPlayer *owner(int slot, uint16_t bit)
{
    const RegTeam *t = slot < 12 ? reg_side_team(slot >= 6) : NULL;
    int m = t ? reg_slot_member(t, slot) : -1;
    return m >= 0 && (t->player[m].own & bit) ? &t->player[m] : NULL;
}

/* Pixels of reach slot `slot` has on the ball now. */
static int reach_of(int slot)
{
    const RegPlayer *p = owner(slot, OWN_REACH);
    if (!p || (shot_flying() && slot % 6 != 5)) return 0;
    return p->reach;
}

static int on_near(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    int reach = reach_of(r.x);
    if (!reach) return 0;
    r.a = r.a > reach ? (uint8_t)(r.a - reach) : 0;
    reg_set_nz(&r, r.a);
    cyc_mod_set_regs(&r);
    return 0;
}

/* Move a box's low corner (lo, hi) down by n and widen it by `more`. */
static void grow(unsigned lo, unsigned width, int n, int more)
{
    unsigned v = ram(lo) | ram(lo + 1) << 8, w = ram(width) + (unsigned)more;
    v -= (unsigned)n;
    reg_poke((uint16_t)lo, (uint8_t)v);
    reg_poke((uint16_t)(lo + 1), (uint8_t)(v >> 8));
    reg_poke((uint16_t)width, (uint8_t)(w > 255 ? 255 : w));
}

static int box(int slot, unsigned x, unsigned wx, unsigned y, unsigned wy, unsigned wz, const char *what)
{
    int reach = reach_of(slot);
    if (!reach) return 0;
    if (s_trace && !cyc_mod_isolated()) {
        fprintf(stderr, "ability: frame %lu %s slot %d reach %d box", reg_frame(), what, slot, reach);
        for (unsigned a = 0x19; a <= 0x2A; a++) fprintf(stderr, " %02X", ram(a));
        fprintf(stderr, " ball %02X", ram(0x0408));
        fputc('\n', stderr);
    }
    grow(x, wx, reach, 2 * reach);
    if (y) grow(y, wy, reach, 2 * reach);
    unsigned h = ram(wz) + (unsigned)reach;             /* up, not down */
    reg_poke((uint16_t)wz, (uint8_t)(h > 255 ? 255 : h));
    return 0;
}
static int on_body(uint16_t addr) { (void)addr; return box(ram(0x0100), 0x25, 0x23, 0, 0, 0x24, "body"); }
static int on_action(uint16_t addr) { (void)addr; return box(ram(0x0034), 0x1C, 0x19, 0x1E, 0x1A, 0x1B, "action"); }

/* Traces only: the game's own answer (carry) to the two tests. */
static int result(int slot, const char *what)
{
    CycModRegs r;
    if (cyc_mod_isolated() || !owner(slot, 0xFFFF)) return 0;
    cyc_mod_regs(&r);
    fprintf(stderr, "ability: frame %lu %s slot %d hit %d\n", reg_frame(), what, slot, r.p & 1);
    return 0;
}
static int on_body_result(uint16_t addr) { (void)addr; return result(ram(0x0100), "body"); }
static int on_action_result(uint16_t addr) { (void)addr; return result(ram(0x0034), "action"); }

static int on_contact(uint16_t addr)
{
    (void)addr;
    int slot = ram(0x0100);
    if (s_trace && !cyc_mod_isolated() && owner(slot, 0xFFFF))
        fprintf(stderr, "ability: frame %lu contact slot %d type %u ball %02X\n", reg_frame(), slot, ram(0x0101), ram(0x0408));
    const RegPlayer *p = owner(slot, OWN_TRAP);
    if (!p || cyc_mod_isolated() || ram(0x0101) != 5 || slot % 6 == 5) return 0;
    CycModRegs c;
    cyc_mod_regs(&c);
    uint8_t r17 = ram(0x17), r18 = ram(0x18);
    EngRegs r = { c.a, c.x, c.y, c.s, c.p };
    unsigned roll = (unsigned)eng_rng(&(EngBus){ reg_bus_rd, reg_bus_wr, NULL }, &r) * 100 >> 8;
    bool held = roll < p->trap;
    if (s_trace)
        fprintf(stderr, "ability: frame %lu trap slot %d rate %u rng %02X %02X held %d\n", reg_frame(), slot, p->trap, r17, r18, held);
    if (!held) return 0;
    reg_poke(0x0408, 0x03);                             /* 09:B96C: the ball is his, and he faces it */
    reg_poke((uint16_t)(0x0348 + slot), (ram(0x0499 + (unsigned)slot) ^ 0x80) & 0x80);
    return 1;
}

static int on_shot_start(uint16_t addr)
{
    (void)addr;
    const RegPlayer *p = ram(0x017F) & 0x80 ? NULL : owner(ram(0x032C), OWN_POWER);
    if (!p) return 0;
    reg_poke(0x036E, p->power);
    if (s_trace && !cyc_mod_isolated())
        fprintf(stderr, "ability: frame %lu power slot %u speed %02X\n", reg_frame(), ram(0x032C), p->power);
    return 0;
}

static int on_shot_tick(uint16_t addr)
{
    (void)addr;
    unsigned slot = ram(0x032C);
    const RegPlayer *p = ram(0x017F) & 0x80 ? NULL : owner((int)slot, OWN_CURVE);
    if (!p) return 0;
    uint8_t flags = ram(0x0439 + slot), dir = ram(0x0361), pad;
    if (flags & 0x40) pad = ram(0xD3 + (flags & 1u)) & (UP | DOWN);
    else {                                              /* the post the game's own CPU aims at (0D:B06C) */
        unsigned keeper = slot < 6 ? 11 : 5, y = ram(0x79) | ram(0x87) << 8;
        unsigned post = (ram(0x6D + keeper) | ram(0x7B + keeper) << 8) >= 0xE8 ? 0xC0 : 0x100;
        pad = y + 4 < post ? UP : y > post + 4 ? DOWN : 0;
    }
    if (pad != UP && pad != DOWN) return 0;
    /* 00 is up the pitch, 40 right, 80 down it, C0 left: never past straight up or down */
    int turn = (int8_t)((pad == UP ? 0x00 : 0x80) - dir);
    if (turn == -128) return 0;
    uint8_t to = (uint8_t)(dir + (turn > p->curve ? p->curve : turn < -p->curve ? -p->curve : turn));
    reg_poke(0x0361, to);
    if (s_trace && !cyc_mod_isolated())
        fprintf(stderr, "ability: frame %lu curve slot %u %s %s dir %02X %02X\n", reg_frame(), slot, flags & 0x40 ? "human" : "cpu",
                pad == UP ? "up" : "down", dir, to);
    return 0;
}

/* Traces only: ball and players at each frame's end. */
void abilities_frame_end(void)
{
    if (!s_trace) return;
    fprintf(stderr, "state: frame %lu ball %02X owner %02X tick %02X shot %02X speed %02X x %02X%02X y %02X%02X players", reg_frame(),
            ram(0x0408), ram(0x032C), ram(0x0110), ram(0x017F), ram(0x036E), ram(0x5D), ram(0x4F), ram(0x87), ram(0x79));
    for (unsigned i = 0; i < 12; i++) fprintf(stderr, " %02X", ram(0x03FC + i));
    fputs(" members", stderr);
    for (unsigned i = 0; i < 12; i++) fprintf(stderr, " %02X", ram(0x0451 + i));
    fputs(" at", stderr);                                /* each player's x,y in pixels */
    for (unsigned i = 0; i < 12; i++) fprintf(stderr, " %02X%02X,%02X%02X", ram(0x51 + i), ram(0x43 + i), ram(0x7B + i), ram(0x6D + i));
    fputs("\n", stderr);
}

static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } H[] = {
    { "kunz.ability.near", 0xB518, on_near },     { "kunz.ability.body", 0xB670, on_body },
    { "kunz.ability.action", 0xB68E, on_action }, { "kunz.ability.contact", 0xB952, on_contact },
    { "kunz.ability.power", 0xA919, on_shot_start }, { "kunz.ability.curve", 0xA95D, on_shot_tick },
    { "kunz.ability.bodyhit", 0xB673, on_body_result }, { "kunz.ability.actionhit", 0xB691, on_action_result },
};

/* Called when a loaded team has a player with an ability. */
bool abilities_enable(void)
{
    s_trace = getenv("KUNZ_ABILITY_TRACE") != NULL;
    for (unsigned i = 0; i < sizeof(H) / sizeof(H[0]) - (s_trace ? 0 : 2); i++)   /* the last two only trace */
        if (!nes_mod_set_function_hook_enabled(H[i].id, 1)) return false;
    return true;
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_abilities(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_abilities_constructor)(void) = register_abilities;
#pragma comment(linker, "/include:register_abilities_constructor")
static void __cdecl register_abilities(void)
#else
static void register_abilities(void) __attribute__((constructor));
static void register_abilities(void)
#endif
{
    for (unsigned i = 0; i < sizeof(H) / sizeof(H[0]); i++)
        if (!nes_mod_register_function_entry_plugin(H[i].id, H[i].addr, H[i].fn))
            fprintf(stderr, "kunz: abilities registration failed (%s)\n", H[i].id);
}
