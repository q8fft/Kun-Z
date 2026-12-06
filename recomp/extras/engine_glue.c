/* engine_glue.c - connects engine/ (ports + content) to the recompiled machine.
 *
 * Owned routines: the ROM routine keeps
 * running for original content, and with --shadow the engine's C port is run
 * beside it on every call and must leave the same machine:
 *   1. the original runs on a scratch copy of the machine
 *      (cyc_mod_isolate_begin / cyc_mod_call), with the hook sites allowed so
 *      registry value substitutions apply inside it as they do live;
 *   2. the port runs on a copy of the live CPU RAM, reading $0508/$0509
 *      through the registry's view (reg_team_view) as unported readers do;
 *   3. CPU RAM (except the dead stack below S) and A X Y N V Z C must match.
 * Nothing in the live machine changes; the hook returns 0 and the ROM
 * routine runs. A run with --shadow prints one summary line per routine at
 * exit ("shadow: <routine> calls N mismatches M skipped K").
 * --shadow-fuzz N adds N comparisons on random inputs per live call.
 *
 * Owned routines:
 *   kunz.engine.decide     05:AB00  AI decision roll (engine/ai_decide.c)
 *   kunz.field.test        05:B53B  the pitch's lines (engine/field.c)
 *   kunz.engine.zone       0C:8737  zone flag (engine/tactics.c)
 *   kunz.engine.formation  0C:96D9  formation target (engine/tactics.c)
 *   kunz.tactics.role      0C:962D  walking to a target: a content tactic's role renews it
 *   kunz.ground.slide      0C:9DE1  slide entry (engine/ground.c)
 *   kunz.ground.decay      0C:9E05  player slide decay
 *   kunz.ground.fric_x     0D:A716  ball vx friction
 *   kunz.ground.fric_y     0D:A756  ball vy friction
 *   kunz.ground.bounce     0D:A7AE  ball bounce
 *   kunz.ground.stones     05:B3BA  stone hazard test
 *
 * Passes (engine/kicks.c): kunz.kick.pass_target 0D:B24C, pass_way 0D:B1DD,
 * pass_flight 0D:B680 and direction 0D:B3AB are shadowed; the first three run
 * live for a player with a .kick of his own, and kunz.kick.roll (0D:B1C9) and
 * kunz.kick.aim (0D:B0F6) are his alone. KUNZ_KICK_TRACE=1 prints his kicks.
 *
 * Content stadiums (engine/ground.h; loaded by --content from DIR/stadiums,
 * chosen with --stadium KEY), practice/VS matches only: the ground chosen at
 * 0F:E672 becomes the stadium's base ground (its look), and the six routines
 * above run live on the stadium's window. Two readers sit inside larger
 * routines and get the stadium's value at the consuming instruction:
 *   kunz.ground.ball_decay 0D:A67E  BCS after $036E - $A6A1[g]
 *   kunz.ground.kick       0D:A2FF  BNE after CMP #$04 (ice kick)
 * A stone hit runs the ROM's own tail (0D:B498: sound $41, $19 |= $80): the
 * hook returns through it. KUNZ_GROUND_TRACE=1 prints one line per content
 * call.
 *
 * Content tactics (engine/tactics.h; loaded by --content from DIR/tactics):
 * for a side whose registry team names a tactic (`tactic = <key>`), the
 * engine runs 0C:8737 and 0C:96D9 live on the tactic's window and the ROM
 * routine is skipped. KUNZ_TACTIC_TRACE=1 prints one line per content call.
 *
 * Content AI profiles (engine/ai_profile.h; enabled by --ai / --content): for
 * a player whose `ai` names a profile, the engine's roll runs live and the
 * ROM routine is skipped; every other call runs the ROM (and the shadow
 * comparison with --shadow). KUNZ_AI_TRACE=1 prints one line per content
 * call: "ai: frame F slot S type T rng R17 R18 outcome O".
 *
 * Content match rules (engine/rules.h; loaded by --content, chosen by
 * --rules KEY), practice/VS matches only:
 *   kunz.rules.start    0F:E886  STY $050F: the period's length
 *   kunz.rules.end      06:8D47  the period ran out: extra time on a draw
 *   and once per frame the golden goal. KUNZ_RULES_TRACE=1 prints each event.
 *
 * Content special shots (engine/shots.h; enabled by --shots / --content):
 * for $017F above $95 the engine runs the shot; original ids run the ROM.
 *   kunz.shots.launch   0D:AB3E  launch speed
 *   kunz.shots.tick     0D:AC6F  per-tick flight, returns the carry
 *   kunz.shots.sprite   0D:A9ED  ball sprite
 * and what the ball does to the players it touches (the file's [hit] and
 * [keeper]; bank 09's contact code), for content ids only:
 *   kunz.shots.hit           09:B9C4  a field player is knocked: `through` returns
 *   kunz.shots.hit_ball      09:B9D1  carry of 09:BA7E: `stop` clears it (the
 *                                     ordinary-shot path); marks the knock
 *   kunz.shots.hit_active    09:BAA7  same for players in action states $12+
 *   kunz.shots.keeper        09:BA31  the keeper's roll result $017E (`save`)
 *   kunz.shots.keeper_active 09:BADD  same for a diving keeper
 *   kunz.shots.knock         0D:A243  the marked player's fall: launch and push
 * KUNZ_HIT_TRACE=1 prints one line per event and, at each frame end, the
 * state of every player who is falling (for tests/shot_hit_check.py).
 */
#include "registry.h"
#include "kunz_extras.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"

#include "ai_decide.h"
#include "ai_profile.h"
#include "shootout.h"
#include "crowd.h"
#include "contact.h"
#include "content.h"
#include "shots.h"
#include "moves.h"
#include "kicks.h"
#include "techniques.h"
#include "music.h"
#include "tactics.h"
#include "ground.h"
#include "ball.h"
#include "motion.h"

#include <stdlib.h>
#include <string.h>

static EngContent s_content;
static int        s_content_state;          /* 0 not tried, 1 loaded, -1 failed */
static bool       s_shadow, s_busy, s_control;
static EngGroundWindow s_ground_rom;
static EngContactBoxes s_boxes;
static bool            s_boxes_ok;
static bool       s_ground_ok;
static EngKickWindow s_kick_rom;
static bool       s_kick_trace;
static EngBallWindow s_ball_rom;
static uint8_t   *s_cart;
static size_t     s_cart_len;

static uint8_t rom_byte(void *user, unsigned bank, uint16_t addr)
{
    (void)user;
    size_t o = (size_t)bank * 0x2000u + (addr & 0x1FFFu);
    return o < s_cart_len ? s_cart[o] : 0;
}

/* The original pack, decoded once from the loaded cartridge (never saved). */
static const EngContent *content(void)
{
    if (s_content_state == 0) {
        s_cart_len = cyc_mod_copy_cart_payload(NULL, 0);
        s_cart = s_cart_len ? malloc(s_cart_len) : NULL;
        bool ok = s_cart && cyc_mod_copy_cart_payload(s_cart, s_cart_len) == s_cart_len
                  && eng_content_load_original(&s_content, rom_byte, NULL);
        s_ground_ok = ok && eng_ground_window_original(rom_byte, NULL, &s_ground_rom);
        s_ground_ok = s_ground_ok && eng_ball_window_original(rom_byte, NULL, &s_ground_rom, &s_ball_rom);
        s_boxes_ok = ok && eng_contact_boxes_original(rom_byte, NULL, &s_boxes);
        if (ok && !s_boxes_ok) fprintf(stderr, "engine: the contact boxes are not where expected\n");
        if (ok && !s_ground_ok) fprintf(stderr, "engine: the ground tables are not where expected\n");
        ok = ok && eng_kick_window_original(rom_byte, NULL, &s_kick_rom);
        free(s_cart);
        s_cart = NULL;
        s_content_state = ok ? 1 : -1;
        if (!ok) fprintf(stderr, "engine: could not decode the original pack from the cartridge\n");
    }
    return s_content_state == 1 ? &s_content : NULL;
}

/* ---- buses -------------------------------------------------------------------- */

/* The live machine: reads CPU RAM, writes through cyc_mod_poke. */
static uint8_t live_rd(void *user, uint16_t a) { (void)user; return cyc_cpu_ram()[a & 0x7FF]; }
static void    live_wr(void *user, uint16_t a, uint8_t v) { (void)user; cyc_mod_poke(a, v); }
static const EngBus LIVE = { live_rd, live_wr, NULL };

typedef struct { uint8_t ram[0x800]; } RamCopy;

static uint8_t copy_rd(void *user, uint16_t a)
{
    uint8_t v = ((RamCopy *)user)->ram[a & 0x7FF];
    if (a == 0x0508 || a == 0x0509) v = reg_team_view(a, v);
    return v;
}
static void copy_wr(void *user, uint16_t a, uint8_t v) { ((RamCopy *)user)->ram[a & 0x7FF] = v; }

/* 05:AB3A's registry substitution, evaluated on the RAM the port runs on. */
static uint8_t class_view(void *user, uint8_t slot, uint8_t rom_class, uint8_t useperm)
{
    return team_play_ai_class(((const RamCopy *)user)->ram, slot, rom_class, useperm);
}

/* ---- shadow verification ------------------------------------------------------ */

typedef struct {
    const char   *name;
    unsigned long calls, mismatches, skipped;
    bool          reported_first;
} ShadowStat;

static ShadowStat s_decide = { "ai_decide 05:AB00", 0, 0, 0, false };
static ShadowStat s_zone = { "zone_flag 0C:8737", 0, 0, 0, false };
static ShadowStat s_form = { "formation_target 0C:96D9", 0, 0, 0, false };
static ShadowStat s_gstat[6] = {
    { "ground_slide 0C:9DE1", 0, 0, 0, false }, { "ground_decay 0C:9E05", 0, 0, 0, false },
    { "ground_friction_x 0D:A716", 0, 0, 0, false }, { "ground_friction_y 0D:A756", 0, 0, 0, false },
    { "ground_bounce 0D:A7AE", 0, 0, 0, false }, { "ground_stones 05:B3BA", 0, 0, 0, false },
};

static void mismatch(ShadowStat *st, const char *what, unsigned addr, unsigned want, unsigned got)
{
    if (!st->reported_first) {
        fprintf(stderr, "shadow: %s first mismatch at frame %lu: %s %04X original %02X port %02X\n",
                st->name, reg_frame(), what, addr, want, got);
        st->reported_first = true;
    }
}

/* Compare the port's machine with the original's. */
static bool same(ShadowStat *st, const uint8_t *orig_ram, const CycModRegs *orig, const RamCopy *port,
                 const EngRegs *pr, uint8_t s)
{
    for (unsigned a = 0; a < 0x800; a++) {
        if (a >= 0x1C0 && a <= 0x100u + s) continue;          /* dead stack below S; the game has variables under it */
        if (orig_ram[a] != port->ram[a]) { mismatch(st, "ram", a, orig_ram[a], port->ram[a]); return false; }
    }
    const uint8_t flags = ENG_N | ENG_V | ENG_Z | ENG_C;
    if (orig->a != pr->a) { mismatch(st, "reg A", 0, orig->a, pr->a); return false; }
    if (orig->x != pr->x) { mismatch(st, "reg X", 0, orig->x, pr->x); return false; }
    if (orig->y != pr->y) { mismatch(st, "reg Y", 0, orig->y, pr->y); return false; }
    if ((orig->p & flags) != (pr->p & flags)) { mismatch(st, "flags", 0, orig->p & flags, pr->p & flags); return false; }
    return true;
}

/* One comparison: `mutate` (may be NULL) changes the inputs in both the live
 * RAM copy and the scratch machine before the two run. */
typedef void (*Mutate)(uint8_t *ram, void *arg);

static void poke_diff(const uint8_t *before, const uint8_t *after)
{
    for (unsigned a = 0; a < 0x800; a++)
        if (before[a] != after[a]) cyc_mod_poke((uint16_t)a, after[a]);
}

static void shadow_decide(const EngContent *c, const CycModRegs *live, Mutate mutate, void *arg)
{
    static RamCopy port;
    static uint8_t before[0x800], orig_ram[0x800];
    memcpy(before, cyc_cpu_ram(), sizeof(before));
    memcpy(port.ram, before, sizeof(port.ram));
    if (mutate) mutate(port.ram, arg);
    s_decide.calls++;

    /* 1. the original, on a scratch machine with the same inputs */
    CycModRegs orig = *live;
    s_busy = true;
    bool ok = cyc_mod_isolate_begin();
    if (ok) {
        if (mutate) poke_diff(before, port.ram);
        cyc_mod_allow_isolated_hooks(true);
        ok = cyc_mod_call(0xAB00, &orig);
        if (ok) memcpy(orig_ram, cyc_cpu_ram(), sizeof(orig_ram));
        cyc_mod_isolate_end();
    }
    s_busy = false;
    if (!ok) { s_decide.skipped++; return; }

    /* 2. the port, on the RAM copy */
    EngBus bus = { copy_rd, copy_wr, &port };
    EngRegs pr = { live->a, live->x, live->y, live->s, live->p };
    if (!eng_ai_decide(c, &bus, &pr, class_view, &port)) {
        s_decide.mismatches++;
        mismatch(&s_decide, "port refused the call", eng_rd(&bus, 0x017E), 0, 0);
        return;
    }
    /* Negative control (KUNZ_SHADOW_CONTROL=1): a port that is off by one in
     * the outcome; the comparison must report it. */
    if (s_control) { port.ram[0x017E]++; pr.a++; }
    /* 3. compare */
    if (!same(&s_decide, orig_ram, &orig, &port, &pr, live->s)) s_decide.mismatches++;
}

/* --shadow-fuzz N: after each live call, N more comparisons on random inputs
 * of the routine: decision type 00-1C, slot 0-11, original team ids for both
 * sides, the slot's member/class byte and the RNG state. Deterministic. */
static unsigned s_fuzz;
static uint32_t s_seed = 0x2545F491u;
static uint32_t next_rand(void) { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5; return s_seed; }

static void fuzz_inputs(uint8_t *ram, void *arg)
{
    (void)arg;
    uint8_t slot = (uint8_t)(next_rand() % 12);
    ram[0x017E] = (uint8_t)(next_rand() % ENG_AI_TYPES);
    ram[0x0034] = slot;
    ram[0x0508] = (uint8_t)(next_rand() % ENG_ORIG_TEAMS);
    ram[0x0509] = (uint8_t)(next_rand() % ENG_ORIG_TEAMS);
    ram[0x0451 + slot] = (uint8_t)(next_rand() % 10);          /* team 00: member = class 0-9 */
    ram[0x17] = (uint8_t)next_rand();
    ram[0x18] = (uint8_t)next_rand();
}

/* ---- tactics: shadow on original content, content tactics live ------------------ */

static uint8_t view_rd_t(void *user, uint16_t a)
{
    (void)user;
    uint8_t v = cyc_cpu_ram()[a & 0x7FF];
    if (a == 0x0508 || a == 0x0509) v = reg_team_view(a, v);
    return v;
}
static const EngBus LIVE_VIEW_T = { view_rd_t, live_wr, NULL };

static bool          s_tactics, s_tactic_trace, s_tactic_bound;
static unsigned long s_tactic_calls[2];
static EngTacticWindow s_rom_window;

/* 0C:8740 / 0C:974A's registry substitution, evaluated on the port's RAM. */
static uint8_t tactic_view(void *user, uint8_t side, uint8_t window_class)
{
    return team_play_tactic_class(((const RamCopy *)user)->ram, side, window_class);
}

typedef enum { T_ZONE, T_FORM } TacticRoutine;

static void tactics_bind(const EngContent *c)
{
    if (s_tactic_bound) return;
    eng_tactic_window_original(c, &s_rom_window);
    eng_tactics_bind(c);
    s_tactic_bound = true;
}

static void shadow_tactic(TacticRoutine which, const CycModRegs *live, Mutate mutate)
{
    static RamCopy port;
    static uint8_t before[0x800], orig_ram[0x800];
    ShadowStat *st = which == T_ZONE ? &s_zone : &s_form;
    memcpy(before, cyc_cpu_ram(), sizeof(before));
    memcpy(port.ram, before, sizeof(port.ram));
    if (mutate) mutate(port.ram, (void *)(uintptr_t)which);
    st->calls++;

    CycModRegs orig = *live;
    s_busy = true;
    bool ok = cyc_mod_isolate_begin();
    if (ok) {
        if (mutate) poke_diff(before, port.ram);
        cyc_mod_allow_isolated_hooks(true);
        ok = cyc_mod_call(which == T_ZONE ? 0x8737 : 0x96D9, &orig);
        if (ok) memcpy(orig_ram, cyc_cpu_ram(), sizeof(orig_ram));
        cyc_mod_isolate_end();
    }
    s_busy = false;
    if (!ok) { st->skipped++; return; }

    EngBus bus = { copy_rd, copy_wr, &port };
    EngRegs pr = { live->a, live->x, live->y, live->s, live->p };
    if (which == T_ZONE) eng_zone_flag(&s_rom_window, &bus, &pr, tactic_view, &port);
    else eng_formation_target(&s_rom_window, &bus, &pr, tactic_view, &port);
    if (s_control) {                         /* negative control: the port is off by one */
        if (which == T_ZONE) port.ram[0x1A] ^= 1;
        else port.ram[0x04A5 + port.ram[0x0034] % 12]++;
    }
    if (!same(st, orig_ram, &orig, &port, &pr, live->s)) st->mismatches++;
}

/* Random inputs of the two routines: defending side, ball x, original team
 * ids, slot, ball-zone row, restart state and RNG. Deterministic. */
static void fuzz_tactic(uint8_t *ram, void *arg)
{
    (void)arg;
    uint8_t slot = (uint8_t)(next_rand() % 12);
    ram[0x19] = (uint8_t)(next_rand() & 1);
    ram[0x4F] = (uint8_t)next_rand();
    ram[0x5D] = (uint8_t)(next_rand() % 5);
    ram[0x0508] = (uint8_t)(next_rand() % ENG_ORIG_TEAMS);
    ram[0x0509] = (uint8_t)(next_rand() % ENG_ORIG_TEAMS);
    ram[0x0034] = slot;
    ram[0x0141 + slot] = (uint8_t)(next_rand() % ENG_ZONE_ROWS);
    ram[0x011D + slot] = (uint8_t)((next_rand() & 1) ? 0x12 | (next_rand() & 0x80) : next_rand());
    ram[0x17] = (uint8_t)next_rand();
    ram[0x18] = (uint8_t)next_rand();
}

/* Run a content tactic's routine live; the caller returns 1 (RTS). */
static void tactic_live(TacticRoutine which, const EngTactic *t)
{
    uint8_t r17 = cyc_cpu_ram()[0x17], r18 = cyc_cpu_ram()[0x18];
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    if (which == T_ZONE) eng_zone_flag(&t->window, &LIVE_VIEW_T, &r, NULL, NULL);
    else eng_formation_target(&t->window, &LIVE_VIEW_T, &r, NULL, NULL);
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    s_tactic_calls[which]++;
    if (s_tactic_trace) {
        const uint8_t *ram = cyc_cpu_ram();
        if (which == T_ZONE)
            fprintf(stderr, "tactic: frame %lu %s zone side %u ball %02X%02X flag %u\n",
                    reg_frame(), t->key, ram[0x19], ram[0x5D], ram[0x4F], ram[0x1A]);
        else {
            uint8_t x = ram[0x0034];
            fprintf(stderr, "tactic: frame %lu %s slot %u row %u state %02X rng %02X %02X target %02X%02X %02X%02X\n",
                    reg_frame(), t->key, x, ram[0x0141 + x], ram[0x011D + x], r17, r18,
                    ram[0x04B1 + x], ram[0x04A5 + x], ram[0x04C9 + x], ram[0x04BD + x]);
        }
    }
}

static int on_tactic(TacticRoutine which)
{
    if (s_busy || cyc_mod_isolated()) return 0;
    const EngContent *c = content();
    if (!c) return 0;
    tactics_bind(c);
    const uint8_t *ram = cyc_cpu_ram();
    int side = which == T_ZONE ? ram[0x19] != 0 : ram[0x0034] >= 6;
    const EngTactic *t = s_tactics ? reg_side_tactic(ram, side) : NULL;
    if (s_shadow) {
        CycModRegs live;
        cyc_mod_regs(&live);
        if (!t) shadow_tactic(which, &live, NULL);
        for (unsigned i = 0; i < s_fuzz; i++) shadow_tactic(which, &live, fuzz_tactic);
    }
    if (t) { tactic_live(which, t); return 1; }
    return 0;
}

static int on_zone_flag(uint16_t addr) { (void)addr; return on_tactic(T_ZONE); }
static int on_formation_target(uint16_t addr) { (void)addr; return on_tactic(T_FORM); }

/* 0C:962D, every tick of a player positioning himself (orders $10-$13): a role
 * moves his target. The game stops him when he arrives ($0445 bit 0); he sets
 * off again once the target is ROLE_STEP pixels away. Order $12 is defence (the
 * others have the ball), and the line-up of a restart: there he goes to his place. */
#define ROLE_STEP 12
static int on_role(uint16_t addr)
{
    (void)addr;
    const uint8_t *ram = cyc_cpu_ram();
    int slot = ram[0x0034], x, y;
    if (slot > 11 || ((ram[0x011D + slot] & 0x7F) == 0x12 && (ram[0x0329] & 0x7F) != 5)) return 0;
    const EngTactic *t = reg_side_tactic(ram, slot >= 6);
    if (!t || !t->has_roles || !eng_role_target(t, ram, slot, &x, &y)) return 0;
    reg_poke((uint16_t)(0x04A5 + slot), (uint8_t)x); reg_poke((uint16_t)(0x04B1 + slot), (uint8_t)(x >> 8));
    reg_poke((uint16_t)(0x04BD + slot), (uint8_t)y); reg_poke((uint16_t)(0x04C9 + slot), (uint8_t)(y >> 8));
    int px = ram[0x43 + slot] | ram[0x51 + slot] << 8, py = ram[0x6D + slot] | ram[0x7B + slot] << 8;
    if (abs(px - x) >= ROLE_STEP || abs(py - y) >= ROLE_STEP) reg_poke((uint16_t)(0x0445 + slot), ram[0x0445 + slot] & 0xFE);
    if (s_tactic_trace && !cyc_mod_isolated()) {
        int o = t->role[slot % 6].kind == ENG_ROLE_BALL ? 12 : (slot < 6 ? 6 : 0) + t->role[slot % 6].opponent;
        fprintf(stderr, "role: frame %lu %s slot %d row %u object %d at %02X%02X %02X%02X target %04X %04X player %04X %04X\n", reg_frame(), t->key,
                slot, ram[0x0141 + slot], o, ram[0x51 + o], ram[0x43 + o], ram[0x7B + o], ram[0x6D + o], (unsigned)x, (unsigned)y,
                (unsigned)px, (unsigned)py);
    }
    return 0;
}

bool kunz_engine_tactics(const char *dir)
{
    if (eng_tactics_load_dir(dir) <= 0) { fprintf(stderr, "tactics: no .tactic files in %s\n", dir); return false; }
    if (!nes_mod_set_function_hook_enabled("kunz.engine.zone", 1)
        || !nes_mod_set_function_hook_enabled("kunz.engine.formation", 1)) return false;
    for (int i = 0; i < eng_tactics_count(); i++)
        if (eng_tactic(i)->has_roles && !nes_mod_set_function_hook_enabled("kunz.tactics.role", 1)) return false;
    s_tactics = true;
    s_tactic_trace = getenv("KUNZ_TACTIC_TRACE") != NULL;
    return true;
}

/* ---- contact tests: shadow ------------------------------------------------------- */

static ShadowStat s_cstat[2] = { { "contact_body 09:B63E", 0, 0, 0, false }, { "contact_action 09:B674", 0, 0, 0, false } };
static unsigned long s_shadow_touches[2];

/* Random inputs: player, pose, facing and the ball within 24 pixels of him. */
static void fuzz_contact(int action, uint8_t *ram)
{
    uint8_t slot = (uint8_t)(next_rand() % 12);
    ram[action ? 0x0034 : 0x0100] = slot;
    ram[0xC0 + slot] = (uint8_t)(next_rand() % (action ? ENG_ACTION_POSES : ENG_BODY_POSES) | (next_rand() & 0x80));
    static const uint8_t AXIS[3][2] = { { 0x43, 0x51 }, { 0x6D, 0x7B }, { 0x97, 0xA5 } };
    for (int i = 0; i < 3; i++) {
        unsigned at = next_rand() % (i == 2 ? 0x40 : 0x400), ball = at + next_rand() % 49 - 24;
        ram[AXIS[i][0] + slot] = (uint8_t)at; ram[AXIS[i][1] + slot] = (uint8_t)(at >> 8);
        ram[AXIS[i][0] + 12] = (uint8_t)ball; ram[AXIS[i][1] + 12] = (uint8_t)(ball >> 8);
    }
}

/* A leaf routine against its port: same inputs, every byte and register. */
typedef bool (*LeafPort)(const EngBus *b, EngRegs *r);
typedef struct {
    uint16_t    entry;
    LeafPort    port;
    void      (*fuzz)(uint8_t *ram);
    uint16_t    control;                /* a byte the negative control spoils */
    unsigned    rate;                   /* fuzzed variants per call: rate / 4 of --shadow-fuzz */
    ShadowStat *st;
} Leaf;

static void shadow_leaf(const Leaf *l, const CycModRegs *live, bool fuzz, unsigned long *carries)
{
    static RamCopy port;
    static uint8_t before[0x800], orig_ram[0x800];
    memcpy(before, cyc_cpu_ram(), sizeof(before));
    memcpy(port.ram, before, sizeof(port.ram));
    if (fuzz) l->fuzz(port.ram);
    l->st->calls++;

    CycModRegs orig = *live;
    s_busy = true;
    bool ok = cyc_mod_isolate_begin();
    if (ok) {
        poke_diff(before, port.ram);
        ok = cyc_mod_call(l->entry, &orig);
        if (ok) memcpy(orig_ram, cyc_cpu_ram(), sizeof(orig_ram));
        cyc_mod_isolate_end();
    }
    s_busy = false;
    EngBus bus = { copy_rd, copy_wr, &port };
    EngRegs pr = { live->a, live->x, live->y, live->s, live->p };
    if (!ok || !l->port(&bus, &pr)) { l->st->skipped++; return; }
    if (s_control) port.ram[l->control] ^= 1;   /* negative control: one off */
    if (carries && (pr.p & ENG_C)) ++*carries;
    if (!same(l->st, orig_ram, &orig, &port, &pr, live->s)) l->st->mismatches++;
}

static void leaf_call(const Leaf *l, unsigned long *carries)
{
    if (!s_shadow || s_busy || cyc_mod_isolated() || !content()) return;
    CycModRegs live;
    cyc_mod_regs(&live);
    shadow_leaf(l, &live, false, carries);
    for (unsigned i = 0; i < (l->rate * s_fuzz + 3) / 4; i++) shadow_leaf(l, &live, true, carries);
}

static bool port_body(const EngBus *b, EngRegs *r)   { return eng_contact_body(&s_boxes, b, r); }
static bool port_action(const EngBus *b, EngRegs *r) { return eng_contact_action(&s_boxes, b, r); }
static void fuzz_body(uint8_t *ram)   { fuzz_contact(0, ram); }
static void fuzz_action(uint8_t *ram) { fuzz_contact(1, ram); }
static const Leaf BODY = { 0xB63E, port_body, fuzz_body, 0x1F, 16, &s_cstat[0] };
static const Leaf ACTION = { 0xB674, port_action, fuzz_action, 0x1F, 16, &s_cstat[1] };
static int on_contact_body(uint16_t a)   { (void)a; leaf_call(&BODY, &s_shadow_touches[0]); return 0; }
static int on_contact_action(uint16_t a) { (void)a; leaf_call(&ACTION, &s_shadow_touches[1]); return 0; }

/* ---- ground: shadow on original grounds, content stadiums live --------------------- */

typedef enum { G_SLIDE, G_DECAY, G_FRIC_X, G_FRIC_Y, G_BOUNCE, G_STONES, G_COUNT } GroundRoutine;
static const uint16_t G_ENTRY[G_COUNT] = { 0x9DE1, 0x9E05, 0xA716, 0xA756, 0xA7AE, 0xB3BA };
static const char *const G_NAME[G_COUNT] = { "slide", "decay", "fric_x", "fric_y", "bounce", "stones" };
/* s_stadium is the stadium of the match being played: the --stadium choice in
 * practice/VS, the round's stadium in a content tournament (tour_glue.c). */
static const EngStadium *s_stadium, *s_practice_stadium, *s_round_stadium;
static bool          s_stadium_trace, s_stadium_bound;
static void set_a_nz(uint8_t a);
static unsigned long s_ground_calls[G_COUNT], s_stone_hits, s_shadow_stone_hits;

/* The port's ROM call (05:B498 JSR $C006) on the RAM copy: the scratch
 * machine is set to the copy, the routine runs there, and its RAM comes back. */
static void call_on_copy(void *user, uint16_t addr, EngRegs *r)
{
    RamCopy *port = user;
    CycModRegs cr = { r->a, r->x, r->y, (uint8_t)(r->s - 2), r->p, 0 };
    if (!cyc_mod_isolate_begin()) return;
    poke_diff(cyc_cpu_ram(), port->ram);
    if (cyc_mod_call(addr, &cr)) {
        memcpy(port->ram, cyc_cpu_ram(), sizeof(port->ram));
        r->a = cr.a; r->x = cr.x; r->y = cr.y; r->p = cr.p;
    }
    cyc_mod_isolate_end();
}

static bool ground_port(GroundRoutine g, const EngGroundWindow *w, const EngBus *b, EngRegs *r,
                        EngCallRom call, void *user)
{
    switch (g) {
    case G_SLIDE:  return eng_ground_slide(w, b, r);
    case G_DECAY:  return eng_ground_player_decay(w, b, r);
    case G_FRIC_X: return eng_ground_friction(w, b, r, false);
    case G_FRIC_Y: return eng_ground_friction(w, b, r, true);
    case G_BOUNCE: return eng_ground_bounce(w, b, r);
    default:       return eng_ground_stones(w, b, r, call, user);
    }
}

/* Random inputs of the six routines: ground, slot (register X or $0034),
 * player state, speeds, ball velocities, $19 as the callers set it, and for
 * the stones an object placed around a random stone of the ROM's list on the
 * camera's page. Deterministic. */
static void fuzz_ground(GroundRoutine g, uint8_t *ram, CycModRegs *regs)
{
    uint8_t slot = (uint8_t)(next_rand() % 12);
    ram[0x0507] = (uint8_t)(next_rand() % ENG_GROUNDS);
    regs->x = slot;
    ram[0x0445 + slot] = (uint8_t)next_rand();
    ram[0x0362 + slot] = (uint8_t)next_rand();
    static const uint8_t states[] = { 0x0C, 0x09, 0x8C, 0x89, 0x06, 0x00 };
    ram[0x03FC + slot] = (next_rand() & 1) ? states[next_rand() % 6] : (uint8_t)next_rand();
    ram[0x19] = (next_rand() & 1) ? 0x0C : 0x00;
    for (unsigned a = 0x03A0; a <= 0x03E1; a += 0x0D) ram[a] = (uint8_t)next_rand();
    if (g == G_STONES) {
        if (next_rand() & 1) ram[0x0507] = 5;
        uint8_t obj = (uint8_t)(next_rand() % 13);
        ram[0x0034] = obj;
        int n = 0;
        while (n < ENG_STONES_MAX && s_ground_rom.stones[4 * n] != 0xFF) n++;
        const uint8_t *st = &s_ground_rom.stones[4 * (next_rand() % (unsigned)n)];
        unsigned sx = (unsigned)(st[0] & 0x7F) << 8 | st[1], sy = (unsigned)st[2] << 8 | st[3];
        unsigned x = sx + (next_rand() % 33) - 16, y = sy + (next_rand() % 21) - 10;
        ram[0x43 + obj] = (uint8_t)x; ram[0x51 + obj] = (uint8_t)(x >> 8);
        ram[0x6D + obj] = (uint8_t)y; ram[0x7B + obj] = (uint8_t)(y >> 8);
        ram[0x97 + obj] = (uint8_t)(next_rand() % 12); ram[0xA5 + obj] = 0;
        ram[0xD6] = (uint8_t)(x >> 8);
        ram[0xD5] = (uint8_t)(next_rand() & 0xFF);
        if (next_rand() % 4 == 0) ram[0xD6] = (uint8_t)next_rand();
    }
}

static void shadow_ground(GroundRoutine g, const CycModRegs *live_regs, bool fuzz)
{
    static RamCopy port;
    static uint8_t before[0x800], orig_ram[0x800];
    ShadowStat *st = &s_gstat[g];
    CycModRegs in = *live_regs;
    memcpy(before, cyc_cpu_ram(), sizeof(before));
    memcpy(port.ram, before, sizeof(port.ram));
    if (fuzz) fuzz_ground(g, port.ram, &in);
    st->calls++;

    CycModRegs orig = in;
    s_busy = true;
    bool ok = cyc_mod_isolate_begin();
    if (ok) {
        poke_diff(before, port.ram);
        cyc_mod_allow_isolated_hooks(true);
        ok = cyc_mod_call(G_ENTRY[g], &orig);
        if (ok) memcpy(orig_ram, cyc_cpu_ram(), sizeof(orig_ram));
        cyc_mod_isolate_end();
    }
    if (!ok) { s_busy = false; st->skipped++; return; }

    EngBus bus = { copy_rd, copy_wr, &port };
    EngRegs pr = { in.a, in.x, in.y, in.s, in.p };
    bool ran = ground_port(g, &s_ground_rom, &bus, &pr, call_on_copy, &port);
    s_busy = false;
    if (!ran) { st->skipped++; return; }
    if (s_control) port.ram[g == G_STONES ? 0x19 : g == G_BOUNCE ? 0x03D4 : g >= G_FRIC_X ? 0x29 : 0x0445 + in.x] ^= 1;
    if (g == G_STONES && (port.ram[0x19] & 0x80)) s_shadow_stone_hits++;
    if (!same(st, orig_ram, &orig, &port, &pr, in.s)) st->mismatches++;
}

static void ground_trace(GroundRoutine g, const uint8_t *in, const CycModRegs *r_in)
{
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t x = r_in->x;
    switch (g) {
    case G_SLIDE:
        fprintf(stderr, "ground: frame %lu %s slide x %u state %02X speed %02X -> %02X\n", reg_frame(), s_stadium->key,
                x, in[0x03FC + x], in[0x0362 + x], ram[0x0362 + x]);
        break;
    case G_DECAY:
        fprintf(stderr, "ground: frame %lu %s decay x %u flags %02X speed %02X -> %02X %02X\n", reg_frame(), s_stadium->key,
                x, in[0x0445 + x], in[0x0362 + x], ram[0x0362 + x], ram[0x0445 + x]);
        break;
    case G_FRIC_X: case G_FRIC_Y: {
        unsigned lo = g == G_FRIC_Y ? 0x03BA : 0x03A0, hi = g == G_FRIC_Y ? 0x03C7 : 0x03AD;
        fprintf(stderr, "ground: frame %lu %s %s mode %02X v %02X%02X -> %02X%02X\n", reg_frame(), s_stadium->key,
                G_NAME[g], in[0x19], in[hi], in[lo], ram[hi], ram[lo]);
        break;
    }
    case G_BOUNCE:
        fprintf(stderr, "ground: frame %lu %s bounce vz %02X%02X -> %02X%02X\n", reg_frame(), s_stadium->key,
                in[0x03E1], in[0x03D4], ram[0x03E1], ram[0x03D4]);
        break;
    default: {
        uint8_t o = in[0x0034];
        fprintf(stderr, "ground: frame %lu %s stones obj %u x %02X%02X y %02X%02X z %02X%02X cam %02X%02X -> %02X\n",
                reg_frame(), s_stadium->key, o, in[0x51 + o], in[0x43 + o], in[0x7B + o], in[0x6D + o],
                in[0xA5 + o], in[0x97 + o], in[0xD6], in[0xD5], ram[0x19]);
    }
    }
}

/* A content stone hit: leave the RAM as the port left it and return through
 * the ROM's tail 05:B498 (sound request with its device effects, $19 |= $80). */
static void hit_deferred(void *user, uint16_t addr, EngRegs *r)
{
    (void)addr; (void)r;
    *(bool *)user = true;
}

/* A match whose ground, air or ball is not the game's (windows built on first
 * use, once the cartridge is loaded). */
static bool stadium_match(void)
{
    const EngStadium *s = kunz_engine_match_stadium();
    const EngBall *ball = kunz_match_ball();
    s_stadium = s;
    if (!s && !ball) return false;
    if (!s_stadium_bound) {
        const EngContent *c = content();
        if (!c || !s_ground_ok) { s_stadium = NULL; return false; }
        eng_stadiums_bind(&s_ground_rom);
        s_stadium_bound = true;
    }
    if (!ball) return true;
    static EngStadium with;                             /* as this ball meets it */
    static const EngStadium *of;
    static const EngBall *by;
    if (of != s || by != ball) {
        of = s; by = ball;
        if (s) with = *s;
        else { memset(&with, 0, sizeof with); snprintf(with.key, sizeof with.key, "%s", ball->key); with.window = s_ground_rom; }
        eng_ball_on(ball, &with);
    }
    s_stadium = &with;
    return true;
}

/* ---- motion: shadow; a content stadium's own air live ------------------------------ */

static ShadowStat s_mstat[3] = { { "free_flight 0D:B573", 0, 0, 0, false }, { "directed_run 0D:B523", 0, 0, 0, false },
                                 { "direction_velocity 0D:B5DD", 0, 0, 0, false } };
static unsigned long s_air_calls;

static void fuzz_motion(uint8_t *ram)
{
    unsigned x = next_rand() % 13;
    ram[0x34] = (uint8_t)x;
    ram[0x19] = (uint8_t)next_rand(); ram[0x1A] = (uint8_t)next_rand();
    ram[0x0355 + x] = (uint8_t)next_rand(); ram[0x0362 + x] = (uint8_t)next_rand();
    for (unsigned a = 0x35; a <= 0xA5; a += 14) ram[a + x] = (uint8_t)next_rand();      /* positions */
    for (unsigned a = 0x0394; a <= 0x03EF; a += 13) ram[a + x] = (uint8_t)next_rand();  /* velocities, gravity */
}
static bool port_flight(const EngBus *b, EngRegs *r)   { return eng_free_flight(NULL, b, r); }
static bool port_velocity(const EngBus *b, EngRegs *r) { eng_direction_velocity(b, r); return true; }
static const Leaf FLIGHT = { 0xB573, port_flight, fuzz_motion, 0x43, 2, &s_mstat[0] };
static const Leaf RUN = { 0xB523, eng_directed_run, fuzz_motion, 0x29, 1, &s_mstat[1] };
static const Leaf VELOCITY = { 0xB5DD, port_velocity, fuzz_motion, 0x29, 0, &s_mstat[2] };

static int on_directed_run(uint16_t a)       { (void)a; leaf_call(&RUN, NULL); return 0; }
static int on_direction_velocity(uint16_t a) { (void)a; leaf_call(&VELOCITY, NULL); return 0; }

static void flight_state(const uint8_t *ram)
{
    static const uint16_t P[3][5] = { { 0x41, 0x4F, 0x5D, 0x03A0, 0x03AD }, { 0x6B, 0x79, 0x87, 0x03BA, 0x03C7 },
                                      { 0x95, 0xA3, 0xB1, 0x03D4, 0x03E1 } };
    for (int i = 0; i < 3; i++)
        fprintf(stderr, " %02X%02X%02X %02X%02X", ram[P[i][2]], ram[P[i][1]], ram[P[i][0]], ram[P[i][4]], ram[P[i][3]]);
}

static int on_free_flight(uint16_t addr)
{
    (void)addr;
    leaf_call(&FLIGHT, NULL);
    const uint8_t *ram = cyc_cpu_ram();
    if (s_kick_trace && !cyc_mod_isolated() && ram[0x34] == 12)
        fprintf(stderr, "kick: flying %02X at %d %d %d\n", ram[0x0408], ram[0x4F] | ram[0x5D] << 8, ram[0x79] | ram[0x87] << 8, (int8_t)ram[0xB1] * 256 + ram[0xA3]);
    if (cyc_mod_isolated() || ram[0x34] != 12 || !stadium_match() || !s_stadium->has_air) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    if (s_stadium_trace) {
        fprintf(stderr, "air: frame %lu %s ball %02X g %02X%02X in", reg_frame(), s_stadium->key, ram[0x0408], ram[0x03FB], ram[0x03EE]);
        flight_state(ram);
    }
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    if (!eng_free_flight(&s_stadium->air, &LIVE, &r)) return 0;
    if (s_stadium_trace) { fputs(" out", stderr); flight_state(ram); fputc('\n', stderr); }
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    s_air_calls++;
    return 1;
}

/* ---- passes: shadow; a player's own kicks live --------------------------------------- */

static ShadowStat s_kstat[4] = { { "pass_target 0D:B24C", 0, 0, 0, false }, { "pass_way 0D:B1DD", 0, 0, 0, false },
                                 { "pass_flight 0D:B680", 0, 0, 0, false }, { "direction_to 0D:B3AB", 0, 0, 0, false } };
static bool s_kicks;

static void fuzz_kick(uint8_t *ram)
{
    fuzz_motion(ram);
    uint8_t x = (uint8_t)(next_rand() % 12);
    ram[0x34] = x;
    ram[0x032C] = (next_rand() & 3) ? x : (uint8_t)(next_rand() % 12);
    ram[0x0329] = (uint8_t)((next_rand() & 3) ? 5 : next_rand() % 6);
    ram[0x0408] = (uint8_t)(6 + (next_rand() & 1));
    for (unsigned i = 0; i < 14; i++) {                                 /* everyone and the target on the pitch */
        unsigned px = next_rand() % 0x400, py = next_rand() % 0x1A0;
        if (next_rand() & 1) { px = 0x180 + next_rand() % 0x100; py = 0x90 + next_rand() % 0x80; }
        ram[0x43 + i] = (uint8_t)px; ram[0x51 + i] = (uint8_t)(px >> 8);
        ram[0x6D + i] = (uint8_t)py; ram[0x7B + i] = (uint8_t)(py >> 8);
        ram[0x97 + i] = (uint8_t)(next_rand() % 48); ram[0xA5 + i] = 0;
    }
    for (unsigned i = 0; i < 12; i++) {
        ram[0x0129 + i] = (uint8_t)(next_rand() % 12);
        ram[0x0111 + i] = (uint8_t)(next_rand() % 6);
        ram[0x0348 + i] = (uint8_t)(next_rand() & 0x80);
        ram[0x0355 + i] = (uint8_t)(next_rand() & 0xE0);
        ram[0x03FC + i] = (uint8_t)(next_rand() % 6 | (next_rand() & 0x80));
        ram[0x0445 + i] = (uint8_t)next_rand();
    }
    ram[0x036E] = (next_rand() & 1) ? 0x30 : (uint8_t)next_rand();
}
static bool port_target(const EngBus *b, EngRegs *r) { return eng_pass_target(&s_kick_rom, NULL, b, r); }
static bool port_way(const EngBus *b, EngRegs *r)    { return eng_pass_way(NULL, b, r); }
static bool port_pass(const EngBus *b, EngRegs *r)   { return eng_pass_flight(NULL, false, b, r); }
static const Leaf PASS_TARGET = { 0xB24C, port_target, fuzz_kick, 0x0167, 16, &s_kstat[0] };
static const Leaf PASS_WAY = { 0xB1DD, port_way, fuzz_kick, 0x29, 16, &s_kstat[1] };
static const Leaf PASS_FLIGHT = { 0xB680, port_pass, fuzz_kick, 0x0109, 16, &s_kstat[2] };
static const Leaf DIRECTION = { 0xB3AB, eng_direction_to, fuzz_kick, 0x06, 8, &s_kstat[3] };

static const EngKick *kick_of(int slot)
{
    const RegTeam *t = s_kicks && slot < 12 && !cyc_mod_isolated() ? reg_side_team(slot >= 6) : NULL;
    int m = t ? reg_slot_member(t, slot) : -1;
    return m >= 0 ? t->player[m].kick : NULL;
}

static void kick_state(const char *when, const EngKick *k)
{
    const uint8_t *ram = cyc_cpu_ram();
    fprintf(stderr, "kick: frame %lu %s %d %s to %d speed %d time %d vz %d g %d target %d %d %d ball %d %d %d", reg_frame(), when, ram[0x34],
            k ? k->key : "-", ram[0x0129 + ram[0x34]], ram[0x036E], ram[0x0109] | ram[0x010A] << 8, (int16_t)(ram[0x03D4] | ram[0x03E1] << 8), ram[0x03EE],
            ram[0x50] | ram[0x5E] << 8, ram[0x7A] | ram[0x88] << 8, ram[0xA4], ram[0x4F] | ram[0x5D] << 8, ram[0x79] | ram[0x87] << 8, ram[0xA3]);
    for (int i = 0; i < 12; i++)
        fprintf(stderr, " %02X:%d:%d:%02X", ram[0x03FC + i], ram[0x43 + i] | ram[0x51 + i] << 8, ram[0x6D + i] | ram[0x7B + i] << 8, ram[0x0355 + i]);
    fputc('\n', stderr);
}

typedef enum { K_TARGET, K_WAY, K_FLIGHT } KickRoutine;
static int on_pass(KickRoutine which)
{
    static const Leaf *const LEAF[] = { &PASS_TARGET, &PASS_WAY, &PASS_FLIGHT };
    static const char *const NAME[] = { "target", "way", "flight" };
    const uint8_t *ram = cyc_cpu_ram();
    if (which != K_FLIGHT || (ram[0x0408] & 0x7F) == 6 || (ram[0x0408] & 0x7F) == 7)
        leaf_call(LEAF[which], NULL);
    const bool far = !cyc_mod_isolated() && kunz_length_more();
    const EngKick *k = kick_of(ram[0x34]);
    if (which == K_FLIGHT && (ram[0x0408] & 0x7F) != 6) {               /* a throw */
        if (!far) return 0;
        k = NULL;
    }
    if (!k && s_kick_trace && which == K_FLIGHT && !cyc_mod_isolated()) kick_state("other", NULL);
    if ((!k && !far) || !content()) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    kunz_length_begin(ENG_AS_TRUE, 0);
    bool ok = which == K_TARGET ? eng_pass_target(&s_kick_rom, k, &LIVE, &r) : which == K_WAY ? eng_pass_way(k, &LIVE, &r) : eng_pass_flight(k, far, &LIVE, &r);
    kunz_length_end();
    if (!ok) return 0;
    if (s_kick_trace) kick_state(which == K_WAY ? r.p & ENG_C ? "air" : "ground" : NAME[which], k);
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    return 1;
}
static int on_pass_target(uint16_t a) { (void)a; return on_pass(K_TARGET); }
static int on_pass_way(uint16_t a)    { (void)a; return on_pass(K_WAY); }
static int on_pass_flight(uint16_t a) { (void)a; return on_pass(K_FLIGHT); }
static int on_direction(uint16_t a)
{
    (void)a;
    leaf_call(&DIRECTION, NULL);
    if (cyc_mod_isolated() || !kunz_length_more()) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    kunz_length_begin(ENG_AS_TRUE, 0);
    bool ok = eng_direction_to(&LIVE, &r);
    kunz_length_end();
    if (!ok) return 0;
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    return 1;
}

static int on_kick_roll(uint16_t addr)                  /* 0D:B1C9 STA $036E: a pass along the ground */
{
    (void)addr;
    const EngKick *k = kick_of(reg_peek(0x34));
    if (!k) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = eng_percent(r.a, k->roll);
    cyc_mod_set_regs(&r);
    if (s_kick_trace) fprintf(stderr, "kick: frame %lu roll %d %s speed %d\n", reg_frame(), reg_peek(0x34), k->key, r.a);
    return 0;
}

static int on_kick_aim(uint16_t addr)                   /* 0D:B0F6: a shot's direction $0361 is chosen */
{
    (void)addr;
    int x = reg_peek(0x34);
    const EngKick *k = kick_of(x);
    int at = k ? eng_kick_aim(k, &LIVE, x) : -1;
    if (at < 0) return 0;
    static RamCopy copy;
    kunz_length_begin(ENG_AS_TRUE, 0);
    memcpy(copy.ram, cyc_cpu_ram(), sizeof copy.ram);
    kunz_length_end();
    EngBus bus = { copy_rd, copy_wr, &copy };
    EngRegs r = { (uint8_t)at, 0, 0, 0xFF, 0 };
    if (!eng_direction_to(&bus, &r)) return 0;
    reg_poke(0x0361, r.a);
    if (s_kick_trace) { fprintf(stderr, "kick: aim %d heading %02X\n", at, r.a); kick_state("shot", k); }
    return 0;
}

static bool pass_hooks_on(void)
{
    return nes_mod_set_function_hook_enabled("kunz.kick.pass_target", 1) && nes_mod_set_function_hook_enabled("kunz.kick.pass_way", 1)
        && nes_mod_set_function_hook_enabled("kunz.kick.pass_flight", 1);
}

/* Called when a loaded team has a player with a kick of his own. */
bool kicks_enable(void)
{
    s_kick_trace = getenv("KUNZ_KICK_TRACE") != NULL;
    s_kicks = pass_hooks_on() && nes_mod_set_function_hook_enabled("kunz.kick.roll", 1) && nes_mod_set_function_hook_enabled("kunz.kick.aim", 1)
        && (!s_kick_trace || nes_mod_set_function_hook_enabled("kunz.motion.flight", 1));
    return s_kicks;
}

/* Called when a loaded stadium has a length of its own. */
bool length_kicks_enable(void)
{
    return pass_hooks_on() && nes_mod_set_function_hook_enabled("kunz.kick.direction", 1) && nes_mod_set_function_hook_enabled("kunz.goal.aim", 1);
}

/* ---- the pitch's lines: shadow; a content stadium's walls live ---------------------- */

static ShadowStat s_fstat = { "field_test 05:B53B", 0, 0, 0, false };
static unsigned long s_wall_hits;

static void fuzz_field(uint8_t *ram)
{
    for (int x = 0; x <= 12; x++) {
        ram[0x43 + x] = (uint8_t)next_rand(); ram[0x51 + x] = (uint8_t)(next_rand() % 5);
        ram[0x6D + x] = (uint8_t)next_rand(); ram[0x7B + x] = (uint8_t)(next_rand() % 8 ? next_rand() % 2 : next_rand());
    }
}
static bool port_field(const EngBus *b, EngRegs *r) { return eng_field_test(&ENG_LINES, b, r); }
static const Leaf FIELD = { 0xB53B, port_field, fuzz_field, 0x19, 1, &s_fstat };

static void wall_state(const char *what)
{
    const uint8_t *ram = cyc_cpu_ram();
    fprintf(stderr, " %s %02X dir %02X speed %02X", what, ram[0x0408], ram[0x0361], ram[0x036E]);
    flight_state(ram);
}

static int on_field_test(uint16_t addr)
{
    (void)addr;
    leaf_call(&FIELD, NULL);
    if (cyc_mod_isolated() || !stadium_match() || !s_stadium->field.keep) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    if (!eng_field_test(&s_stadium->field, &LIVE, &r)) return 0;
    uint8_t flags = cyc_cpu_ram()[0x19];
    if (live.x == 12 && flags) {
        if (s_stadium_trace) { fprintf(stderr, "wall: frame %lu flags %u", reg_frame(), flags); wall_state("in"); }
        if (eng_wall_bounce(&s_stadium->field, &LIVE, flags)) { kunz_audio_play(0x2F); s_wall_hits++; }
        if (s_stadium_trace) { wall_state("out"); fputc(10, stderr); }
        cyc_mod_poke(0x19, 0);                          /* it never leaves the pitch */
    }
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    return 1;
}

/* ---- goals of a stadium's own size (engine/goal.h) ------------------------------------ */

static EngGoalView s_goal_view;

static const EngGoal *own_goal(void)
{
    return !cyc_mod_isolated() && stadium_match() && s_stadium->goal.width ? &s_stadium->goal : NULL;
}

static int on_goal_in(uint16_t addr)
{
    (void)addr;
    if (own_goal()) eng_goal_in(own_goal(), &LIVE, &s_goal_view);
    return 0;
}

static int on_goal_out(uint16_t addr)
{
    (void)addr;
    if (!own_goal()) return 0;
    const uint8_t *ram = cyc_cpu_ram();
    EngGoalView v = s_goal_view;
    eng_goal_out(own_goal(), &LIVE, &s_goal_view);
    if (s_stadium_trace && v.on)
        fprintf(stderr, "goal: frame %lu ball %d %d %d as %d %d %d result %02X to %d %d %d\n", reg_frame(), v.real[0], v.real[1], v.real[2],
                v.shown[0], v.shown[1], v.shown[2], ram[0x28], ram[0x4F] | ram[0x5D] << 8, ram[0x79] | ram[0x87] << 8, ram[0xA3] | ram[0xB1] << 8);
    return 0;
}

static int on_goal_aim(uint16_t addr)                   /* 0D:B0B4: the corner a shot goes for is in slot 13 */
{
    (void)addr;
    kunz_length_point();
    if (!own_goal()) return 0;
    int y = eng_goal_y(own_goal(), reg_peek(0x7A) | reg_peek(0x88) << 8);
    reg_poke(0x7A, (uint8_t)y);
    reg_poke(0x88, (uint8_t)(y >> 8));
    return 0;
}

static bool goal_hooks_on(void)
{
    static const char *const ID[] = { "kunz.goal.in", "kunz.goal.out", "kunz.goal.aim" };
    for (int i = 0; i < 3; i++) if (!nes_mod_set_function_hook_enabled(ID[i], 1)) return false;
    return true;
}

/* ---- the ball's state machine: shadow ------------------------------------------- */

static ShadowStat s_bstat = { "ball_turn 0D:A44C", 0, 0, 0, false };
static unsigned long s_ball_states[8];

static void fuzz_ball(uint8_t *ram)
{
    fuzz_motion(ram);
    uint8_t state = (uint8_t)(next_rand() % 8);
    ram[0x34] = 12;
    ram[0x0408] = (uint8_t)(state | ((next_rand() & 3) ? 0x80 : 0));
    ram[0x032C] = (uint8_t)(next_rand() % 12);
    ram[0x0329] = (uint8_t)(next_rand() % 6 | (next_rand() & 0x80));
    ram[0x0507] = (uint8_t)(next_rand() % ENG_GROUNDS);
    ram[0x0110] = (uint8_t)(next_rand() % 3);
    ram[0x036E] = (uint8_t)(next_rand() % 40);
    static const uint8_t POSES[] = { 0, 1, 3, 6, 0x1B, 0x1D, 0x1F, 0x20, 9 }, STATES[] = { 0, 2, 4, 0x0C, 0x1C, 8 };
    for (int x = 0; x < 12; x++) {
        ram[0xC0 + x] = (uint8_t)(POSES[next_rand() % sizeof POSES] | (next_rand() & 0x80));
        ram[0x03FC + x] = (uint8_t)(STATES[next_rand() % sizeof STATES] | (next_rand() & 0x80));
        ram[0x0348 + x] = (uint8_t)(next_rand() & 0x80);
    }
    if (next_rand() & 1) { ram[0x03A0] = ram[0x03AD] = 0; }             /* a ball that stops */
    if (next_rand() & 1) { ram[0x03BA] = ram[0x03C7] = 0; }
    if (next_rand() & 1) { ram[0x03D4] = ram[0x03E1] = ram[0x03EE] = ram[0x03FB] = 0; }
    ram[0xA3] = (uint8_t)(next_rand() % 8); ram[0xB1] = (uint8_t)((next_rand() & 3) ? 0 : 0xFF);
}

/* Its stats count the states the original really ran in matches. */
static bool port_ball(const EngBus *b, EngRegs *r)
{
    return eng_ball_turn(&s_ball_rom, b, r, call_on_copy, b->user);
}
static const Leaf BALL = { 0xA44C, port_ball, fuzz_ball, 0x79, 2, &s_bstat };

static int on_ball_turn(uint16_t addr)
{
    (void)addr;
    uint8_t state = cyc_cpu_ram()[0x0408] & 0x7F;
    if (!s_shadow || cyc_mod_isolated() || state > 7) return 0;     /* a shot: shots.c has its own checks */
    s_ball_states[state]++;
    leaf_call(&BALL, NULL);
    return 0;
}

/* On a pitch of another length a stone is wherever the game's picture of it is drawn. */
static void stone_places(bool in)
{
    static const uint8_t AT[4] = { 0x43, 0x51, 0xD5, 0xD6 };
    static uint8_t was[4];
    const uint8_t x = reg_peek(0x34);
    for (int i = 0; i < 4; i++) {
        uint16_t a = (uint16_t)(AT[i] + (i < 2 ? x : 0));
        if (in) was[i] = reg_peek(a); else reg_poke(a, was[i]);
    }
    if (!in) return;
    kunz_length_begin(ENG_AS_TRUE, 0);
    int at = eng_length_column(s_stadium->more, reg_peek((uint16_t)(0x43 + x)) | reg_peek((uint16_t)(0x51 + x)) << 8), view = at < 0x80 ? 0 : at - 0x80;
    kunz_length_end();
    reg_poke((uint16_t)(0x43 + x), (uint8_t)at); reg_poke((uint16_t)(0x51 + x), (uint8_t)(at >> 8));
    reg_poke(0xD5, (uint8_t)view); reg_poke(0xD6, (uint8_t)(view >> 8));
}

static int on_ground(GroundRoutine g)
{
    if (s_busy || cyc_mod_isolated()) return 0;
    const EngContent *c = content();
    if (!c || !s_ground_ok) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    bool own = stadium_match();
    if (s_shadow && !own) {
        /* slide, decay and stones run for every player and object every
         * frame: one fuzzed variant per 25 of --shadow-fuzz; friction and
         * bounce run only while the ball is free: three per 1 */
        bool rare = g == G_FRIC_X || g == G_FRIC_Y || g == G_BOUNCE;
        unsigned n = rare ? 3 * s_fuzz : (s_fuzz + 24) / 25;
        shadow_ground(g, &live, false);
        for (unsigned i = 0; i < n; i++) shadow_ground(g, &live, true);
    }
    if (!own) return 0;
    static uint8_t in[0x800];
    if (s_stadium_trace) memcpy(in, cyc_cpu_ram(), sizeof(in));
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    bool hit = false;
    const bool drawn = g == G_STONES && s_stadium->more && cyc_cpu_ram()[0x34] < 13;
    if (drawn) stone_places(true);
    const bool ran = ground_port(g, &s_stadium->window, &LIVE_VIEW_T, &r, hit_deferred, &hit);
    if (drawn) stone_places(false);
    if (!ran) return 0;
    s_ground_calls[g]++;
    if (hit) {
        /* push $B497: the RTS goes to 05:B498, whose RTS returns to the caller */
        cyc_mod_poke((uint16_t)(0x0100 + live.s), 0xB4);
        cyc_mod_poke((uint16_t)(0x0100 + (uint8_t)(live.s - 1)), 0x97);
        r.s = (uint8_t)(live.s - 2);
        s_stone_hits++;
    }
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p; live.s = r.s;
    cyc_mod_set_regs(&live);
    if (s_stadium_trace) ground_trace(g, in, &live);
    return 1;
}

static int on_g_slide(uint16_t a)  { (void)a; return on_ground(G_SLIDE); }
static int on_g_decay(uint16_t a)  { (void)a; return on_ground(G_DECAY); }
static int on_g_fric_x(uint16_t a) { (void)a; return on_ground(G_FRIC_X); }
static int on_g_fric_y(uint16_t a) { (void)a; return on_ground(G_FRIC_Y); }
static int on_g_bounce(uint16_t a) { (void)a; return on_ground(G_BOUNCE); }
static int on_g_stones(uint16_t a) { (void)a; return on_ground(G_STONES); }

/* 0D:A67E BCS: A = $036E - ball_decay with the SBC's flags. */
static int on_g_ball_decay(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated() || !stadium_match()) return 0;
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t g = ram[0x0507];
    if (g >= ENG_GROUNDS) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { 0, live.x, live.y, live.s, (uint8_t)(live.p | ENG_C) };
    r.a = eng_sbc(&r, ram[0x036E], s_stadium->window.ball_decay[g]);
    live.a = r.a; live.p = r.p;
    cyc_mod_set_regs(&live);
    if (s_stadium_trace)
        fprintf(stderr, "ground: frame %lu %s ball_decay speed %02X -> %02X\n", reg_frame(), s_stadium->key,
                ram[0x036E], (live.p & ENG_C) ? live.a : 0);
    return 0;
}

/* 0D:A2FF BNE: the flags of CMP $0507 with the stadium's slide ground. */
static int on_g_kick(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated() || !stadium_match()) return 0;
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    eng_cmp(&r, cyc_cpu_ram()[0x0507], s_stadium->window.slide_ground);
    live.p = r.p;
    cyc_mod_set_regs(&live);
    return 0;
}

/* 0F:E672 STA $0507 (practice ground choice): the stadium's base ground. */
static int on_g_select(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated() || !kunz_engine_match_stadium()) return 0;
    set_a_nz(kunz_engine_match_stadium()->base);
    return 0;
}

static const char *const G_HOOK[] = {
    "kunz.ground.slide", "kunz.ground.decay", "kunz.ground.fric_x", "kunz.ground.fric_y",
    "kunz.ground.bounce", "kunz.ground.stones",
};

static bool ground_hooks_on(void)
{
    for (unsigned i = 0; i < G_COUNT; i++)
        if (!nes_mod_set_function_hook_enabled(G_HOOK[i], 1)) return false;
    for (int i = 0; i < eng_stadium_count(); i++)
        if ((eng_stadium_at(i)->has_air && !nes_mod_set_function_hook_enabled("kunz.motion.flight", 1))
            || (eng_stadium_at(i)->field.keep && !nes_mod_set_function_hook_enabled("kunz.field.test", 1))
            || (eng_stadium_at(i)->goal.width && !goal_hooks_on())) return false;
    return true;
}

bool kunz_engine_stadiums(const char *dir)
{
    if (eng_stadiums_load_dir(dir) <= 0) { fprintf(stderr, "stadiums: no .stadium files in %s\n", dir); return false; }
    for (int i = 0; i < eng_stadium_count(); i++)
        if (!stadium_art_load(eng_stadium_at(i))) return false;
    return true;
}

static bool tune_known(const char *kind, const char *owner, const char *key, bool music)
{
    if (!key[0] || eng_tune_by_key(key, music)) return true;
    fprintf(stderr, "%s: %s: no %s `%s` loaded\n", kind, owner, music ? "song" : "sound", key);
    return false;
}

bool kunz_engine_references(void)
{
    bool ok = true;
    for (int i = 0; i < eng_stadium_count(); i++)
        ok &= tune_known("stadiums", eng_stadium_at(i)->key, eng_stadium_at(i)->music, true);
    for (int i = 0; i < eng_shot_count(); i++) {
        const EngShot *s = eng_shot(i);
        ok &= tune_known("shots", s->key, s->sound, false) & tune_known("shots", s->key, s->hit_sound, false);
    }
    for (int i = 0; i < reg_count(); i++) ok &= tune_known("teams", reg_team(i)->key, reg_team(i)->goal_sound, false);
    for (int i = 0; i < eng_technique_count(); i++) ok &= tune_known("techniques", eng_technique(i)->key, eng_technique(i)->sound, false);
    for (int i = 0; i < eng_rules_count(); i++) {
        const EngRules *r = eng_rules_at(i);
        if (r->stadium[0] && !eng_stadium_by_key(r->stadium)) { fprintf(stderr, "rules: %s: no stadium `%s` loaded\n", r->key, r->stadium); ok = false; }
        if (r->ball[0] && !eng_ball_by_key(r->ball)) { fprintf(stderr, "rules: %s: no ball `%s` loaded\n", r->key, r->ball); ok = false; }
    }
    for (int i = 0; i < eng_move_count(); i++) ok &= tune_known("moves", eng_move(i)->key, eng_move(i)->sound, false);
    return ok;
}

const EngStadium *kunz_engine_match_stadium(void)
{
    return (cyc_cpu_ram()[0x00DD] & 0x80) ? s_practice_stadium : s_round_stadium;
}

const EngStadium *kunz_engine_practice_stadium(void) { return s_practice_stadium; }

static bool ground_live(void)
{
    s_stadium_trace = getenv("KUNZ_GROUND_TRACE") != NULL;
    return ground_hooks_on() && nes_mod_set_function_hook_enabled("kunz.ground.ball_decay", 1)
           && nes_mod_set_function_hook_enabled("kunz.ground.kick", 1);
}

bool kunz_engine_stadium(const char *key)
{
    if (!key) { s_practice_stadium = NULL; return true; }
    const EngStadium *s = eng_stadium_by_key(key);
    if (!s) { fprintf(stderr, "stadiums: no stadium `%s` loaded (give --content first)\n", key); return false; }
    s_practice_stadium = s;
    return ground_live() && nes_mod_set_function_hook_enabled("kunz.ground.select", 1);
}

/* A content tournament round's stadium (NULL: an original ground). The
 * select hook stays practice-only; the round's base ground is set by
 * tour_glue.c where the game stores the round's ground. */
bool kunz_engine_round_stadium(const char *key)
{
    if (!key) { s_round_stadium = NULL; return true; }
    const EngStadium *s = eng_stadium_by_key(key);
    if (!s) return false;
    if (!s_round_stadium && !s_practice_stadium && !ground_live()) return false;
    s_round_stadium = s;
    return true;
}

uint8_t kunz_engine_stadium_base(const char *key)
{
    const EngStadium *s = eng_stadium_by_key(key);
    return s ? s->base : 0xFF;
}

/* ---- content AI profiles --------------------------------------------------------- */

static bool          s_ai, s_ai_trace, s_ai_checked;
static unsigned long s_ai_calls;

/* The live machine, with $0508/$0509 seen through the registry as unported
 * readers see them (a registry team reads as its base team). */
static uint8_t view_rd(void *user, uint16_t a)
{
    (void)user;
    uint8_t v = cyc_cpu_ram()[a & 0x7FF];
    if (a == 0x0508 || a == 0x0509) v = reg_team_view(a, v);
    return v;
}
static void view_wr(void *user, uint16_t a, uint8_t v) { (void)user; cyc_mod_poke(a, v); }
static const EngBus LIVE_VIEW = { view_rd, view_wr, NULL };

static uint8_t class_live(void *user, uint8_t slot, uint8_t rom_class, uint8_t useperm)
{
    (void)user;
    return team_play_ai_class(cyc_cpu_ram(), slot, rom_class, useperm);
}

/* Does this call ask for a player with a content profile? */
static bool content_call(const EngContent *c)
{
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t t = ram[0x017E], slot = ram[0x0034];
    return t < ENG_AI_TYPES && slot < 12
           && team_play_ai_class(ram, slot, 0, c->ai_type[t].useperm) >= ENG_CLASSES;
}

/* Run the roll live for a content-profile call; false if the port refuses. */
static bool decide_content(const EngContent *c)
{
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t t = ram[0x017E], slot = ram[0x0034];
    uint8_t r17 = ram[0x17], r18 = ram[0x18];
    CycModRegs live;
    cyc_mod_regs(&live);
    EngRegs r = { live.a, live.x, live.y, live.s, live.p };
    if (!eng_ai_decide(c, &LIVE_VIEW, &r, class_live, NULL)) {
        fprintf(stderr, "ai: frame %lu slot %u type %02X: profile call refused; the ROM runs\n", reg_frame(), slot, t);
        return false;
    }
    live.a = r.a; live.x = r.x; live.y = r.y; live.p = r.p;
    cyc_mod_set_regs(&live);
    s_ai_calls++;
    if (s_ai_trace)
        fprintf(stderr, "ai: frame %lu slot %u type %02X rng %02X %02X outcome %02X\n",
                reg_frame(), slot, t, r17, r18, cyc_cpu_ram()[0x017E]);
    return true;
}

static int on_decide(uint16_t addr)
{
    (void)addr;
    if (s_busy || cyc_mod_isolated()) return 0;
    const EngContent *c = content();
    if (!c) return 0;
    if (s_ai && !s_ai_checked) { eng_ai_profiles_check(c); s_ai_checked = true; }
    bool own = s_ai && content_call(c);
    if (s_shadow) {
        /* A content-profile call has no original to compare with; its fuzz
         * variants (original teams only) still are compared. */
        CycModRegs live;
        cyc_mod_regs(&live);
        if (!own) shadow_decide(c, &live, NULL, NULL);
        for (unsigned i = 0; i < s_fuzz; i++) shadow_decide(c, &live, fuzz_inputs, NULL);
    }
    if (own && decide_content(c)) return 1;                    /* RTS: the engine decided */
    return 0;
}

/* ---- content match rules ---------------------------------------------------------- */

static const EngRules *s_rules;
static EngRulesState   s_rst;
static bool            s_rules_trace;

/* Rules govern practice/VS matches (--rules) and the matches of a content
 * tournament whose file names rules (tour_glue.c sets s_tour_rules). */
static const EngRules *s_practice_rules, *s_tour_rules;

static void crowd_period(void);
static bool rules_match(void)
{
    s_rules = (cyc_cpu_ram()[0x00DD] & 0x80) ? s_practice_rules : s_tour_rules;
    return s_rules != NULL;
}
const EngBall *kunz_match_ball(void) { return rules_match() && s_rules->ball[0] ? eng_ball_by_key(s_rules->ball) : NULL; }

static int on_period_start(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated() || !rules_match()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    r.y = eng_rules_period_start(s_rules, &s_rst, &LIVE, r.y);
    crowd_period();
    cyc_mod_set_regs(&r);                                   /* STY $050F runs with it */
    if (s_rules_trace)
        fprintf(stderr, "rules: frame %lu period %u:%02X\n", reg_frame(), r.y, cyc_cpu_ram()[0x050E]);
    return 0;
}

static int on_period_end(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated() || !rules_match()) return 0;
    EngRulesEnd end = eng_rules_period_end(s_rules, &s_rst, &LIVE);
    if (end == RULES_BREAK) {
        if (s_rules_trace) fprintf(stderr, "rules: frame %lu break after period %u\n", reg_frame(), s_rst.period);
        return 1;
    }
    if (end == RULES_RUN) {
        if (s_rules_trace) fprintf(stderr, "rules: frame %lu shootout, %u runs taken, %02X-%02X\n", reg_frame(), s_rst.runs, cyc_cpu_ram()[0x050B], cyc_cpu_ram()[0x050C]);
        return 1;
    }
    if (end == RULES_OVER) {
        if (s_rules_trace)
            fprintf(stderr, "rules: frame %lu full time %02X-%02X\n", reg_frame(),
                    cyc_cpu_ram()[0x050B], cyc_cpu_ram()[0x050C]);
        return 0;
    }
    if (s_rules_trace)
        fprintf(stderr, "rules: frame %lu extra time %u:%02X at %02X-%02X\n", reg_frame(), cyc_cpu_ram()[0x050F],
                cyc_cpu_ram()[0x050E], cyc_cpu_ram()[0x050B], cyc_cpu_ram()[0x050C]);
    return 1;                                                   /* RTS: the match goes on */
}

static bool scoring(void) { return !cyc_mod_isolated() && rules_match() && s_rules->scoring; }

static int on_goal(uint16_t addr)               /* 06:8E78, X = the side that scored */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (scoring()) eng_rules_goal(s_rules, &s_rst, &LIVE, r.x);
    return 0;
}

static int on_knockdown(uint16_t addr)          /* 0D:A1F0, X = a player whose flight or fall begins */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t st = r.x < 12 ? cyc_cpu_ram()[0x03FC + r.x] & 0x7F : 0;
    if ((st == 0x0A || st == 0x0B) && scoring()) eng_rules_knockdown(s_rules, &s_rst, &LIVE, r.x >= 6);
    return 0;
}

/* The score in the empty row between TIME and the clock, in the clock's digits. */
static void show_score(void)
{
    static const uint8_t TIME[4] = { 0xCC, 0xCD, 0xCE, 0xCF };
    size_t len = 0;
    const uint8_t *vram = cyc_ppu_ciram(&len);
    if (len < 0x800 || memcmp(vram + 0x75A, TIME, 4)) return;          /* not the match screen */
    uint8_t a = cyc_cpu_ram()[0x050B], b = cyc_cpu_ram()[0x050C], t[4] = { 0xFF, 0xD0, 0xDA, 0xD0 };
    if (a < 10 && b < 10) t[1] += a, t[3] += b;
    else t[0] = 0xD0 + (a >> 4), t[1] = 0xD0 + (a & 15), t[2] = 0xD0 + (b >> 4), t[3] = 0xD0 + (b & 15);
    if (memcmp(vram + 0x77A, t, 4)) cyc_mod_ciram_upload(0x77A, t, 4);
}

void kunz_shootout_tick(void)
{
    if (!rules_match()) return;
    uint8_t was = s_rst.shootout;
    eng_shootout_tick(&s_rst, &LIVE);
    const uint8_t *ram = cyc_cpu_ram();
    if (!s_rules_trace || was != SHOOTOUT_NEXT || s_rst.shootout != SHOOTOUT_RUN) return;
    fprintf(stderr, "rules: frame %lu run owner %d ball %02X phase %02X clock %u%02X |", reg_frame(), ram[0x032C], ram[0x0408], ram[0x0329], ram[0x050F], ram[0x050E]);
    for (int x = 0; x < 12; x++) fprintf(stderr, " %d:%d", ram[0x43 + x] | ram[0x51 + x] << 8, ram[0x6D + x] | ram[0x7B + x] << 8);
    fputc('\n', stderr);
}
bool kunz_shootout_watches(int x) { return s_rst.shootout && rules_match() && eng_shootout_player(&s_rst, &LIVE, x); }

/* Sides of more than six (engine/crowd.h). */
static EngCrowd s_crowd;
static EngMan   s_men[2][ENG_CROWD];               /* as the picture has them: the game draws, then moves */
/* The bench plays: the man is the player in row `row` of the squad, which trades with the slot's. */
static bool trade(int slot, EngMan *m)
{
    const uint8_t *ram = cyc_cpu_ram();
    int at = reg_slot_row(ram, reg_side_team(slot >= 6), slot);
    if (at < 0) return false;
    reg_swap_rows(slot >= 6, at, m->row);
    m->member = (uint8_t)(0x80 | reg_pick(slot >= 6, m->row));
    return true;
}
static void field_bench(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    bool practice = (ram[0xDD] & 0x80) != 0;
    reg_keep_picks(false);
    for (int side = 0; side <= practice; side++) {
        const RegTeam *t = reg_side_team(side);
        int rows = REG_LINEUP + (practice ? 0 : ram[0x050A]);
        for (int k = 0; t && k < s_crowd.extra && rows + k < REG_PLAYERS; k++) {
            EngMan *m = &s_crowd.man[side][k];
            int p = reg_pick(side, rows + k < t->squad ? rows + k : k % 5);     /* a short bench: the lineup's doubles */
            reg_set_pick(side, rows + k, p);
            m->row = (uint8_t)(rows + k);
            m->member = (uint8_t)(0x80 | p);
            if (t->player[p].own & OWN_STAMINA) m->stamina = m->full = t->player[p].stamina;
        }
    }
}
static void crowd_period(void)                      /* a match or a period of one begins */
{
    if (s_rst.period <= 1) {
        if (s_crowd.placed) reg_keep_picks(true);   /* the lineup as it was */
        s_crowd.placed = false;
    }
    for (int i = 0; i < 2 * ENG_CROWD; i++) s_crowd.man[i / ENG_CROWD][i % ENG_CROWD].stamina = s_crowd.man[i / ENG_CROWD][i % ENG_CROWD].full;
}

void kunz_crowd_tick(void)
{
    const EngRules *r = rules_match() ? s_rules : NULL;
    uint8_t extra = r && r->players > 6 ? (uint8_t)(r->players - 6) : 0;
    if (extra != s_crowd.extra) s_crowd = (EngCrowd){ .extra = extra, .trade = trade };
    if (!extra || s_rst.shootout) return;
    s_crowd.more = kunz_length_more();
    const EngStadium *st = kunz_engine_match_stadium();
    const bool walls = st && st->field.keep;
    s_crowd.in[0] = walls ? st->field.near_line - ENG_LINES.near_line : 0;
    s_crowd.in[1] = walls ? ENG_LINES.far_line - st->field.far_line : 0;
    bool placed = s_crowd.placed;
    memcpy(s_men, s_crowd.man, sizeof s_men);
    static int on = -1;
    if (on < 0) on = getenv("KUNZ_CROWD_TRACE") != NULL;
    for (int after = 0; after < 2; after++) {
        if (after) eng_crowd_tick(&s_crowd, &LIVE);
        if (after && !placed && s_crowd.placed) field_bench();
        if (!on) continue;
        const uint8_t *ram = cyc_cpu_ram();
        fprintf(stderr, "crowd: frame %lu %s phase %02X ball %d:%d owner %d %02X swaps %lu |", reg_frame(), after ? "after" : "before", ram[0x0329],
                ram[0x4F] | ram[0x5D] << 8, ram[0x79] | ram[0x87] << 8, ram[0x032C], ram[0x0408], s_crowd.swaps);
        for (int x = 0; x < 12; x++)
            fprintf(stderr, " %d:%d:%02X:%02X:%02X", ram[0x43 + x] | ram[0x51 + x] << 8, ram[0x6D + x] | ram[0x7B + x] << 8, reg_side_team(x >= 6) ? 0x80 | reg_slot_member(reg_side_team(x >= 6), x) : ram[0x0451 + x],
                    ram[0x0184 + x], ram[0x03FC + x]);
        fputs(" |", stderr);
        for (int i = 0; i < 2 * extra; i++) {
            const EngMan *m = &s_crowd.man[i / extra][i % extra];
            fprintf(stderr, " %d:%d:%02X:%02X", m->x, m->y, m->member, m->stamina);
        }
        fputc('\n', stderr);
    }
}
bool kunz_crowd_active(void) { return s_crowd.extra && s_crowd.placed && !s_rst.shootout && stadium_art_screen(0, 0, NULL, NULL); }
static int lower(const void *a, const void *b) { return (*(const EngMan *const *)b)->y - (*(const EngMan *const *)a)->y; }
void kunz_crowd_draw(uint32_t *out)
{
    static const uint8_t RUN[4] = { 1, 2, 3, 2 };
    const EngMan *all[2 * ENG_CROWD];
    int n = 0, x, y;
    if (!kunz_crowd_active()) return;
    for (int i = 0; i < 2 * ENG_CROWD; i++) if (i % ENG_CROWD < s_crowd.extra) all[n++] = &s_men[i / ENG_CROWD][i % ENG_CROWD];
    qsort((void *)all, (size_t)n, sizeof all[0], lower);                /* the nearer ones last */
    for (int i = 0; i < n; i++)
        if (stadium_art_screen(all[i]->x, all[i]->y, &x, &y) && x > -24 && x < 280 && y > 0 && y < 224)
            art_fielder(out, all[i] >= s_men[1], all[i]->member, all[i]->running ? RUN[all[i]->running / 2 % 4] : 0, !all[i]->left, x, y);
}

static void hit_watch(void);                    /* content shots, below */

void kunz_engine_frame_end(void)
{
    hit_watch();
    if (s_kick_trace) {
        const uint8_t *ram = cyc_cpu_ram();
        fprintf(stderr, "kick: ball %lu state %02X at %d %d %d\n", reg_frame(), ram[0x0408],
                ram[0x4F] | ram[0x5D] << 8, ram[0x79] | ram[0x87] << 8, (int8_t)ram[0xB1] * 256 + ram[0xA3]);
    }
    if (!rules_match()) return;
    bool was = s_rst.in_extra;
    eng_rules_frame(s_rules, &s_rst, &LIVE);
    if (s_rules->scoring) {
        show_score();
        if (s_rules_trace) {                    /* what happened this frame, for tests/modes_check.py */
            const uint8_t *ram = cyc_cpu_ram();
            size_t len;
            const uint8_t *vram = cyc_ppu_ciram(&len);
            fprintf(stderr, "mode: frame %lu clock %X%02X score %02X %02X dd %02X de %02X shown %02X%02X%02X%02X players", reg_frame(),
                    ram[0x050F], ram[0x050E], ram[0x050B], ram[0x050C], ram[0x00DD], ram[0x00DE], vram[0x77A], vram[0x77B], vram[0x77C], vram[0x77D]);
            for (int x = 0; x < 12; x++) fprintf(stderr, " %02X", ram[0x03FC + x]);
            fputc('\n', stderr);
        }
    }
    if (s_rules_trace && was && !s_rst.in_extra)
        fprintf(stderr, "rules: frame %lu golden goal %02X-%02X\n", reg_frame(),
                cyc_cpu_ram()[0x050B], cyc_cpu_ram()[0x050C]);
}

/* Hooks of the rules now chosen. */
static bool rules_hooks(const EngRules *r)
{
    s_rules_trace = getenv("KUNZ_RULES_TRACE") != NULL;
    return nes_mod_set_function_hook_enabled("kunz.rules.start", 1) && nes_mod_set_function_hook_enabled("kunz.tour.halftime", 1) && nes_mod_set_function_hook_enabled("kunz.rules.end", 1)
           && (!r->ball[0] || (ground_live() && nes_mod_set_function_hook_enabled("kunz.motion.flight", 1) && (art_compositor_on(), true)))
           && (r->players <= 6 || (moves_enable() && (art_compositor_on(), true)))
           && (!r->shootout || (moves_enable() && techniques_enable()))          /* their turns run it */
           && (!r->scoring || (nes_mod_set_function_hook_enabled("kunz.rules.goal", 1)
                               && nes_mod_set_function_hook_enabled("kunz.rules.knockdown", 1)));
}

bool kunz_balls_dir(const char *dir)
{
    if (eng_balls_load_dir(dir) < 0) return false;
    for (int i = 0; eng_ball_at(i); i++) if (!ball_art_load(eng_ball_at(i))) return false;
    return true;
}

bool kunz_engine_rules_dir(const char *dir)
{
    if (eng_rules_load_dir(dir) <= 0) { fprintf(stderr, "rules: no .rules files in %s\n", dir); return false; }
    return true;
}

const EngRules *kunz_engine_practice_rules(void) { return s_practice_rules; }

bool kunz_engine_rules(const char *key)
{
    if (s_practice_rules && s_practice_rules->stadium[0]) kunz_engine_stadium(NULL);     /* it came with them */
    s_practice_rules = NULL;
    if (!key) return true;
    s_practice_rules = eng_rules_by_key(key);
    if (!s_practice_rules) { fprintf(stderr, "rules: no rules `%s` loaded (give --content first)\n", key); return false; }
    return rules_hooks(s_practice_rules) && (!s_practice_rules->stadium[0] || kunz_engine_stadium(s_practice_rules->stadium));
}

bool kunz_engine_tour_rules(const char *key)
{
    if (!key) { s_tour_rules = NULL; return true; }
    s_tour_rules = eng_rules_by_key(key);
    if (!s_tour_rules) { fprintf(stderr, "rules: no rules `%s` loaded (give --content first)\n", key); return false; }
    return rules_hooks(s_tour_rules);
}

bool kunz_engine_ai(const char *dir)
{
    int n = eng_ai_profiles_load_dir(dir);
    if (n <= 0) { fprintf(stderr, "ai: no .ai files in %s\n", dir); return false; }
    if (!nes_mod_set_function_hook_enabled("kunz.engine.decide", 1)) return false;
    s_ai = true;
    s_ai_trace = getenv("KUNZ_AI_TRACE") != NULL;
    return true;
}

/* ---- content special shots ---------------------------------------------------- */

static unsigned long s_shot_ticks;

/* 0D:B3AB with A = $0D (slot 13), carry clear, as 0D:ACE4 calls it. */
static uint8_t aim_slot13(void *user)
{
    (void)user;
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = 0x0D;
    r.p &= (uint8_t)~0x01;
    if (!cyc_mod_call_commit(0xB3AB, &r)) {
        fprintf(stderr, "shots: aim (0D:B3AB) failed; keeping the direction\n");
        return cyc_cpu_ram()[0x0361];
    }
    return r.a;
}

static void play_sound(void *user, uint8_t id)
{
    (void)user;
    kunz_audio_play(id);
}
/* KUNZ_SHOT_TRACE=1: what a content shot's `aim` chose, with the ball and slot 13 then. */
static void aimed(void *user, uint8_t kind, uint8_t slot)
{
    (void)user;
    static int trace = -1;
    if (trace < 0) trace = getenv("KUNZ_SHOT_TRACE") != NULL;
    if (!trace || cyc_mod_isolated()) return;
    const uint8_t *m = cyc_cpu_ram();
    static const char *const KIND[] = { "goal", "mate", "foe", "keeper" };
    fprintf(stderr, "shots: frame %lu aim %s last %02X to %02X ball %02X%02X %02X%02X point %02X%02X %02X%02X dir %02X\n", reg_frame(), KIND[kind & 3],
            m[0x032C], slot, m[0x5D], m[0x4F], m[0x87], m[0x79], m[0x5E], m[0x50], m[0x88], m[0x7A], m[0x0361]);
    fprintf(stderr, "shots: players");                  /* x,y of slots 0-11 as the aim saw them */
    for (unsigned i = 0; i < 12; i++) fprintf(stderr, " %02X%02X,%02X%02X", m[0x51 + i], m[0x43 + i], m[0x7B + i], m[0x6D + i]);
    fputc('\n', stderr);
}
static const EngShotHost SHOT_HOST = { aim_slot13, play_sound, NULL, aimed };

static const EngShot *live_shot(void)
{
    return cyc_mod_isolated() ? NULL : eng_shot_by_id(cyc_cpu_ram()[0x017F]);
}

/* The content tune the engine wants in place of sound `id` right now: the
 * stadium's song for the match music ($11-$16), the content shot's own sounds
 * for its launch ($2C) and for a player it knocks ($28), a tackle's own ($28).
 * NULL: none. */
const char *kunz_engine_sound_for(uint8_t id)
{
    if (id == 0x1D && kunz_scene_song()[0]) return kunz_scene_song();
    if (id >= 0x11 && id <= 0x16) return stadium_match() && s_stadium->music[0] ? s_stadium->music : NULL;
    if (id == 0x28 && kunz_move_sound()) return kunz_move_sound();
    uint8_t ball = cyc_cpu_ram()[0x0408] & 0x7F;
    const EngShot *s = (id == 0x2C || id == 0x28) && (ball == 8 || ball == 9) ? live_shot() : NULL;
    const char *key = !s ? "" : id == 0x2C ? s->sound : s->hit_sound;
    return key[0] ? key : NULL;
}

static void set_a_nz(uint8_t a)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = a;
    reg_set_nz(&r, a);
    cyc_mod_set_regs(&r);
}

static int on_shot_launch(uint16_t addr)
{
    (void)addr;
    const EngShot *s = live_shot();
    if (!s) return 0;
    const EngContent *c = content();
    if (!c) return 0;
    eng_shot_launch(s, c, &LIVE);
    uint8_t speed = cyc_cpu_ram()[0x036E];
    set_a_nz(speed);                                     /* LDA ...; STA $036E; RTS */
    REG_TRACE("shot %s ($%02X) launched, speed %02X", s->key, s->id, speed);
    return 1;
}

static int on_shot_tick(uint16_t addr)
{
    (void)addr;
    const EngShot *s = live_shot();
    if (!s && (cyc_cpu_ram()[0x017F] & 0x80) && content()) shot_lab(content());
    const EngContent *c = s ? content() : NULL;
    if (!c) return 0;
    bool hold = eng_shot_tick(s, c, &LIVE, &SHOT_HOST);
    CycModRegs r;
    cyc_mod_regs(&r);
    r.p = (uint8_t)(hold ? (r.p | 0x01) : (r.p & ~0x01));    /* the caller's BCS at 0D:A960 */
    cyc_mod_set_regs(&r);
    s_shot_ticks++;
    return 1;
}

static int on_shot_sprite(uint16_t addr)
{
    (void)addr;
    const EngShot *s = live_shot();
    const EngContent *c = s ? content() : NULL;
    if (!c) return 0;
    eng_shot_sprite(s, c, &LIVE);
    set_a_nz(cyc_cpu_ram()[0x19]);
    return 1;
}

/* ---- what a content shot does to the players it touches ------------------------ */

static int s_hit_trace;
static const EngShot *s_knock_shot[13];      /* the shot whose touch marked slot X */
static unsigned long s_knock_frame[13];
static unsigned long s_hit_events;

/* 09:BA7E's test (ball in shot state 8/9, $017F bit 7) for a content id. */
static const EngShot *special_content(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t st = ram[0x0408] & 0x7F;
    return (st == 8 || st == 9) ? live_shot() : NULL;
}

static void hit_trace(const char *what, uint8_t x, const EngShot *s)
{
    s_hit_events++;
    if (!s_hit_trace) return;
    const uint8_t *ram = cyc_cpu_ram();
    fprintf(stderr, "hit: frame %lu %s slot %u shot %s state %02X ball %02X roll %02X\n", reg_frame(), what, x,
            s->key, ram[0x03FC + x], ram[0x0408], ram[0x017E]);
}

static int on_hit(uint16_t addr)                /* 09:B9C4, X = the player */
{
    (void)addr;
    const EngShot *s = special_content();
    if (!s || s->hit.player != ENG_HIT_THROUGH) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    hit_trace("through", r.x, s);
    return 1;                                   /* RTS: as if no contact */
}

static void mark_knock(uint8_t x, const EngShot *s)
{
    if (x < 13) s_knock_shot[x] = s, s_knock_frame[x] = reg_frame();
}

static int on_hit_carry(const char *what)        /* carry = 09:BA7E's result */
{
    CycModRegs r;
    cyc_mod_regs(&r);
    const EngShot *s = (r.p & 1) ? live_shot() : NULL;
    if (!s) return 0;
    if (s->hit.player == ENG_HIT_THROUGH) { hit_trace("through", r.x, s); return 1; }   /* RTS: untouched */
    hit_trace(what, r.x, s);
    if (s->hit.ball == ENG_BALL_STOP) { r.p &= (uint8_t)~1; cyc_mod_set_regs(&r); }
    mark_knock(r.x, s);
    return 0;
}

static int on_hit_ball(uint16_t addr)   { (void)addr; return on_hit_carry("field"); }   /* 09:B9D1 BCC */
static int on_hit_active(uint16_t addr) { (void)addr; return on_hit_carry("active"); }  /* 09:BAA7 BCS */

static int on_keeper(uint16_t addr)              /* 09:BA31 / 09:BADD: LDA $017E after the roll */
{
    const EngShot *s = special_content();
    if (!s) return 0;
    uint8_t rolled = cyc_cpu_ram()[0x017E], v = eng_shot_keeper(s, rolled);
    if (v != rolled) cyc_mod_poke(0x017E, v);
    CycModRegs r;
    cyc_mod_regs(&r);
    if (s_hit_trace)
        fprintf(stderr, "hit: frame %lu keeper%s slot %u shot %s rolled %02X result %02X\n", reg_frame(),
                addr == 0xBADD ? "_active" : "", r.x, s->key, rolled, v);
    s_hit_events++;
    return 0;
}

static int on_knock(uint16_t addr)               /* 0D:A243, X = the falling player */
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t x = r.x;
    if (x >= 13 || !s_knock_shot[x]) return 0;
    const EngShot *s = s_knock_shot[x];
    unsigned long age = reg_frame() - s_knock_frame[x];
    s_knock_shot[x] = NULL;
    if (age > 2) return 0;                      /* a later fall of his, not this touch */
    const uint8_t *ram = cyc_cpu_ram();
    if (s_hit_trace)
        fprintf(stderr, "hit: frame %lu knock slot %u shot %s kind %02X mark %u base vx %04X vz %04X\n",
                reg_frame(), x, s->key, ram[0x0421 + x], (ram[0x0445 + x] >> 4) & 1,
                ram[0x0394 + x] | ram[0x03A1 + x] << 8, ram[0x03C8 + x] | ram[0x03D5 + x] << 8);
    if (eng_shot_hit_is_game(s)) return 0;      /* the ROM's own x4 */
    eng_shot_knock(s, &LIVE, x);
    return 1;                                   /* the RTS at 0D:A25E */
}

/* KUNZ_HIT_TRACE: every falling player at the frame's end (state $0A/$0B). */
static void hit_watch(void)
{
    if (!s_hit_trace) return;
    const uint8_t *ram = cyc_cpu_ram();
    static int ball = -1;
    if (ram[0x0408] != ball) {                  /* the ball's state, at each change */
        ball = ram[0x0408];
        fprintf(stderr, "ball: frame %lu state %02X shot %02X owner %02X\n", reg_frame(), ball, ram[0x017F], ram[0x032C]);
    }
    for (int x = 0; x < 12; x++) {
        uint8_t st = ram[0x03FC + x] & 0x7F;
        if (st != 0x0A && st != 0x0B) continue;
        fprintf(stderr, "fall: frame %lu slot %d state %02X z %02X%02X vz %04X vx %04X\n", reg_frame(), x,
                ram[0x03FC + x], ram[0xA5 + x], ram[0x97 + x],   /* z hi/lo of slot X */
                ram[0x03C8 + x] | ram[0x03D5 + x] << 8, ram[0x0394 + x] | ram[0x03A1 + x] << 8);
    }
}

const EngContent *kunz_engine_content(void) { return content(); }

bool kunz_engine_shots(const char *dir)
{
    int n = eng_shots_load_dir(dir);
    if (n <= 0) { fprintf(stderr, "shots: no .shot files in %s\n", dir); return false; }
    static const char *const ID[] = { "kunz.shots.launch", "kunz.shots.tick", "kunz.shots.sprite",
                                      "kunz.shots.hit", "kunz.shots.hit_ball", "kunz.shots.hit_active",
                                      "kunz.shots.keeper", "kunz.shots.keeper_active", "kunz.shots.knock" };
    for (unsigned i = 0; i < sizeof(ID) / sizeof(ID[0]); i++)
        if (!nes_mod_set_function_hook_enabled(ID[i], 1)) return false;
    s_hit_trace = getenv("KUNZ_HIT_TRACE") != NULL;
    reg_trace = reg_trace || getenv("KUNZ_TEAMS_TRACE") != NULL;
    return true;
}

static void report(void)
{
    if ((reg_trace || s_hit_trace) && eng_shot_count())
        fprintf(stderr, "shots: %lu content shot ticks, %lu contact events\n", s_shot_ticks, s_hit_events);
    if (s_ai && (s_ai_trace || s_shadow)) fprintf(stderr, "ai: %lu content profile calls\n", s_ai_calls);
    if (s_tactics && (s_tactic_trace || s_shadow))
        fprintf(stderr, "tactic: %lu content zone calls, %lu content formation calls\n",
                s_tactic_calls[T_ZONE], s_tactic_calls[T_FORM]);
    if (s_stadium && (s_stadium_trace || s_shadow)) {
        fprintf(stderr, "ground: %s content calls", s_stadium->key);
        for (unsigned i = 0; i < G_COUNT; i++) fprintf(stderr, " %s=%lu", G_NAME[i], s_ground_calls[i]);
        fprintf(stderr, " stone_hits=%lu\n", s_stone_hits);
    }
    if (!s_shadow) return;
    const ShadowStat *all[] = { &s_decide, &s_zone, &s_form, &s_gstat[0], &s_gstat[1], &s_gstat[2],
                                &s_gstat[3], &s_gstat[4], &s_gstat[5], &s_cstat[0], &s_cstat[1],
                                &s_mstat[0], &s_mstat[1], &s_mstat[2], &s_bstat, &s_fstat,
                                &s_kstat[0], &s_kstat[1], &s_kstat[2], &s_kstat[3] };
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        fprintf(stderr, "shadow: %s calls %lu mismatches %lu skipped %lu\n",
                all[i]->name, all[i]->calls, all[i]->mismatches, all[i]->skipped);
    fprintf(stderr, "shadow: stone hits compared %lu\n", s_shadow_stone_hits);
    fprintf(stderr, "shadow: ball states in play");
    for (int i = 0; i < 8; i++) fprintf(stderr, " %lu", s_ball_states[i]);
    fputc(10, stderr);
    fprintf(stderr, "shadow: ball touches compared %lu body %lu action\n", s_shadow_touches[0], s_shadow_touches[1]);
}

bool kunz_engine_shadow_fuzz(const char *n)
{
    s_fuzz = (unsigned)strtoul(n, NULL, 10);
    return kunz_engine_shadow() && kunz_audio_shadow(s_fuzz);
}

bool kunz_engine_shadow(void)
{
    if (s_shadow) return true;
    s_control = getenv("KUNZ_SHADOW_CONTROL") != NULL;
    if (!nes_mod_set_function_hook_enabled("kunz.engine.decide", 1)
        || !nes_mod_set_function_hook_enabled("kunz.engine.zone", 1)
        || !nes_mod_set_function_hook_enabled("kunz.engine.formation", 1)
        || !nes_mod_set_function_hook_enabled("kunz.engine.contact_body", 1)
        || !nes_mod_set_function_hook_enabled("kunz.engine.contact_action", 1)
        || !nes_mod_set_function_hook_enabled("kunz.motion.flight", 1)
        || !nes_mod_set_function_hook_enabled("kunz.ball.turn", 1)
        || !nes_mod_set_function_hook_enabled("kunz.field.test", 1)
        || !nes_mod_set_function_hook_enabled("kunz.motion.run", 1)
        || !nes_mod_set_function_hook_enabled("kunz.motion.velocity", 1)
        || !nes_mod_set_function_hook_enabled("kunz.kick.direction", 1) || !pass_hooks_on() || !ground_hooks_on()) return false;
    s_shadow = true;
    return kunz_audio_shadow(s_fuzz);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_engine(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_engine_constructor)(void) = register_engine;
#pragma comment(linker, "/include:register_engine_constructor")
static void __cdecl register_engine(void)
#else
static void register_engine(void) __attribute__((constructor));
static void register_engine(void)
#endif
{
    static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } R[] = {
        { "kunz.engine.decide", 0xAB00, on_decide },
        { "kunz.engine.zone", 0x8737, on_zone_flag },
        { "kunz.engine.formation", 0x96D9, on_formation_target },
        { "kunz.tactics.role", 0x962D, on_role },
        { "kunz.engine.contact_body", 0xB63E, on_contact_body },
        { "kunz.motion.flight", 0xB573, on_free_flight },
        { "kunz.ball.turn", 0xA44C, on_ball_turn },
        { "kunz.field.test", 0xB53B, on_field_test },
        { "kunz.goal.in", 0xB190, on_goal_in },
        { "kunz.goal.out", 0xB1C5, on_goal_out },
        { "kunz.goal.aim", 0xB0B4, on_goal_aim },
        { "kunz.motion.run", 0xB523, on_directed_run },
        { "kunz.kick.pass_target", 0xB24C, on_pass_target },
        { "kunz.kick.pass_way", 0xB1DD, on_pass_way },
        { "kunz.kick.pass_flight", 0xB680, on_pass_flight },
        { "kunz.kick.direction", 0xB3AB, on_direction },
        { "kunz.kick.roll", 0xB1C9, on_kick_roll },
        { "kunz.kick.aim", 0xB0F6, on_kick_aim },
        { "kunz.motion.velocity", 0xB5DD, on_direction_velocity },
        { "kunz.engine.contact_action", 0xB674, on_contact_action },
        { "kunz.ground.slide", 0x9DE1, on_g_slide },
        { "kunz.ground.decay", 0x9E05, on_g_decay },
        { "kunz.ground.fric_x", 0xA716, on_g_fric_x },
        { "kunz.ground.fric_y", 0xA756, on_g_fric_y },
        { "kunz.ground.bounce", 0xA7AE, on_g_bounce },
        { "kunz.ground.stones", 0xB3BA, on_g_stones },
        { "kunz.ground.ball_decay", 0xA67E, on_g_ball_decay },
        { "kunz.ground.kick", 0xA2FF, on_g_kick },
        { "kunz.ground.select", 0xE672, on_g_select },
        { "kunz.shots.launch", 0xAB3E, on_shot_launch },
        { "kunz.shots.tick", 0xAC6F, on_shot_tick },
        { "kunz.shots.sprite", 0xA9ED, on_shot_sprite },
        { "kunz.rules.goal", 0x8E78, on_goal },
        { "kunz.rules.knockdown", 0xA1F0, on_knockdown },
        { "kunz.shots.hit", 0xB9C4, on_hit },
        { "kunz.shots.hit_ball", 0xB9D1, on_hit_ball },
        { "kunz.shots.hit_active", 0xBAA7, on_hit_active },
        { "kunz.shots.keeper", 0xBA31, on_keeper },
        { "kunz.shots.keeper_active", 0xBADD, on_keeper },
        { "kunz.shots.knock", 0xA243, on_knock },
        { "kunz.rules.start", 0xE886, on_period_start },
        { "kunz.rules.end", 0x8D47, on_period_end },
    };
    for (unsigned i = 0; i < sizeof(R) / sizeof(R[0]); i++)
        if (!nes_mod_register_function_entry_plugin(R[i].id, R[i].addr, R[i].fn))
            fprintf(stderr, "kunz: engine registration failed (%s)\n", R[i].id);
    atexit(report);
}
